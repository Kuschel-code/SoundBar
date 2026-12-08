// ASIO devices (architecture.md 5.2) through the Steinberg ASIO SDK headers (built only with SB_WITH_ASIO).
// ASIO allows one driver per process: AsioHost loads it once; every AsioDevice (input or output) of that
// driver registers a callback. bufferSwitch converts the inputs, calls the input callbacks, then the first
// output callback (usually the A1 bus = master clock) and converts its block to the driver's format.
// Device IDs: "asio:<driver name>" (name as in HKLM\SOFTWARE\ASIO).

#include "sb/engine/audio_device.hpp"

#if defined(_WIN32) && defined(SB_WITH_ASIO)
#include <windows.h>
#include <objbase.h>

#include "asiosys.h"
#include "asio.h"
#include "iasiodrv.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace sb::engine {
namespace {

struct DriverEntry {
    std::string name;
    CLSID clsid{};
};

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 1 ? static_cast<std::size_t>(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::vector<DriverEntry> drivers() {
    std::vector<DriverEntry> out;
    HKEY root;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ, &root) != ERROR_SUCCESS) return out;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD len = 256;
        if (RegEnumKeyExW(root, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY k;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &k) != ERROR_SUCCESS) continue;
        wchar_t clsid[64];
        DWORD sz = sizeof clsid;
        if (RegQueryValueExW(k, L"CLSID", nullptr, nullptr, reinterpret_cast<BYTE*>(clsid), &sz) == ERROR_SUCCESS) {
            DriverEntry d;
            d.name = narrow(name);
            if (SUCCEEDED(CLSIDFromString(clsid, &d.clsid))) out.push_back(d);
        }
        RegCloseKey(k);
    }
    RegCloseKey(root);
    return out;
}

void set64(ASIOSamples& s, long long v) {
    s.hi = static_cast<unsigned long>(static_cast<unsigned long long>(v) >> 32);
    s.lo = static_cast<unsigned long>(static_cast<unsigned long long>(v) & 0xFFFFFFFFu);
}

float read_sample(const void* buf, long type, int i) {
    switch (type) {
        case ASIOSTInt16LSB: return static_cast<const short*>(buf)[i] / 32768.0f;
        case ASIOSTInt24LSB: {
            const auto* b = static_cast<const unsigned char*>(buf) + 3 * i;
            const int v = static_cast<int>((static_cast<unsigned>(b[2]) << 24) | (static_cast<unsigned>(b[1]) << 16) | (static_cast<unsigned>(b[0]) << 8)) >> 8;
            return v / 8388608.0f;
        }
        case ASIOSTInt32LSB: return static_cast<float>(static_cast<const int*>(buf)[i] / 2147483648.0);
        case ASIOSTFloat32LSB: return static_cast<const float*>(buf)[i];
        case ASIOSTFloat64LSB: return static_cast<float>(static_cast<const double*>(buf)[i]);
        case ASIOSTInt32LSB16: return static_cast<const int*>(buf)[i] / 32768.0f;
        case ASIOSTInt32LSB18: return static_cast<const int*>(buf)[i] / 131072.0f;
        case ASIOSTInt32LSB20: return static_cast<const int*>(buf)[i] / 524288.0f;
        case ASIOSTInt32LSB24: return static_cast<const int*>(buf)[i] / 8388608.0f;
        default: return 0.0f;
    }
}

void write_sample(void* buf, long type, int i, float v) {
    const double x = std::clamp(static_cast<double>(v), -1.0, 1.0);
    switch (type) {
        case ASIOSTInt16LSB: static_cast<short*>(buf)[i] = static_cast<short>(std::lrint(x * 32767.0)); break;
        case ASIOSTInt24LSB: {
            const int s = static_cast<int>(std::lrint(x * 8388607.0));
            auto* b = static_cast<unsigned char*>(buf) + 3 * i;
            b[0] = static_cast<unsigned char>(s & 0xFF);
            b[1] = static_cast<unsigned char>((s >> 8) & 0xFF);
            b[2] = static_cast<unsigned char>((s >> 16) & 0xFF);
            break;
        }
        case ASIOSTInt32LSB: static_cast<int*>(buf)[i] = static_cast<int>(std::lrint(x * 2147483647.0)); break;
        case ASIOSTFloat32LSB: static_cast<float*>(buf)[i] = static_cast<float>(x); break;
        case ASIOSTFloat64LSB: static_cast<double*>(buf)[i] = x; break;
        case ASIOSTInt32LSB16: static_cast<int*>(buf)[i] = static_cast<int>(std::lrint(x * 32767.0)); break;
        case ASIOSTInt32LSB18: static_cast<int*>(buf)[i] = static_cast<int>(std::lrint(x * 131071.0)); break;
        case ASIOSTInt32LSB20: static_cast<int*>(buf)[i] = static_cast<int>(std::lrint(x * 524287.0)); break;
        case ASIOSTInt32LSB24: static_cast<int*>(buf)[i] = static_cast<int>(std::lrint(x * 8388607.0)); break;
        default: break;
    }
}

class AsioHost {
public:
    static AsioHost& get() {
        static AsioHost h;
        return h;
    }

    bool load(const std::string& name, int rate, int buffer, int limit, std::string& error) {
        std::lock_guard<std::mutex> lk(mutex_);
        if (drv_ != nullptr) {
            if (name == name_) return true;
            error = "ASIO: only one driver at a time (" + name_ + " is in use)";
            return false;
        }
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const auto list = drivers();
        const auto it = std::find_if(list.begin(), list.end(), [&](const DriverEntry& d) { return d.name == name; });
        if (it == list.end()) {
            error = "ASIO driver not found: " + name;
            return false;
        }
        IASIO* d = nullptr;
        if (FAILED(CoCreateInstance(it->clsid, nullptr, CLSCTX_INPROC_SERVER, it->clsid, reinterpret_cast<void**>(&d))) || d == nullptr) {
            error = "ASIO: cannot load " + name;
            return false;
        }
        if (!d->init(GetDesktopWindow())) {
            char msg[128] = {};
            d->getErrorMessage(msg);
            error = "ASIO " + name + ": " + msg;
            d->Release();
            return false;
        }
        long ins = 0, outs = 0;
        d->getChannels(&ins, &outs);
        if (rate > 0 && d->canSampleRate(static_cast<ASIOSampleRate>(rate)) == ASE_OK) d->setSampleRate(static_cast<ASIOSampleRate>(rate));
        ASIOSampleRate sr = 48000;
        d->getSampleRate(&sr);
        long mn = 0, mx = 0, pref = 0, gran = 0;
        d->getBufferSize(&mn, &mx, &pref, &gran);
        long buf = buffer > 0 ? std::clamp<long>(buffer, mn, mx) : pref;
        const int cap = std::clamp(limit, 2, 512);
        ins_ = std::clamp<long>(ins, 0, cap);
        outs_ = std::clamp<long>(outs, 0, cap);
        infos_.assign(static_cast<std::size_t>(ins_ + outs_), ASIOBufferInfo{});
        for (long c = 0; c < ins_ + outs_; ++c) {
            auto& bi = infos_[static_cast<std::size_t>(c)];
            bi.isInput = c < ins_ ? ASIOTrue : ASIOFalse;
            bi.channelNum = c < ins_ ? c : c - ins_;
        }
        callbacks_.bufferSwitch = &AsioHost::buffer_switch;
        callbacks_.sampleRateDidChange = &AsioHost::rate_changed;
        callbacks_.asioMessage = &AsioHost::message;
        callbacks_.bufferSwitchTimeInfo = &AsioHost::buffer_switch_time;
        if (d->createBuffers(infos_.data(), ins_ + outs_, buf, &callbacks_) != ASE_OK) {
            error = "ASIO " + name + ": createBuffers failed";
            d->Release();
            return false;
        }
        types_.assign(infos_.size(), ASIOSTFloat32LSB);
        for (long c = 0; c < ins_ + outs_; ++c) {
            ASIOChannelInfo ci{};
            ci.channel = infos_[static_cast<std::size_t>(c)].channelNum;
            ci.isInput = infos_[static_cast<std::size_t>(c)].isInput;
            if (d->getChannelInfo(&ci) == ASE_OK) types_[static_cast<std::size_t>(c)] = ci.type;
        }
        post_output_ = d->outputReady() == ASE_OK;
        buf_ = buf;
        rate_ = static_cast<int>(sr);
        in_il_.assign(static_cast<std::size_t>(std::max<long>(1, ins_) * buf), 0.0f);
        out_il_.assign(static_cast<std::size_t>(std::max<long>(1, outs_) * buf), 0.0f);
        out_scratch_ = out_il_;
        name_ = name;
        drv_ = d;
        return true;
    }

    int add(Direction dir, DeviceCallback cb, bool master, std::string& error) {
        std::unique_lock<std::mutex> lk(mutex_);
        const int id = ++next_id_;
        auto& callbacks = dir == Direction::input ? in_cbs_ : out_cbs_;
        const auto position = master ? callbacks.begin() : callbacks.end();
        callbacks.insert(position, {id, std::move(cb)});
        if (running_) return id;
        IASIO* driver = drv_;
        lk.unlock();
        const bool started = driver && driver->start() == ASE_OK;
        lk.lock();
        running_ = started;
        lk.unlock();
        if (started) return id;
        remove(id);
        error = "the ASIO driver failed to start";
        return 0;
    }

    void remove(int id) {
        IASIO* release = nullptr;
        bool stop = false;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            auto drop = [&](auto& v) { v.erase(std::remove_if(v.begin(), v.end(), [&](const auto& p) { return p.first == id; }), v.end()); };
            drop(in_cbs_);
            drop(out_cbs_);
            if (!in_cbs_.empty() || !out_cbs_.empty() || drv_ == nullptr) return;
            release = drv_;
            drv_ = nullptr;
            stop = running_;
            running_ = false;
        }
        // Stop outside the lock: the driver waits for a running bufferSwitch, which takes the lock.
        if (stop) release->stop();
        release->disposeBuffers();
        release->Release();
        std::lock_guard<std::mutex> lk(mutex_);
        name_.clear();
    }

    int rate() const { return rate_; }
    int buffer() const { return static_cast<int>(buf_); }
    int ins() const { return static_cast<int>(ins_); }
    int outs() const { return static_cast<int>(outs_); }

private:
    static void buffer_switch(long index, ASIOBool) { get().process(index); }
    static ASIOTime* buffer_switch_time(ASIOTime* t, long index, ASIOBool) {
        get().process(index);
        return t;
    }
    static void rate_changed(ASIOSampleRate) {}
    static long message(long selector, long value, void*, double*) {
        switch (selector) {
            case kAsioSelectorSupported:
                return value == kAsioEngineVersion || value == kAsioResetRequest || value == kAsioSupportsTimeInfo ? 1 : 0;
            case kAsioEngineVersion: return 2;
            case kAsioSupportsTimeInfo: return 0;
            default: return 0;
        }
    }

    void process(long index) {
        std::lock_guard<std::mutex> lk(mutex_);
        if (drv_ == nullptr) return;
        const int n = static_cast<int>(buf_);
        if (ins_ > 0 && !in_cbs_.empty()) {
            for (long c = 0; c < ins_; ++c) {
                const auto& bi = infos_[static_cast<std::size_t>(c)];
                for (int i = 0; i < n; ++i) in_il_[static_cast<std::size_t>(i * ins_ + c)] = read_sample(bi.buffers[index], types_[static_cast<std::size_t>(c)], i);
            }
            for (auto& [id, cb] : in_cbs_) cb(in_il_.data(), n, static_cast<int>(ins_));
        }
        std::fill(out_il_.begin(), out_il_.end(), 0.0f);
        for (auto& [id, cb] : out_cbs_) {
            std::fill(out_scratch_.begin(), out_scratch_.end(), 0.0f);
            cb(out_scratch_.data(), n, static_cast<int>(outs_));
            for (std::size_t i = 0; i < out_il_.size(); ++i) out_il_[i] += out_scratch_[i];
        }
        for (long c = 0; c < outs_; ++c) {
            const auto k = static_cast<std::size_t>(ins_ + c);
            for (int i = 0; i < n; ++i) write_sample(infos_[k].buffers[index], types_[k], i, out_il_[static_cast<std::size_t>(i * outs_ + c)]);
        }
        if (post_output_) drv_->outputReady();
    }

    std::mutex mutex_;
    IASIO* drv_ = nullptr;
    std::string name_;
    long ins_ = 0, outs_ = 0, buf_ = 512;
    int rate_ = 48000, next_id_ = 0;
    bool running_ = false, post_output_ = false;
    std::vector<ASIOBufferInfo> infos_;
    std::vector<long> types_;
    ASIOCallbacks callbacks_{};
    std::vector<float> in_il_, out_il_, out_scratch_;
    std::vector<std::pair<int, DeviceCallback>> in_cbs_, out_cbs_;
};

class AsioDevice final : public AudioDevice {
public:
    AsioDevice(Direction dir, DeviceInfo info, const DeviceConfig& cfg) : dir_(dir), info_(std::move(info)),
        first_(cfg.asio_first), clock_(cfg.asio_clock), inputs_(cfg.asio_inputs) {
        const auto& host = AsioHost::get();
        const int available = dir == Direction::input ? host.ins() : std::max(0, host.outs() - first_);
        channels_ = std::max(1, cfg.channels > 0 ? std::min(cfg.channels, dir == Direction::input ? 64 : available) : available);
        if (dir == Direction::input && inputs_.empty())
            for (int c = 0; c < channels_; ++c) inputs_.push_back(c);
        scratch_.resize(static_cast<std::size_t>(host.buffer()) * channels_);
    }
    ~AsioDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return AsioHost::get().rate(); }
    int channels() const override { return channels_; }
    int buffer_frames() const override { return AsioHost::get().buffer(); }
    bool running() const override { return id_ != 0; }
    bool start(DeviceCallback cb, std::string& error) override {
        id_ = AsioHost::get().add(dir_, [this, cb = std::move(cb)](float* physical, int frames, int physical_channels) {
            if (dir_ == Direction::input) {
                for (int i = 0; i < frames; ++i)
                    for (int c = 0; c < channels_; ++c) {
                        const int source = inputs_[static_cast<std::size_t>(c)];
                        scratch_[static_cast<std::size_t>(i * channels_ + c)] =
                            source >= 0 && source < physical_channels ? physical[i * physical_channels + source] : 0.0f;
                    }
                cb(scratch_.data(), frames, channels_);
            } else {
                cb(scratch_.data(), frames, channels_);
                const int mapped = std::min(channels_, physical_channels - first_);
                for (int i = 0; i < frames; ++i)
                    for (int c = 0; c < mapped; ++c)
                        physical[i * physical_channels + first_ + c] = scratch_[static_cast<std::size_t>(i * channels_ + c)];
            }
        }, clock_, error);
        return id_ != 0;
    }
    void stop() override {
        if (id_ != 0) AsioHost::get().remove(id_);
        id_ = 0;
    }

private:
    Direction dir_;
    DeviceInfo info_;
    int id_ = 0;
    int first_ = 0, channels_ = 0;
    bool clock_ = false;
    std::vector<int> inputs_;
    std::vector<float> scratch_;
};

}  // namespace

std::vector<DeviceInfo> asio_list() {
    std::vector<DeviceInfo> out;
    for (const auto& d : drivers()) {
        if (d.name == "SoundBar Virtual ASIO" || d.name == "SoundBar Insert ASIO") continue;
        for (Direction dir : {Direction::output, Direction::input}) {
            DeviceInfo i;
            i.id = "asio:" + d.name;
            i.name = d.name + " (ASIO)";
            i.api = "asio";
            i.dir = dir;
            out.push_back(i);
        }
    }
    return out;
}

std::unique_ptr<AudioDevice> asio_open(Direction dir, const DeviceConfig& cfg, std::string& error) {
    const std::string name = cfg.id.substr(5);
    if (name == "SoundBar Virtual ASIO" || name == "SoundBar Insert ASIO") {
        error = "select the SoundBar ASIO device in the external audio application";
        return nullptr;
    }
    auto& host = AsioHost::get();
    if (!host.load(name, cfg.sample_rate, cfg.buffer_frames, cfg.asio_limit, error)) return nullptr;
    if ((dir == Direction::output && cfg.asio_first >= host.outs()) || (dir == Direction::input && host.ins() == 0)) {
        error = "the ASIO device does not offer the selected channels";
        host.remove(0);
        return nullptr;
    }
    DeviceInfo info;
    info.id = cfg.id;
    info.name = name + " (ASIO)";
    info.api = "asio";
    info.dir = dir;
    info.sample_rate = AsioHost::get().rate();
    return std::make_unique<AsioDevice>(dir, info, cfg);
}

bool asio_available() { return true; }

}  // namespace sb::engine
#else
namespace sb::engine {
std::vector<DeviceInfo> asio_list() { return {}; }
std::unique_ptr<AudioDevice> asio_open(Direction, const DeviceConfig& cfg, std::string& error) {
    error = "ASIO is not part of this build: " + cfg.id;
    return nullptr;
}
bool asio_available() { return false; }
}  // namespace sb::engine
#endif
