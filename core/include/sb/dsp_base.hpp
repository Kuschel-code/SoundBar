#pragma once
// Biquad building blocks shared by dsp.hpp and dsp_tools.hpp.

#include <array>
#include <atomic>
#include <cstddef>
#include <vector>

namespace sb::dsp {

constexpr int kMaxDspChannels = 8;
constexpr int kMaxEqCells = 16;

enum class FilterType : int { peak = 0, lshelf, hshelf, lp, hp, notch, bp };
FilterType filter_type_from(const char* key);  // "peak", "lshelf" … (unknown → peak)

struct BiquadCoef {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};
// RBJ cookbook coefficients. q > 0; gain_db for peak/shelves.
BiquadCoef design(FilterType type, double fs, double freq, double q, double gain_db);
// Magnitude response in dB at frequency f (for tests and the UI curve).
double magnitude_db(const BiquadCoef& c, double fs, double f);

struct BiquadState {
    double z1 = 0, z2 = 0;
    float process(const BiquadCoef& c, float x) {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return static_cast<float>(y);
    }
    void reset() { z1 = z2 = 0; }
};

}  // namespace sb::dsp
