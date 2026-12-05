#include "sb/resampler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sb {
namespace {

inline float hermite(float xm1, float x0, float x1, float x2, float t) {
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

}  // namespace

void Resampler::prepare(int channels, std::size_t max_in_frames) {
    channels_ = channels < 1 ? 1 : channels;
    capacity_ = 2 * max_in_frames + 8;
    buf_.assign(capacity_ * static_cast<std::size_t>(channels_), 0.0f);
    reset();
}

void Resampler::reset() {
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    have_ = 1;  // one silent frame acts as x[-1] for the first real sample
    pos_ = 1.0;
}

std::size_t Resampler::process(const float* in, std::size_t in_frames, float* out, std::size_t max_out, double ratio) {
    const std::size_t ch = static_cast<std::size_t>(channels_);
    if (ratio <= 0) ratio = 1.0;
    // Append the new input; on overflow the oldest frames are dropped (only if the caller misuses max_out).
    if (have_ + in_frames > capacity_) {
        const std::size_t drop = std::min(have_, have_ + in_frames - capacity_);
        std::memmove(buf_.data(), buf_.data() + drop * ch, (have_ - drop) * ch * sizeof(float));
        have_ -= drop;
        pos_ = std::max(1.0, pos_ - static_cast<double>(drop));
        in_frames = std::min(in_frames, capacity_ - have_);
    }
    if (in_frames > 0) std::memcpy(buf_.data() + have_ * ch, in, in_frames * ch * sizeof(float));
    have_ += in_frames;

    std::size_t produced = 0;
    while (produced < max_out) {
        const std::size_t i = static_cast<std::size_t>(pos_);
        if (i < 1 || i + 2 >= have_) break;
        const float t = static_cast<float>(pos_ - static_cast<double>(i));
        const float* xm1 = buf_.data() + (i - 1) * ch;
        float* o = out + produced * ch;
        for (std::size_t c = 0; c < ch; ++c) o[c] = hermite(xm1[c], xm1[ch + c], xm1[2 * ch + c], xm1[3 * ch + c], t);
        ++produced;
        pos_ += ratio;
    }
    // Drop everything before x[-1] of the next output frame.
    const std::size_t keep_from = static_cast<std::size_t>(pos_) >= 1 ? static_cast<std::size_t>(pos_) - 1 : 0;
    const std::size_t drop = std::min(keep_from, have_);
    if (drop > 0) {
        std::memmove(buf_.data(), buf_.data() + drop * ch, (have_ - drop) * ch * sizeof(float));
        have_ -= drop;
        pos_ -= static_cast<double>(drop);
    }
    return produced;
}

std::size_t Resampler::input_needed(std::size_t out_frames, double ratio) const {
    if (out_frames == 0) return 0;
    if (ratio <= 0) ratio = 1.0;
    const double last = pos_ + static_cast<double>(out_frames - 1) * ratio;
    const auto need = static_cast<std::size_t>(std::floor(last)) + 3;
    return need > have_ ? need - have_ : 0;
}

void DriftController::configure(double target_fill, double max_ppm, double kp, double ki) {
    target_ = target_fill > 0 ? target_fill : 1;
    max_ = max_ppm * 1e-6;
    kp_ = kp;
    ki_ = ki;
    reset();
}

double DriftController::update(double fill) {
    const double err = (fill - target_) / target_;
    integral_ += err;
    // Anti-windup: the integral alone may not exceed the correction limit.
    const double imax = ki_ > 0 ? max_ / ki_ : 0;
    integral_ = std::clamp(integral_, -imax, imax);
    const double corr = std::clamp(kp_ * err + ki_ * integral_, -max_, max_);
    factor_ = 1.0 + corr;
    return factor_;
}

}  // namespace sb
