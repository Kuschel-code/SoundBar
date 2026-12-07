// ALSA is loaded from the system at runtime, so the portable archive needs no development libraries.
#include "sb/engine/audio_device.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace sb::engine {
namespace {
struct Pcm;
using Frames = unsigned long;
using SignedFrames = long;
// Stable constants from the ALSA PCM ABI, used with the runtime library.
constexpr int kPlayback = 0;
constexpr int kCapture = 1;
constexpr int kNonblock = 1;
constexpr int kInterleaved = 3;
constexpr std::string_view kPrefix = "alsa:";

struct Alsa {
    void* lib = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    int (*open)(Pcm**, const char*, int, int) = symbol<decltype(open)>("snd_pcm_open");
    int (*close)(Pcm*) = symbol<decltype(close)>("snd_pcm_close");
    int (*start)(Pcm*) = symbol<decltype(start)>("snd_pcm_start");
    int (*drop)(Pcm*) = symbol<decltype(drop)>("snd_pcm_drop");
    int (*prepare)(Pcm*) = symbol<decltype(prepare)>("snd_pcm_prepare");
    int (*wait)(Pcm*, int) = symbol<decltype(wait)>("snd_pcm_wait");
    int (*format)(const char*) = symbol<decltype(format)>("snd_pcm_format_value");
    int (*params)(Pcm*, int, int, unsigned, unsigned, int, unsigned) = symbol<decltype(params)>("snd_pcm_set_params");
    int (*period)(Pcm*, Frames*, Frames*) = symbol<decltype(period)>("snd_pcm_get_params");
    SignedFrames (*read)(Pcm*, void*, Frames) = symbol<decltype(read)>("snd_pcm_readi");
    SignedFrames (*write)(Pcm*, const void*, Frames) = symbol<decltype(write)>("snd_pcm_writei");
    const char* (*error)(int) = symbol<decltype(error)>("snd_strerror");
    int (*hints)(int, const char*, void***) = symbol<decltype(hints)>("snd_device_name_hint");
    char* (*hint)(const void*, const char*) = symbol<decltype(hint)>("snd_device_name_get_hint");
    int (*free_hints)(void**) = symbol<decltype(free_hints)>("snd_device_name_free_hint");

    ~Alsa() { if (lib) dlclose(lib); }
    bool ready() const {
        return open && close && start && drop && prepare && wait && format && params && period && read && write && error && hints && hint && free_hints;
    }
private:
    template <class T> T symbol(const char* name) { return lib ? reinterpret_cast<T>(dlsym(lib, name)) : nullptr; }
};

class AlsaDevice final : public AudioDevice {
public:
    AlsaDevice(std::shared_ptr<Alsa> alsa, Pcm* pcm, DeviceInfo info, int block)
        : alsa_(std::move(alsa)), pcm_(pcm), info_(std::move(info)), block_(block) {}
    ~AlsaDevice() override { stop(); alsa_->close(pcm_); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return info_.sample_rate; }
    int channels() const override { return info_.channels; }
    int buffer_frames() const override { return block_; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        if (worker_.joinable()) { error = "ALSA device is already running"; return false; }
        const int setup = prepare();
        if (setup < 0) { error = alsa_->error(setup); return false; }
        buffer_.resize(static_cast<std::size_t>(block_ * channels()));
        callback_ = std::move(cb);
        running_.store(true);
        worker_ = std::thread([this] { loop(); });
        return true;
    }
    void stop() override {
        running_.store(false);
        if (worker_.joinable()) { worker_.join(); alsa_->drop(pcm_); }
    }
private:
    int prepare() const {
        const int r = alsa_->prepare(pcm_);
        return r >= 0 && info_.dir == Direction::input ? alsa_->start(pcm_) : r;
    }
    void loop() {
        const bool capture = info_.dir == Direction::input;
        Frames done = static_cast<Frames>(block_);
        while (running_.load()) {
            const int ready = alsa_->wait(pcm_, 50);
            if (ready == 0 || ready == -EINTR || ready == -EAGAIN) continue;
            SignedFrames result = ready;
            if (ready > 0) {
                if (capture) {
                    result = alsa_->read(pcm_, buffer_.data(), static_cast<Frames>(block_));
                    if (result > 0) callback_(buffer_.data(), static_cast<int>(result), channels());
                } else {
                    if (done == static_cast<Frames>(block_)) { callback_(buffer_.data(), block_, channels()); done = 0; }
                    result = alsa_->write(pcm_, buffer_.data() + done * static_cast<Frames>(channels()), static_cast<Frames>(block_) - done);
                    if (result > 0) done += static_cast<Frames>(result);
                }
            }
            if (result >= 0 || result == -EAGAIN || result == -EINTR) continue;
            if ((result != -EPIPE && result != -ESTRPIPE) || prepare() < 0) break;
        }
        running_.store(false);
    }
    std::shared_ptr<Alsa> alsa_;
    Pcm* pcm_;
    DeviceInfo info_;
    int block_;
    DeviceCallback callback_;
    std::vector<float> buffer_;
    std::atomic<bool> running_{false};
    std::thread worker_;
};

class AlsaApi final : public AudioApi {
public:
    explicit AlsaApi(std::shared_ptr<Alsa> alsa) : alsa_(std::move(alsa)) {}
    std::string name() const override { return "alsa"; }
    std::vector<DeviceInfo> list(std::string&) override {
        std::vector<DeviceInfo> devices;
        devices.push_back(info("default", "System default microphone", Direction::input));
        devices.push_back(info("default", "System default speakers", Direction::output));
        void** hints = nullptr;
        if (alsa_->hints(-1, "pcm", &hints) < 0 || !hints) return devices;
        for (void** p = hints; *p; ++p) {
            const auto field = [&](const char* key) {
                std::unique_ptr<char, decltype(&std::free)> value(alsa_->hint(*p, key), std::free);
                return value ? std::string(value.get()) : std::string{};
            };
            auto id = field("NAME");
            // Plug devices accept interleaved floats and convert when the hardware needs another format.
            if (!id.starts_with("plughw:")) continue;
            auto name = field("DESC");
            if (name.empty()) name = id;
            for (auto& ch : name) if (ch == '\n') ch = ' ';
            const auto direction = field("IOID");
            if (direction != "Output") devices.push_back(info(id, name, Direction::input));
            if (direction != "Input") devices.push_back(info(id, name, Direction::output));
        }
        alsa_->free_hints(hints);
        return devices;
    }

    std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string& error) override {
        const auto id = cfg.id.empty() ? std::string("alsa:default") : cfg.id;
        std::string ignored;
        const auto devices = list(ignored);
        const auto selected = std::find_if(devices.begin(), devices.end(), [&](const auto& d) { return d.dir == dir && d.id == id; });
        if (selected == devices.end()) { error = "ALSA device is not available"; return {}; }
        DeviceInfo endpoint = *selected;
        const auto pcm_id = id.substr(kPrefix.size());
        Pcm* pcm = nullptr;
        int result = alsa_->open(&pcm, pcm_id.c_str(), dir == Direction::input ? kCapture : kPlayback, kNonblock);
        if (result < 0) { error = alsa_->error(result); return {}; }
        endpoint.sample_rate = std::clamp(cfg.sample_rate > 0 ? cfg.sample_rate : 48000, 8000, 192000);
        endpoint.channels = std::clamp(cfg.channels > 0 ? cfg.channels : (dir == Direction::input ? 1 : 2), 1, 8);
        const int frames = std::clamp(cfg.buffer_frames > 0 ? cfg.buffer_frames : 480, 64, 4096);
        const auto time = static_cast<unsigned>(std::max(10000LL, 2000000LL * frames / endpoint.sample_rate));
        const int format = alsa_->format("FLOAT_LE");
        result = alsa_->params(pcm, format, kInterleaved, static_cast<unsigned>(endpoint.channels),
                               static_cast<unsigned>(endpoint.sample_rate), 1, time);
        if (result < 0) { error = alsa_->error(result); alsa_->close(pcm); return {}; }
        Frames buffer = 0, period = 0;
        const auto block = alsa_->period(pcm, &buffer, &period) == 0 && period > 0 ? std::min<Frames>(period, 4096) : static_cast<Frames>(frames);
        return std::make_unique<AlsaDevice>(alsa_, pcm, std::move(endpoint), static_cast<int>(block));
    }
private:
    static DeviceInfo info(std::string_view id, const std::string& name, Direction dir) {
        return {std::string(kPrefix) + std::string(id), name, "alsa", dir, dir == Direction::input ? 1 : 2, 48000,
                id == "default", dir == Direction::input ? "microphone" : "speakers", "other"};
    }
    std::shared_ptr<Alsa> alsa_;
};
}  // namespace

std::unique_ptr<AudioApi> make_platform_audio_api() {
    auto alsa = std::make_shared<Alsa>();
    if (!alsa->ready()) return {};
    return std::make_unique<AlsaApi>(std::move(alsa));
}
}  // namespace sb::engine
