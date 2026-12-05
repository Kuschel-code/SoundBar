#pragma once
// Adaptive resampler and drift controller (architecture.md 5.2). Every device that does not run on the
// master clock goes through a ring buffer; the drift controller turns the ring's fill level into a small
// ratio correction, the resampler applies nominal ratio × correction.

#include <cstddef>
#include <vector>

namespace sb {

// Streaming 4-point Hermite resampler for interleaved audio with a ratio that may change every call.
// Latency: 2 input frames. Allocates only in prepare().
class Resampler {
public:
    void prepare(int channels, std::size_t max_in_frames);
    void reset();
    int channels() const { return channels_; }

    // ratio = input frames consumed per output frame (in_rate / out_rate × drift factor).
    // Consumes all of `in` (keeping what it still needs internally) and writes at most max_out frames.
    std::size_t process(const float* in, std::size_t in_frames, float* out, std::size_t max_out, double ratio);

    // Input frames held back internally (part of the latency).
    std::size_t buffered() const { return have_; }
    // Input frames still needed so that the next process() call can produce `out_frames` frames.
    std::size_t input_needed(std::size_t out_frames, double ratio) const;

private:
    int channels_ = 1;
    std::size_t capacity_ = 0;  // frames
    std::vector<float> buf_;
    std::size_t have_ = 0;      // frames in buf_
    double pos_ = 1.0;          // read position in buf_ (frames)
};

// PI controller: keeps a ring buffer at its target fill level by nudging the resampling ratio.
// fill > target means the consumer is too slow → the returned factor is > 1 (consume more input).
class DriftController {
public:
    void configure(double target_fill, double max_ppm, double kp = 2e-4, double ki = 2e-6);
    void reset() { integral_ = 0; factor_ = 1.0; }
    double update(double fill);
    double factor() const { return factor_; }

private:
    double target_ = 1, max_ = 500e-6, kp_ = 2e-4, ki_ = 2e-6;
    double integral_ = 0, factor_ = 1.0;
};

}  // namespace sb
