// Auto Latency app: opens a device with smaller and larger buffers one after the other, listens for dropouts
// (callbacks that arrive late) and suggests the smallest stable buffer plus a safety margin.
#include <algorithm>
#include <chrono>
#include <cmath>

#include "sb/engine/engine.hpp"

namespace sb::engine {
namespace {
int as_int_or(const std::optional<nlohmann::json>& v, int fallback) { return v && v->is_number() ? v->get<int>() : fallback; }
}  // namespace

nlohmann::json Engine::auto_latency(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("status"));
    if (action == "start") {
        if (latency_running_.load()) return {{"ok", true}, {"running", true}};
        if (!api_) return {{"ok", false}, {"error", "no audio API"}};
        if (latency_thread_.joinable()) latency_thread_.join();
        const std::string device = req.value("device", std::string());
        const Direction dir = req.value("dir", std::string("out")) == "in" ? Direction::input : Direction::output;
        const int min_buffer = std::clamp(as_int_or(store_->get("engine.auto_latency.min_buffer"), 64), 16, 4096);
        const int margin = std::clamp(as_int_or(store_->get("engine.auto_latency.margin"), 25), 0, 200);
        const int test_ms = std::clamp(req.value("test_ms", as_int_or(store_->get("engine.auto_latency.test_s"), 20) * 1000), 200, 300000);
        const int rate = engine_rate_;
        {
            std::lock_guard<std::mutex> lk(latency_mutex_);
            latency_state_ = {{"ok", true}, {"running", true}, {"results", nlohmann::json::array()}, {"suggestion", 0}, {"done", false}};
        }
        latency_cancel_.store(false);
        latency_running_.store(true);
        latency_thread_ = std::thread([=, this] {
            std::vector<int> sizes;
            for (int s = min_buffer; s <= 2048; s *= 2) sizes.push_back(s);
            if (sizes.empty() || sizes.back() < 2048) sizes.push_back(2048);
            int suggestion = 0;
            std::string error;
            for (int size : sizes) {
                if (latency_cancel_.load()) break;
                DeviceConfig cfg;
                cfg.id = device;
                cfg.buffer_frames = size;
                std::string err;
                auto dev = api_->open(dir, cfg, err);
                if (!dev) {
                    error = err;
                    break;
                }
                struct Probe {
                    std::atomic<int> callbacks{0}, late{0};
                    std::atomic<long long> last_us{0};
                } probe;
                const double period_us = 1e6 * size / std::max(8000, dev->sample_rate() > 0 ? dev->sample_rate() : rate);
                const auto t0 = std::chrono::steady_clock::now();
                auto cb = [&probe, period_us, t0, dir](float* data, int frames, int channels) {
                    if (dir == Direction::output) std::fill(data, data + static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels), 0.0f);
                    const long long now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
                    const long long prev = probe.last_us.exchange(now);
                    const int n = probe.callbacks.fetch_add(1);
                    if (n >= 3 && prev > 0 && static_cast<double>(now - prev) > 2.0 * period_us + 2000.0) probe.late.fetch_add(1);  // a dropout
                };
                if (!dev->start(cb, err)) {
                    error = err;
                    break;
                }
                for (int waited = 0; waited < test_ms && !latency_cancel_.load(); waited += 50) std::this_thread::sleep_for(std::chrono::milliseconds(50));
                dev->stop();
                dev.reset();
                const double expected = static_cast<double>(test_ms) * 1000.0 / period_us;
                const bool ok = probe.late.load() == 0 && probe.callbacks.load() >= 0.8 * expected;
                {
                    std::lock_guard<std::mutex> lk(latency_mutex_);
                    latency_state_["results"].push_back({{"buffer", size}, {"dropouts", probe.late.load()}, {"callbacks", probe.callbacks.load()}, {"ok", ok}});
                }
                if (ok && suggestion == 0) {
                    suggestion = static_cast<int>(std::ceil(size * (1.0 + margin / 100.0) / 16.0)) * 16;
                    break;  // the smallest stable size is enough
                }
            }
            std::lock_guard<std::mutex> lk(latency_mutex_);
            latency_state_["running"] = false;
            latency_state_["done"] = true;
            latency_state_["suggestion"] = suggestion;
            if (!error.empty()) latency_state_["error"] = error;
            latency_running_.store(false);
        });
        return {{"ok", true}, {"running", true}};
    }
    if (action == "cancel") {
        latency_cancel_.store(true);
    }
    std::lock_guard<std::mutex> lk(latency_mutex_);
    return latency_state_.is_null() ? nlohmann::json{{"ok", true}, {"running", false}, {"done", false}} : latency_state_;
}

}  // namespace sb::engine
