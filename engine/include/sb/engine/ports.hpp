#pragma once
// Ring buffer + adaptive resampler between a producer and a consumer running on different clocks
// (devices, VBAN streams) and the mix thread (architecture.md 5.2).

#include <atomic>
#include <cstdint>
#include <vector>

#include "sb/resampler.hpp"
#include "sb/rt.hpp"

namespace sb::engine {

// Audio from an input device (device thread) to the mix thread, resampled to the engine rate.
class InputPort {
public:
    void prepare(int device_rate, int engine_rate, int channels, int max_frames);
    void push(const float* data, int frames);               // device thread
    void pull(float* out, int frames, int out_channels);     // mix thread; maps channels, pads silence
    // A port may be re-prepared by its producer (VBAN rate change): the mix thread outputs silence meanwhile.
    void set_ready(bool r) { ready_.store(r, std::memory_order_release); }
    bool ready() const { return ready_.load(std::memory_order_acquire); }
    int channels() const { return channels_; }
    std::uint64_t underruns() const { return underruns_.load(); }
    double drift_ppm() const { return (drift_.factor() - 1.0) * 1e6; }

private:
    AudioRing ring_;
    Resampler rs_;
    DriftController drift_;
    std::vector<float> in_, out_;
    double nominal_ = 1.0;
    int channels_ = 2;
    std::atomic<std::uint64_t> underruns_{0};
    std::atomic<bool> ready_{true};
};

// Audio from the mix thread to an output device (device thread), resampled to the device rate.
class OutputPort {
public:
    void prepare(int engine_rate, int device_rate, int channels, int max_frames);
    void push(const float* data, int frames, int src_channels);  // mix thread; maps channels
    void pull(float* out, int frames);                            // device thread
    std::uint64_t underruns() const { return underruns_.load(); }
    int channels() const { return channels_; }

private:
    AudioRing ring_;
    Resampler rs_;
    DriftController drift_;
    std::vector<float> in_, map_;
    double nominal_ = 1.0;
    int channels_ = 2;
    std::atomic<std::uint64_t> underruns_{0};
};

}  // namespace sb::engine
