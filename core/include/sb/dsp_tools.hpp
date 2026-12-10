#pragma once
// Processors of the extra channel tools that come with the optional apps (docs/apps.md): Voice Tools (de-esser,
// expander, exciter, saturation), Ducking, Loudness (LUFS meter + normalization), Headphones (crossfeed) and
// Bass Shaker. Their parameters (ToolsParams, BusToolsParams) live in dsp.hpp. Same rules as there: the mix thread
// reads the atomics once per block, no allocation after prepare().

#include <array>
#include <atomic>
#include <cstddef>
#include <vector>

#include "sb/dsp_base.hpp"

namespace sb::dsp {

struct ToolsParams;     // dsp.hpp
struct BusToolsParams;  // dsp.hpp

// Peak/RMS envelope helper shared by the dynamics tools (levels in dB, one value per call).
struct Envelope {
    double level = 0;  // linear
    // attack/release time constants in ms; returns the new level in dB
    float follow(float x, double attack_ms, double release_ms, double fs, int frames);
};

class DeEsser {
public:
    void prepare(double fs, int channels);
    void process(const ToolsParams& p, float* buf, int frames, int channels);
    float reduction_db() const { return red_db_; }
private:
    double fs_ = 48000;
    float freq_ = -1;
    BiquadCoef bp_;
    std::array<BiquadState, kMaxDspChannels> st_{};
    double env_ = 0, gain_ = 1;
    float red_db_ = 0;
};

class Expander {
public:
    void prepare(double fs) { fs_ = fs; env_ = 0; gain_ = 1; }
    void process(const ToolsParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000, env_ = 0, gain_ = 1;
};

class Exciter {
public:
    void prepare(double fs, int channels);
    void process(const ToolsParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    float freq_ = -1;
    BiquadCoef hp_;
    std::array<BiquadState, kMaxDspChannels> in_{}, out_{};
    std::array<double, kMaxDspChannels> dc_{};
};

class Saturation {
public:
    void process(const ToolsParams& p, float* buf, int frames, int channels);
};

// Lowers the strip while the trigger strip is above its threshold.
class Ducker {
public:
    void prepare(double fs) { fs_ = fs; gain_db_ = 0; hold_left_ = 0; }
    void process(const ToolsParams& p, float trigger_db, float* buf, int frames, int channels);
    float reduction_db() const { return -gain_db_; }
private:
    double fs_ = 48000, gain_db_ = 0;
    int hold_left_ = 0;
};

// Loudness after ITU-R BS.1770 / EBU R128: K-weighting, 400 ms momentary and 3 s short-term, in LUFS.
class Loudness {
public:
    void prepare(double fs, int channels);
    void measure(const float* buf, int frames, int channels);
    float momentary() const { return momentary_; }
    float short_term() const { return short_term_; }
private:
    double fs_ = 48000;
    BiquadCoef shelf_, hp_;
    std::array<BiquadState, kMaxDspChannels> sh_{}, hs_{};
    double ms_m_ = 0, ms_s_ = 0;  // exponentially averaged mean square of the weighted signal (channels summed)
    float momentary_ = -144, short_term_ = -144;
};

// Moves the level of the strip towards the target loudness (slowly, so it does not pump).
class LoudNorm {
public:
    void prepare(double fs) { fs_ = fs; gain_db_ = 0; }
    void process(const ToolsParams& p, float short_term_lufs, float* buf, int frames, int channels);
    float gain_db() const { return static_cast<float>(gain_db_); }
private:
    double fs_ = 48000, gain_db_ = 0, prev_lin_ = 1;
};

// Spectral noise reduction: 512-point STFT (50 % overlap), the noise floor of every bin is tracked as a slowly rising
// minimum, bins close to it are turned down. Adds 512 samples of delay while it is on.
class NoiseFilter {
public:
    void prepare(double fs, int channels);
    void process(const ToolsParams& p, float* buf, int frames, int channels);
private:
    static constexpr int kN = 512, kHop = 256;
    struct Chan {
        std::array<float, kN> in{};        // analysis frame: previous hop, then the hop being collected
        std::array<float, kHop> tail{}, ready{}, next{};  // overlap-add tail, finished hop being played, hop finished by the last frame
        int fill = 0;                      // samples collected towards the next hop
        std::array<double, kN / 2 + 1> noise{}, smooth{}, gain{};
        bool primed = false;
    };
    void frame(Chan& c, double amount, bool voice);
    std::array<double, kN> real_{}, imaginary_{};
    std::array<Chan, kMaxDspChannels> ch_{};
    std::array<float, kN> window_{};
};

// Virtual surround on a 6 or 8 channel bus (L R C LFE SL SR [BL BR]): every speaker is placed around the head with
// a time and level difference between the ears (head model); the result is stereo in the first two channels.
class Hrtf {
public:
    void prepare(double fs);
    void process(const BusToolsParams& p, float* buf, int frames, int channels);
private:
    static constexpr int kLine = 128;
    double fs_ = 48000;
    std::array<std::array<float, kLine>, 8> line_{};   // delay line per speaker (far ear)
    std::array<BiquadState, 8> shadow_{};              // head shadow low-pass per speaker (far ear)
    std::array<BiquadCoef, 8> coef_{};
    std::array<int, 8> delay_{};
    std::size_t pos_ = 0;
    bool ready_ = false;
};

// Headphone crossfeed: a low-passed, delayed and attenuated copy of each side goes to the other ear.
class Crossfeed {
public:
    void prepare(double fs);
    void process(const BusToolsParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    float cutoff_ = -1;
    BiquadCoef lp_;
    BiquadState st_[2];
    std::array<float, 64> line_[2]{};
    std::size_t pos_ = 0;
};

// Bass shaker bus: low-pass (12 … 48 dB/oct), compressor and delay compensation.
class Shaker {
public:
    void prepare(double fs, int channels);
    void process(const BusToolsParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    int channels_ = 2;
    float freq_ = -1;
    BiquadCoef lp_;
    std::array<std::array<BiquadState, 4>, kMaxDspChannels> st_{};
    double env_ = 0;
    std::vector<float> line_;
    std::size_t len_ = 0, pos_ = 0;
};

}  // namespace sb::dsp
