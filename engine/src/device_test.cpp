// Device Checker (architecture.md, app catalog "Device Checker"): opens one device on its own, next to the
// mix, and plays a test tone (output) or measures the level per channel (input).
//   {"op":"device_test","action":"start","dir":"out","device":"…","tone_hz":1000,"level_db":-20,"channel":-1}
//   {"op":"device_test","action":"status"}  → running, device, sample_rate, channels, peaks (dBFS, input)
//   {"op":"device_test","action":"stop"}
#include <array>
#include <atomic>
#include <cmath>

#include "sb/engine/engine.hpp"

namespace sb::engine {

nlohmann::json Engine::device_test(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("status"));
    if (action == "stop") {
        if (test_ && test_->dev) test_->dev->stop();
        test_.reset();
        return {{"ok", true}, {"running", false}};
    }
    if (action == "start") {
        if (test_ && test_->dev) test_->dev->stop();
        test_.reset();
        auto t = std::make_unique<DeviceTest>();
        t->dir = req.value("dir", std::string("out")) == "in" ? Direction::input : Direction::output;
        DeviceConfig cfg;
        // "id" is the request id in the control protocol, so the device has its own field; a string "id" is
        // still accepted for direct callers.
        if (req.contains("device")) cfg.id = req.value("device", std::string());
        else if (req.contains("id") && req["id"].is_string()) cfg.id = req["id"].get<std::string>();
        std::string err;
        t->dev = api_->open(t->dir, cfg, err);
        if (!t->dev) return {{"ok", false}, {"error", err.empty() ? "cannot open the device" : err}};
        const double hz = std::clamp(req.value("tone_hz", 1000.0), 20.0, 20000.0);
        t->inc = 2 * 3.14159265358979323846 * hz / t->dev->sample_rate();
        t->amp = static_cast<float>(std::pow(10.0, std::clamp(req.value("level_db", -20.0), -60.0, 0.0) / 20.0));
        t->channel = req.value("channel", -1);
        DeviceTest* p = t.get();
        DeviceCallback cb;
        if (t->dir == Direction::output) {
            cb = [p](float* data, int frames, int channels) {
                for (int i = 0; i < frames; ++i) {
                    const float v = p->amp * static_cast<float>(std::sin(p->phase));
                    p->phase += p->inc;
                    if (p->phase > 6.283185307179586) p->phase -= 6.283185307179586;
                    for (int c = 0; c < channels; ++c) data[i * channels + c] = p->channel < 0 || p->channel == c ? v : 0.0f;
                }
            };
        } else {
            cb = [p](float* data, int frames, int channels) {
                for (int c = 0; c < channels && c < static_cast<int>(p->peaks.size()); ++c) {
                    float m = 0;
                    for (int i = 0; i < frames; ++i) m = std::max(m, std::fabs(data[i * channels + c]));
                    auto& pk = p->peaks[static_cast<std::size_t>(c)];
                    if (m > pk.load(std::memory_order_relaxed)) pk.store(m, std::memory_order_relaxed);
                }
            };
        }
        if (!t->dev->start(cb, err)) return {{"ok", false}, {"error", err}};
        test_ = std::move(t);
    }
    if (!test_ || !test_->dev) return {{"ok", true}, {"running", false}};
    nlohmann::json peaks = nlohmann::json::array();
    if (test_->dir == Direction::input)
        for (int c = 0; c < std::min<int>(test_->dev->channels(), static_cast<int>(test_->peaks.size())); ++c) {
            const float v = test_->peaks[static_cast<std::size_t>(c)].exchange(0.0f);
            peaks.push_back(v > 1e-7f ? std::round(200.0 * std::log10(v)) / 10.0 : -144.0);
        }
    return {{"ok", true}, {"running", test_->dev->running()}, {"device", test_->dev->info().name},
            {"dir", test_->dir == Direction::input ? "in" : "out"}, {"sample_rate", test_->dev->sample_rate()},
            {"channels", test_->dev->channels()}, {"peaks", peaks}};
}

void Engine::stop_device_test() {
    if (test_ && test_->dev) test_->dev->stop();
    test_.reset();
}

}  // namespace sb::engine
