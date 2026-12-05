#pragma once
// Real-time building blocks (architecture.md 5.1): lock-free SPSC queue, interleaved audio ring,
// parameter smoothing and level helpers. Nothing here allocates after construction/prepare.

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sb {

inline std::size_t next_pow2(std::size_t n) {
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

// Single producer, single consumer queue of trivially copyable values.
template <typename T>
class SpscQueue {
public:
    explicit SpscQueue(std::size_t min_capacity) : buf_(next_pow2(min_capacity < 2 ? 2 : min_capacity)), mask_(buf_.size() - 1) {}

    bool push(const T& v) {
        const std::size_t w = write_.load(std::memory_order_relaxed);
        if (w - read_.load(std::memory_order_acquire) == buf_.size()) return false;
        buf_[w & mask_] = v;
        write_.store(w + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& out) {
        const std::size_t r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        out = buf_[r & mask_];
        read_.store(r + 1, std::memory_order_release);
        return true;
    }
    std::size_t size() const { return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire); }
    std::size_t capacity() const { return buf_.size(); }

private:
    std::vector<T> buf_;
    std::size_t mask_;
    std::atomic<std::size_t> write_{0};
    std::atomic<std::size_t> read_{0};
};

// Interleaved float ring buffer between two threads (device thread ↔ mix thread).
class AudioRing {
public:
    AudioRing() = default;
    void prepare(int channels, std::size_t capacity_frames) {
        channels_ = channels < 1 ? 1 : channels;
        frames_ = next_pow2(capacity_frames < 2 ? 2 : capacity_frames);
        data_.assign(frames_ * static_cast<std::size_t>(channels_), 0.0f);
        write_.store(0);
        read_.store(0);
    }
    int channels() const { return channels_; }
    std::size_t capacity() const { return frames_; }
    std::size_t fill() const { return static_cast<std::size_t>(write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire)); }
    std::size_t space() const { return frames_ - fill(); }

    // Writes up to `frames` frames; returns the number written (the rest is dropped: overrun).
    std::size_t write(const float* src, std::size_t frames) {
        const std::uint64_t w = write_.load(std::memory_order_relaxed);
        const std::size_t n = frames < space() ? frames : space();
        copy_in(w, src, n);
        write_.store(w + n, std::memory_order_release);
        return n;
    }
    // Reads up to `frames` frames; missing frames are filled with silence. Returns frames actually read.
    std::size_t read(float* dst, std::size_t frames) {
        const std::uint64_t r = read_.load(std::memory_order_relaxed);
        const std::size_t avail = fill();
        const std::size_t n = frames < avail ? frames : avail;
        copy_out(r, dst, n);
        if (n < frames) std::memset(dst + n * static_cast<std::size_t>(channels_), 0, (frames - n) * static_cast<std::size_t>(channels_) * sizeof(float));
        read_.store(r + n, std::memory_order_release);
        return n;
    }

private:
    void copy_in(std::uint64_t pos, const float* src, std::size_t n) {
        const std::size_t ch = static_cast<std::size_t>(channels_);
        const std::size_t start = static_cast<std::size_t>(pos & (frames_ - 1));
        const std::size_t first = n < frames_ - start ? n : frames_ - start;
        std::memcpy(data_.data() + start * ch, src, first * ch * sizeof(float));
        if (n > first) std::memcpy(data_.data(), src + first * ch, (n - first) * ch * sizeof(float));
    }
    void copy_out(std::uint64_t pos, float* dst, std::size_t n) const {
        const std::size_t ch = static_cast<std::size_t>(channels_);
        const std::size_t start = static_cast<std::size_t>(pos & (frames_ - 1));
        const std::size_t first = n < frames_ - start ? n : frames_ - start;
        std::memcpy(dst, data_.data() + start * ch, first * ch * sizeof(float));
        if (n > first) std::memcpy(dst + first * ch, data_.data(), (n - first) * ch * sizeof(float));
    }

    int channels_ = 1;
    std::size_t frames_ = 0;
    std::vector<float> data_;
    std::atomic<std::uint64_t> write_{0};
    std::atomic<std::uint64_t> read_{0};
};

// dB → linear; -144 dB and below count as silence.
inline float db_to_gain(float db) { return db <= -144.0f ? 0.0f : std::pow(10.0f, db / 20.0f); }
inline float gain_to_db(float g) { return g <= 1e-8f ? -144.0f : 20.0f * std::log10(g); }

// Linear ramp to a target over a fixed number of samples (avoids zipper noise, architecture.md 5.5).
class LinearSmoother {
public:
    void reset(float v) {
        cur_ = target_ = v;
        remaining_ = 0;
        step_ = 0;
    }
    void set_target(float t, int ramp_samples) {
        if (t == target_) return;
        target_ = t;
        if (ramp_samples <= 0) {
            cur_ = t;
            remaining_ = 0;
            return;
        }
        remaining_ = ramp_samples;
        step_ = (target_ - cur_) / static_cast<float>(ramp_samples);
    }
    float next() {
        if (remaining_ > 0) {
            cur_ += step_;
            if (--remaining_ == 0) cur_ = target_;
        }
        return cur_;
    }
    bool settled() const { return remaining_ == 0; }
    float current() const { return cur_; }
    float target() const { return target_; }

private:
    float cur_ = 0, target_ = 0, step_ = 0;
    int remaining_ = 0;
};

// Peak meter shared between the RT thread (update) and readers (take): keeps the maximum since the last read.
class PeakMeter {
public:
    void update(float abs_peak) {
        float cur = peak_.load(std::memory_order_relaxed);
        while (abs_peak > cur && !peak_.compare_exchange_weak(cur, abs_peak, std::memory_order_relaxed)) {
        }
    }
    float take() { return peak_.exchange(0.0f, std::memory_order_relaxed); }
    float peek() const { return peak_.load(std::memory_order_relaxed); }

private:
    std::atomic<float> peak_{0.0f};
};

}  // namespace sb
