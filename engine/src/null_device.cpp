// Null audio API: timer-driven devices without hardware (CI, headless runs, tests).

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#include "sb/engine/audio_device.hpp"

namespace sb::engine {
namespace {

class NullDevice final : public AudioDevice {
public:
    NullDevice(DeviceInfo info, int sr, int ch, int buffer, double tone_hz)
        : info_(std::move(info)), sr_(sr), ch_(ch), buffer_(buffer), tone_(tone_hz) {}
    ~NullDevice() override { stop(); }

    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return sr_; }
    int channels() const override { return ch_; }
    int buffer_frames() const override { return buffer_; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        if (running_.load()) {
            error = "already running";
            return false;
        }
        cb_ = std::move(cb);
        running_.store(true);
        thread_ = std::thread([this] { loop(); });
        return true;
    }
    void stop() override {
        running_.store(false);
        if (thread_.joinable()) thread_.join();
    }

private:
    void loop() {
        using clock = std::chrono::steady_clock;
        std::vector<float> buf(static_cast<std::size_t>(buffer_ * ch_), 0.0f);
        const auto period = std::chrono::duration<double>(static_cast<double>(buffer_) / sr_);
        auto next = clock::now();
        double phase = 0;
        while (running_.load()) {
            if (info_.dir == Direction::input) {
                for (int i = 0; i < buffer_; ++i) {
                    const float v = tone_ > 0 ? static_cast<float>(0.25 * std::sin(phase)) : 0.0f;
                    phase += 2 * 3.14159265358979323846 * tone_ / sr_;
                    for (int c = 0; c < ch_; ++c) buf[static_cast<std::size_t>(i * ch_ + c)] = v;
                }
            }
            if (cb_) cb_(buf.data(), buffer_, ch_);
            next += std::chrono::duration_cast<clock::duration>(period);
            const auto now = clock::now();
            if (next < now - std::chrono::milliseconds(200)) next = now;  // fell far behind: resync
            std::this_thread::sleep_until(next);
        }
    }

    DeviceInfo info_;
    int sr_, ch_, buffer_;
    double tone_;
    DeviceCallback cb_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

class NullApi final : public AudioApi {
public:
    explicit NullApi(double tone) : tone_(tone) {}
    std::string name() const override { return "null"; }
    std::vector<DeviceInfo> list(std::string&) override {
        std::vector<DeviceInfo> out;
        for (int i = 0; i < 2; ++i) {
            out.push_back({"null:in:" + std::to_string(i), "Null input " + std::to_string(i + 1), "null", Direction::input, 2, 48000, i == 0});
            out.push_back({"null:out:" + std::to_string(i), "Null output " + std::to_string(i + 1), "null", Direction::output, 2, 48000, i == 0});
        }
        return out;
    }
    std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string&) override {
        DeviceInfo info;
        info.api = "null";
        info.dir = dir;
        info.id = cfg.id.empty() ? (dir == Direction::input ? "null:in:0" : "null:out:0") : cfg.id;
        info.name = info.id;
        info.sample_rate = cfg.sample_rate > 0 ? cfg.sample_rate : 48000;
        info.channels = cfg.channels > 0 ? cfg.channels : 2;
        const int buffer = cfg.buffer_frames > 0 ? cfg.buffer_frames : 480;
        return std::make_unique<NullDevice>(info, info.sample_rate, info.channels, buffer, dir == Direction::input ? tone_ : 0.0);
    }

private:
    double tone_;
};

}  // namespace

std::unique_ptr<AudioApi> make_null_api(double test_tone_hz) { return std::make_unique<NullApi>(test_tone_hz); }

#ifndef _WIN32
std::unique_ptr<AudioApi> make_wasapi_api() { return nullptr; }
#endif
#if !defined(__APPLE__) && !defined(__linux__)
std::unique_ptr<AudioApi> make_platform_audio_api() { return {}; }
#endif

}  // namespace sb::engine
