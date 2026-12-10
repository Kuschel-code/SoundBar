#pragma once
// Spectrum for the Analyzer app: radix-2 FFT, Hann window, log-spaced bands in dBFS, and a ring buffer the mix
// thread fills (a full-scale sine reads 0 dBFS).

#include <array>
#include <atomic>
#include <cstddef>
#include <span>
#include <vector>

namespace sb {

// n must be a power of two (≥ 2). In place, interleaved re/im as two arrays.
void fft_inplace(std::span<double> re, std::span<double> im);

// Level in dBFS of `bands` log-spaced bands between 20 Hz and min(20 kHz, fs/2) from the newest `n` samples.
std::vector<float> spectrum_bands_db(const float* x, std::size_t n, double fs, int bands);

// Mono ring buffer: the mix thread writes, the control thread copies the newest samples (relaxed atomics).
class SampleRing {
public:
    static constexpr std::size_t kSize = 32768;
    SampleRing();
    void push(const float* interleaved, int frames, int channels);  // mono = mean of the first two channels
    void newest(float* out, std::size_t n) const;                   // n ≤ kSize; oldest first
private:
    std::array<std::atomic<float>, kSize> buf_;
    std::atomic<std::size_t> pos_{0};
};

}  // namespace sb
