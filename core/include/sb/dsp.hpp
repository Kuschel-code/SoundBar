#pragma once
// Channel DSP (architecture.md 5.4, phase 4): biquad EQ, gate, compressor, limiter, pan, trim, delay.
// Parameters are atomics written by the control thread; the mix thread reads them once per block and
// recomputes coefficients only when a value changed. No allocation after prepare().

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

// ─── Parameters (control thread writes, mix thread reads) ───────────────────

struct EqCellParams {
    std::atomic<bool> on{true};
    std::atomic<int> type{0};     // FilterType
    std::atomic<int> stages{1};   // 1 … 4 for 12 … 48 dB/oct (low/high-pass)
    std::atomic<float> freq{1000}, gain{0}, q{1.41f};
};

struct EqParams {
    std::atomic<bool> on{false};
    std::atomic<bool> link{true};  // channel 0 settings for all channels
    std::atomic<int> cells{6};
    std::array<std::array<EqCellParams, kMaxEqCells>, kMaxDspChannels> ch;
};

struct DynParams {
    // Compressor
    std::atomic<float> comp_amount{0}, comp_ratio{1}, comp_threshold{-20}, comp_attack{10}, comp_release{50}, comp_knee{0.5f};
    std::atomic<float> comp_gain_in{0}, comp_gain_out{0};
    std::atomic<bool> comp_makeup{false};
    // Gate
    std::atomic<float> gate_amount{0}, gate_threshold{-60}, gate_damping{-60}, gate_attack{0}, gate_hold{500}, gate_release{1000};
};

struct StripDspParams {
    std::atomic<float> send_reverb{0}, send_delay{0};       // 0 … 10
    std::atomic<bool> post_reverb{false}, post_delay{false};
    std::atomic<float> trim{0};
    std::atomic<bool> phase{false};
    std::atomic<float> pan_x{0};
    std::atomic<float> limit{12};   // dB; ≥ 12 = off
    DynParams dyn;
    EqParams eq;
    void copy_from(const StripDspParams& o);
};

struct BusDspParams {
    std::atomic<float> ret_reverb{0}, ret_delay{0};         // 0 … 10
    std::atomic<float> limit{0};    // dB below full scale; ≥ 0 = off
    std::atomic<float> delay_ms{0};
    EqParams eq;
    void copy_from(const BusDspParams& o);
};

// ─── Processors (mix thread) ────────────────────────────────────────────────

class Eq {
public:
    void prepare(double fs, int channels);
    void process(const EqParams& p, float* buf, int frames, int channels);
private:
    struct Cell {
        float freq = -1, gain = 0, q = 0;
        int type = -1, stages = 0;
        bool on = false;
        BiquadCoef c;
        std::array<BiquadState, 4> st{};
    };
    double fs_ = 48000;
    int channels_ = 2;
    std::array<std::array<Cell, kMaxEqCells>, kMaxDspChannels> cells_{};
};

class Compressor {
public:
    void prepare(double fs) { fs_ = fs; env_ = 0; }
    void process(const DynParams& p, float* buf, int frames, int channels);
    float gain_reduction_db() const { return gr_db_; }
private:
    double fs_ = 48000, env_ = 0;
    float gr_db_ = 0;
};

class Gate {
public:
    void prepare(double fs) { fs_ = fs; env_ = 0; gain_ = 1; hold_left_ = 0; }
    void process(const DynParams& p, float* buf, int frames, int channels);
    bool open() const { return gain_ > 0.5; }
private:
    double fs_ = 48000, env_ = 0, gain_ = 1;
    int hold_left_ = 0;
};

// Peak limiter without lookahead ("yellow"): instant attack, smooth release.
class Limiter {
public:
    void prepare(double fs) { fs_ = fs; gain_ = 1; }
    void process(float threshold_db, float* buf, int frames, int channels);
private:
    double fs_ = 48000, gain_ = 1;
};

class Delay {
public:
    void prepare(double fs, int channels, double max_ms);
    void process(float ms, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    int channels_ = 2;
    std::size_t len_ = 0, pos_ = 0;
    std::vector<float> line_;
};

// ─── Effect buses (reverb, multitap delay) ──────────────────────────────────

constexpr int kMaxTaps = 16;

struct FxParams {
    // Reverb
    std::atomic<bool> rev_on{true};
    std::atomic<float> rev_predelay{20}, rev_decay{100}, rev_drywet{100}, rev_low{0}, rev_high{0};
    // Delay
    std::atomic<bool> dly_on{true};
    std::atomic<float> dly_feedback{30}, dly_lpf{20000}, dly_hpf{20};
    struct Tap {
        std::atomic<bool> on{false};
        std::atomic<float> time{500}, gain{-24}, pan{0};
    };
    std::array<Tap, kMaxTaps> taps;
    void copy_from(const FxParams& o);
};

// Stereo reverb in the style of Freeverb: 8 parallel damped combs + 4 allpasses per side.
class Reverb {
public:
    void prepare(double fs);
    // in/out: interleaved stereo; output is wet only (the return level mixes it into the buses).
    void process(const FxParams& p, const float* in, float* out, int frames);
private:
    struct Comb { std::vector<float> buf; std::size_t pos = 0; float store = 0; };
    struct Allpass { std::vector<float> buf; std::size_t pos = 0; };
    double fs_ = 48000;
    std::array<std::array<Comb, 8>, 2> comb_;
    std::array<std::array<Allpass, 4>, 2> ap_;
    std::vector<float> pre_;
    std::size_t pre_pos_ = 0;
    BiquadState low_[2], high_[2];
    float cached_low_ = 0, cached_high_ = 0;
    BiquadCoef low_c_, high_c_;
};

// Stereo multitap delay with feedback and band limiting.
class MultiTap {
public:
    void prepare(double fs, double max_ms = 8000);
    void process(const FxParams& p, const float* in, float* out, int frames);
private:
    double fs_ = 48000;
    std::vector<float> line_;  // interleaved stereo
    std::size_t len_ = 0, pos_ = 0;
    BiquadState lp_[2], hp_[2];
    float lpf_ = -1, hpf_ = -1;
    BiquadCoef lp_c_, hp_c_;
};

// Strip chain before the fader: trim/phase → gate → compressor → EQ → pan. Limiter after the fader.
class StripChain {
public:
    void prepare(double fs, int channels);
    void pre_fader(const StripDspParams& p, float* buf, int frames, int channels);
    void post_fader(const StripDspParams& p, float* buf, int frames, int channels);
    const Compressor& comp() const { return comp_; }
private:
    Gate gate_;
    Compressor comp_;
    Eq eq_;
    Limiter lim_;
};

class BusChain {
public:
    void prepare(double fs, int channels, double max_delay_ms = 500);
    void process(const BusDspParams& p, float* buf, int frames, int channels);
private:
    Eq eq_;
    Limiter lim_;
    Delay delay_;
};

}  // namespace sb::dsp
