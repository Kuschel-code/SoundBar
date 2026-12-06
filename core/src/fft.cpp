#include "sb/fft.hpp"

#include <algorithm>
#include <cmath>

namespace sb {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

void fft_inplace(std::vector<double>& re, std::vector<double>& im) {
    const std::size_t n = re.size();
    if (n < 2 || (n & (n - 1)) != 0 || im.size() != n) return;
    for (std::size_t i = 1, j = 0; i < n; ++i) {  // bit reversal
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / static_cast<double>(len);
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (std::size_t i = 0; i < n; i += len) {
            double cr = 1.0, ci = 0.0;
            for (std::size_t k = 0; k < len / 2; ++k) {
                const std::size_t a = i + k, b = i + k + len / 2;
                const double xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
                re[b] = re[a] - xr;
                im[b] = im[a] - xi;
                re[a] += xr;
                im[a] += xi;
                const double t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
}

std::vector<float> spectrum_bands_db(const float* x, std::size_t n, double fs, int bands) {
    std::vector<float> out(static_cast<std::size_t>(std::max(1, bands)), -144.0f);
    if (n < 16 || (n & (n - 1)) != 0 || fs <= 0) return out;
    std::vector<double> re(n), im(n, 0.0);
    double wsum = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n - 1));
        re[i] = x[i] * w;
        wsum += w;
    }
    fft_inplace(re, im);
    const double hz_per_bin = fs / static_cast<double>(n);
    const double f_lo = 20.0, f_hi = std::min(20000.0, fs / 2.0 - hz_per_bin);
    const double ratio = std::pow(f_hi / f_lo, 1.0 / static_cast<double>(out.size()));
    for (std::size_t b = 0; b < out.size(); ++b) {
        const double a = f_lo * std::pow(ratio, static_cast<double>(b)), c = f_lo * std::pow(ratio, static_cast<double>(b + 1));
        const std::size_t k0 = static_cast<std::size_t>(std::floor(a / hz_per_bin));
        const std::size_t k1 = std::max(k0, static_cast<std::size_t>(std::ceil(c / hz_per_bin)));
        double peak = 0;  // strongest bin of the band: a pure tone shows its level whatever the band width
        for (std::size_t k = std::max<std::size_t>(1, k0); k <= k1 && k < n / 2; ++k) peak = std::max(peak, std::hypot(re[k], im[k]));
        const double amp = 2.0 * peak / wsum;  // full-scale sine → 1.0
        out[b] = amp < 1e-7 ? -144.0f : static_cast<float>(20.0 * std::log10(amp));
    }
    return out;
}

SampleRing::SampleRing() {
    for (auto& v : buf_) v.store(0.0f, std::memory_order_relaxed);
}

void SampleRing::push(const float* f, int frames, int channels) {
    std::size_t p = pos_.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; ++i) {
        const float m = channels >= 2 ? 0.5f * (f[i * channels] + f[i * channels + 1]) : f[i * channels];
        buf_[p & (kSize - 1)].store(m, std::memory_order_relaxed);
        ++p;
    }
    pos_.store(p, std::memory_order_release);
}

void SampleRing::newest(float* out, std::size_t n) const {
    n = std::min(n, kSize);
    const std::size_t end = pos_.load(std::memory_order_acquire);
    for (std::size_t i = 0; i < n; ++i) out[i] = buf_[(end - n + i) & (kSize - 1)].load(std::memory_order_relaxed);
}

}  // namespace sb
