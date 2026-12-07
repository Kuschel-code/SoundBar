#include "sb/engine/audio_device.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <vector>

namespace sb::engine {
namespace {
constexpr std::string_view kPrefix = "coreaudio:";
constexpr AudioObjectID kSystem = kAudioObjectSystemObject;

AudioObjectPropertyAddress address(AudioObjectPropertySelector key, AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    return {key, scope, kAudioObjectPropertyElementMain};
}

template <class T> T property(AudioObjectID object, AudioObjectPropertySelector key) {
    T value{};
    auto addr = address(key);
    UInt32 size = sizeof(value);
    if (AudioObjectGetPropertyData(object, &addr, 0, nullptr, &size, &value) != noErr) return {};
    return value;
}

std::string text_property(AudioDeviceID dev, AudioObjectPropertySelector key) {
    const auto value = property<CFStringRef>(dev, key);
    if (!value) return {};
    std::string result(static_cast<std::size_t>(CFStringGetMaximumSizeForEncoding(CFStringGetLength(value), kCFStringEncodingUTF8) + 1), '\0');
    if (CFStringGetCString(value, result.data(), static_cast<CFIndex>(result.size()), kCFStringEncodingUTF8)) result.resize(std::strlen(result.c_str()));
    else result.clear();
    CFRelease(value);
    return result;
}

int channel_count(AudioDeviceID dev, Direction dir) {
    auto addr = address(kAudioDevicePropertyStreamConfiguration,
                        dir == Direction::input ? kAudioDevicePropertyScopeInput : kAudioDevicePropertyScopeOutput);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(dev, &addr, 0, nullptr, &size) != noErr || size < offsetof(AudioBufferList, mBuffers)) return 0;
    std::vector<std::byte> bytes(size);
    if (AudioObjectGetPropertyData(dev, &addr, 0, nullptr, &size, bytes.data()) != noErr) return 0;
    const auto* streams = reinterpret_cast<const AudioBufferList*>(bytes.data());
    const auto count = std::min<std::size_t>(streams->mNumberBuffers, (size - offsetof(AudioBufferList, mBuffers)) / sizeof(AudioBuffer));
    const auto* buffers = reinterpret_cast<const AudioBuffer*>(bytes.data() + offsetof(AudioBufferList, mBuffers));
    int channels = 0;
    for (std::size_t i = 0; i < count; ++i) channels += static_cast<int>(buffers[i].mNumberChannels);
    return channels;
}

class CoreAudioDevice final : public AudioDevice {
public:
    CoreAudioDevice(DeviceInfo info, int block) : info_(std::move(info)), block_(block) {}
    ~CoreAudioDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return info_.sample_rate; }
    int channels() const override { return info_.channels; }
    int buffer_frames() const override { return block_; }
    bool running() const override { return running_.load(); }

    OSStatus open() {
        const auto bytes = static_cast<UInt32>(channels() * sizeof(float));
        const AudioStreamBasicDescription fmt{static_cast<Float64>(sample_rate()), kAudioFormatLinearPCM,
            kAudioFormatFlagsNativeFloatPacked, bytes, 1, bytes, static_cast<UInt32>(channels()), 32, 0};
        const auto status = info_.dir == Direction::input
            ? AudioQueueNewInput(&fmt, input, this, nullptr, nullptr, 0, &queue_)
            : AudioQueueNewOutput(&fmt, output, this, nullptr, nullptr, 0, &queue_);
        if (status != noErr) return status;
        const auto uid = CFStringCreateWithCString(nullptr, info_.id.c_str() + kPrefix.size(), kCFStringEncodingUTF8);
        if (!uid) return kAudioQueueErr_InvalidParameter;
        const auto result = AudioQueueSetProperty(queue_, kAudioQueueProperty_CurrentDevice, &uid, sizeof(uid));
        CFRelease(uid);
        return result;
    }

    bool start(DeviceCallback cb, std::string& error) override {
        if (running()) { error = "Core Audio device is already running"; return false; }
        callback_ = std::move(cb);
        const auto size = static_cast<UInt32>(block_ * channels() * sizeof(float));
        OSStatus result = noErr;
        for (int i = 0; result == noErr && i < 3; ++i) {
            AudioQueueBufferRef buffer = nullptr;
            result = AudioQueueAllocateBuffer(queue_, size, &buffer);
            if (result != noErr) break;
            if (info_.dir == Direction::output) {
                std::memset(buffer->mAudioData, 0, size);
                buffer->mAudioDataByteSize = size;
            }
            result = AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr);
        }
        if (result == noErr) {
            running_.store(true);
            result = AudioQueueStart(queue_, nullptr);
        }
        if (result == noErr) return true;
        error = "Core Audio could not start the device (" + std::to_string(result) + ")";
        stop();
        return false;
    }
    void stop() override {
        running_.store(false);
        if (queue_) { AudioQueueDispose(queue_, true); queue_ = nullptr; }
    }
private:
    static void input(void* data, AudioQueueRef queue, AudioQueueBufferRef buffer, const AudioTimeStamp*, UInt32, const AudioStreamPacketDescription*) {
        auto& self = *static_cast<CoreAudioDevice*>(data);
        if (!self.running()) return;
        const auto frames = static_cast<int>(buffer->mAudioDataByteSize / (sizeof(float) * static_cast<unsigned>(self.channels())));
        if (frames > 0) self.callback_(static_cast<float*>(buffer->mAudioData), frames, self.channels());
        AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
    }
    static void output(void* data, AudioQueueRef queue, AudioQueueBufferRef buffer) {
        auto& self = *static_cast<CoreAudioDevice*>(data);
        if (!self.running()) return;
        self.callback_(static_cast<float*>(buffer->mAudioData), self.block_, self.channels());
        buffer->mAudioDataByteSize = static_cast<UInt32>(self.block_ * self.channels() * sizeof(float));
        AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
    }
    DeviceInfo info_;
    int block_;
    AudioQueueRef queue_ = nullptr;
    DeviceCallback callback_;
    std::atomic<bool> running_{false};
};

class CoreAudioApi final : public AudioApi {
public:
    std::string name() const override { return "coreaudio"; }
    std::vector<DeviceInfo> list(std::string& error) override {
        auto addr = address(kAudioHardwarePropertyDevices);
        UInt32 size = 0;
        if (AudioObjectGetPropertyDataSize(kSystem, &addr, 0, nullptr, &size) != noErr) { error = "Core Audio device list is unavailable"; return {}; }
        std::vector<AudioDeviceID> ids(size / sizeof(AudioDeviceID));
        if (ids.empty()) return {};
        if (AudioObjectGetPropertyData(kSystem, &addr, 0, nullptr, &size, ids.data()) != noErr) { error = "Core Audio devices changed while listing"; return {}; }
        ids.resize(size / sizeof(AudioDeviceID));
        const auto default_in = property<AudioDeviceID>(kSystem, kAudioHardwarePropertyDefaultInputDevice);
        const auto default_out = property<AudioDeviceID>(kSystem, kAudioHardwarePropertyDefaultOutputDevice);
        std::vector<DeviceInfo> devices;
        for (auto dev : ids) {
            const auto uid = text_property(dev, kAudioDevicePropertyDeviceUID);
            if (uid.empty()) continue;
            const auto name = text_property(dev, kAudioObjectPropertyName);
            const int rate = static_cast<int>(property<Float64>(dev, kAudioDevicePropertyNominalSampleRate));
            const auto transport = property<UInt32>(dev, kAudioDevicePropertyTransportType);
            const char* bus = transport == kAudioDeviceTransportTypeBuiltIn ? "onboard" : transport == kAudioDeviceTransportTypeUSB ? "usb" :
                transport == kAudioDeviceTransportTypeBluetooth ? "bluetooth" : transport == kAudioDeviceTransportTypeVirtual || transport == kAudioDeviceTransportTypeAggregate ? "virtual" : "other";
            for (auto dir : {Direction::input, Direction::output}) {
                const int channels = channel_count(dev, dir);
                if (channels <= 0) continue;
                const bool capture = dir == Direction::input;
                devices.push_back({std::string(kPrefix) + uid, name.empty() ? uid : name, "coreaudio", dir, channels,
                    rate > 0 ? rate : 48000, dev == (capture ? default_in : default_out), capture ? "microphone" : "speakers", bus});
            }
        }
        return devices;
    }

    std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string& error) override {
        const auto devices = list(error);
        const auto device = std::find_if(devices.begin(), devices.end(), [&](const auto& d) {
            return d.dir == dir && (cfg.id.empty() ? d.is_default : d.id == cfg.id);
        });
        if (device == devices.end()) { if (error.empty()) error = "Core Audio device is not available"; return {}; }
        auto info = *device;
        if (cfg.sample_rate > 0) info.sample_rate = cfg.sample_rate;
        info.channels = std::clamp(cfg.channels > 0 ? cfg.channels : 2, 1, std::min(8, info.channels));
        const int block = std::clamp(cfg.buffer_frames > 0 ? cfg.buffer_frames : 480, 64, 4096);
        auto opened = std::make_unique<CoreAudioDevice>(std::move(info), block);
        const auto status = opened->open();
        if (status != noErr) { error = "Core Audio could not open the device (" + std::to_string(status) + ")"; return {}; }
        return opened;
    }
};
}  // namespace

std::unique_ptr<AudioApi> make_platform_audio_api() { return std::make_unique<CoreAudioApi>(); }
}  // namespace sb::engine
