#pragma once
// Channel DSP (architecture.md 5.4, phase 4): biquad EQ, gate, compressor, limiter, pan, trim, delay.
// Parameters are atomics written by the control thread; the mix thread reads them once per block and
// recomputes coefficients only when a value changed. No allocation after prepare().

#include <array>
#include <atomic>
#include <cstddef>
#include <vector>

#include "sb/dsp_base.hpp"
#include "sb/dsp_tools.hpp"

namespace sb::dsp {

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

// Tone and voice modules of a strip (architecture.md 5.4): Intellipan color/modulation, voice modeler,
// 3-band EQ, karaoke. Behaviour of the original is not published; the assumptions are in deviations.md.
struct ToneParams {
    std::atomic<float> color_x{0}, color_y{0};   // tone tilt −0.5 … 0.5, presence 0 … 1
    std::atomic<float> mod_x{0}, mod_y{0};       // chorus rate −0.5 … 0.5, chorus depth 0 … 1
    std::atomic<bool> voice_on{false};
    std::atomic<float> voice_pitch{0}, voice_formant{0}, voice_drywet{100};  // semitones, semitones, −100 … 100 %
    std::atomic<float> eq3_bass{0}, eq3_mid{0}, eq3_treble{0};
    std::atomic<float> eq3_bass_f{100}, eq3_mid_f{1000}, eq3_treble_f{8000};
    std::atomic<int> karaoke{0};                 // 0 off, 1 K-m, 2 K-1, 3 K-2, 4 Kv
    std::atomic<float> kar_low{200}, kar_high{4000};
    void copy_from(const ToneParams& o);
};

struct ToolsParams {
    // De-esser
    std::atomic<bool> deess_on{false};
    std::atomic<float> deess_freq{6500}, deess_threshold{-30}, deess_reduction{-6};
    // Expander
    std::atomic<bool> exp_on{false};
    std::atomic<float> exp_threshold{-50}, exp_ratio{2}, exp_attack{5}, exp_release{200};
    // Exciter (0 odd, 1 even, 2 both)
    std::atomic<float> exc_amount{0}, exc_freq{3000};
    std::atomic<int> exc_harmonics{1};
    // Saturation (0 tape, 1 tube, 2 soft clip)
    std::atomic<float> sat_drive{0}, sat_mix{100};
    std::atomic<int> sat_kind{0};
    // Ducking: source = index of the trigger strip, −1 = none
    std::atomic<bool> duck_on{false};
    std::atomic<int> duck_source{-1};
    std::atomic<float> duck_depth{-12}, duck_threshold{-40}, duck_attack{10}, duck_hold{300}, duck_release{500};
    // Loudness normalization (speed 0 slow, 1 medium, 2 fast)
    std::atomic<bool> loud_on{false};
    std::atomic<float> loud_target{-16}, loud_max_gain{12};
    std::atomic<int> loud_speed{0};
    // Noise filter (spectral noise reduction), strength 0 … 100 %
    std::atomic<bool> denoise_on{false}, denoise_voice{false};
    std::atomic<float> denoise_amount{100};
    void copy_from(const ToolsParams& o);
};

struct BusToolsParams {
    std::atomic<float> crossfeed_level{0}, crossfeed_cutoff{700};   // level 0 = off
    std::atomic<bool> crossfeed_on{false};
    std::atomic<bool> shaker{false};                                // bus type "Bass shaker"
    std::atomic<float> shaker_lowpass{80}, shaker_comp{3}, shaker_delay{0};
    std::atomic<int> shaker_stages{2};                              // 12 dB/oct per stage
    std::atomic<float> preamp{0};                                   // dB, from an AutoEQ import
    std::atomic<bool> hrtf_on{false};                               // virtual surround: 5.1/7.1 bus → binaural stereo
    std::atomic<float> hrtf_room{20};
    void copy_from(const BusToolsParams& o);
};

struct StripDspParams {
    std::atomic<float> send_reverb{0}, send_delay{0};       // 0 … 10
    std::atomic<bool> post_reverb{false}, post_delay{false};
    std::array<std::atomic<float>, 2> send_ext{{0.0f, 0.0f}};  // FX1/FX2 (external effects), 0 … 10
    std::array<std::atomic<bool>, 2> post_ext{{false, false}};
    std::atomic<float> trim{0};
    std::atomic<bool> phase{false};
    std::atomic<float> pan_x{0};
    std::atomic<float> limit{12};   // dB; ≥ 12 = off
    DynParams dyn;
    EqParams eq;
    ToneParams tone;
    ToolsParams tools;
    void copy_from(const StripDspParams& o);
};

// Bus modes (architecture.md 5.4). Channel order L R C LFE SL SR BL BR.
enum class BusMode : int { normal = 0, amix, bmix, repeat, composite, tvmix, upmix21, upmix41, upmix61, leftonly, rightonly, centeronly, lfeonly, rearonly };
BusMode bus_mode_from(const char* key);

struct BusDspParams {
    std::atomic<float> ret_reverb{0}, ret_delay{0};         // 0 … 10
    std::array<std::atomic<float>, 2> ret_ext{{0.0f, 0.0f}};
    std::atomic<float> limit{0};    // dB below full scale; ≥ 0 = off
    std::atomic<float> delay_ms{0};
    std::atomic<int> mode{0};       // BusMode
    EqParams eq;
    BusToolsParams tools;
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
    // Multiband compressor in the delay slot (fx.delay.mode = mbcomp)
    std::atomic<int> dly_mode{0};  // 0 multitap, 1 multiband compressor
    std::atomic<int> mb_link{0};   // 0 none, 1 adjacent, 2 all
    std::array<std::atomic<float>, 4> mb_xover{{120.0f, 500.0f, 2000.0f, 8000.0f}};
    struct Band {
        std::atomic<float> gain_in{0}, threshold{-20}, ratio{2}, attack{10}, release{100}, knee{0.5f}, gain_out{0}, limit{0}, distortion{0};
    };
    std::array<Band, 5> bands;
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

// Intellipan color (tilt + presence) and modulation (chorus).
class ColorMod {
public:
    void prepare(double fs, int channels);
    void process(const ToneParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    int channels_ = 2;
    float cx_ = 0, cy_ = 0;
    BiquadCoef low_, high_, pres_;
    std::array<std::array<BiquadState, 3>, kMaxDspChannels> st_{};
    std::vector<float> line_;  // chorus delay, interleaved
    std::size_t len_ = 0, pos_ = 0;
    double phase_ = 0;
};

// Voice modeler: pitch shift with two crossfaded delay taps, formant as a spectral tilt of the wet signal.
class VoiceModeler {
public:
    void prepare(double fs, int channels);
    void process(const ToneParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    int channels_ = 2;
    std::vector<float> line_;
    std::size_t len_ = 0, pos_ = 0;
    double phase_ = 0;  // 0 … 1, position of tap A in the window
    float formant_ = 0;
    BiquadCoef tilt_lo_, tilt_hi_;
    std::array<std::array<BiquadState, 2>, kMaxDspChannels> st_{};
};

class Eq3 {
public:
    void prepare(double fs, int channels);
    void process(const ToneParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    int channels_ = 2;
    float g_[3] = {0, 0, 0}, f_[3] = {-1, -1, -1};
    BiquadCoef c_[3];
    std::array<std::array<BiquadState, 3>, kMaxDspChannels> st_{};
};

// Karaoke (stereo): K-m mono L−R, K-1 stereo L−R/R−L, K-2 like K-1 but keeps the bass, Kv removes the centre
// only between the two limits.
class Karaoke {
public:
    void prepare(double fs) { fs_ = fs; lo_f_ = hi_f_ = -1; }
    void process(const ToneParams& p, float* buf, int frames, int channels);
private:
    double fs_ = 48000;
    float lo_f_ = -1, hi_f_ = -1;
    BiquadCoef lp_, hp_;
    BiquadState lp_st_[2], hp_st_[2], bass_st_[2];
    BiquadCoef bass_;
};

// Bus mode matrix (in place). Upmix modes derive the LFE with a 120 Hz low-pass.
class BusModeMatrix {
public:
    void prepare(double fs);
    void process(BusMode mode, float* buf, int frames, int channels);
private:
    BiquadCoef lfe_;
    BiquadState lfe_st_[2];
};

// Multiband compressor: 4 Linkwitz-Riley crossovers (24 dB/oct) → 5 bands, each with gain in/out,
// compressor, limiter and soft distortion. Stereo, interleaved; output replaces the delay's wet signal.
class MultibandComp {
public:
    void prepare(double fs);
    void process(const FxParams& p, const float* in, float* out, int frames);
private:
    double fs_ = 48000;
    float xf_[4] = {-1, -1, -1, -1};
    BiquadCoef lp_[4], hp_[4];
    BiquadState lp_st_[4][2][2], hp_st_[4][2][2];  // [xover][stage][channel]
    double env_[5] = {0, 0, 0, 0, 0};
};

// Strip chain before the fader: trim/phase → gate → compressor → EQ → pan. Limiter after the fader.
class StripChain {
public:
    void prepare(double fs, int channels);
    // duck_trigger_db: level of the trigger strip of the previous block (Ducking app), −144 = none
    void pre_fader(const StripDspParams& p, float* buf, int frames, int channels, float duck_trigger_db = -144.0f);
    void post_fader(const StripDspParams& p, float* buf, int frames, int channels);
    const Compressor& comp() const { return comp_; }
    float level_db() const { return level_db_.load(std::memory_order_relaxed); }       // peak of the block at the input
    float lufs_momentary() const { return loud_.momentary(); }
    float lufs_short_term() const { return loud_.short_term(); }
    float norm_gain_db() const { return norm_.gain_db(); }
private:
    std::atomic<float> level_db_{-144.0f};
    DeEsser deess_;
    Expander exp_;
    Exciter exc_;
    Saturation sat_;
    Ducker duck_;
    Loudness loud_;
    LoudNorm norm_;
    Gate gate_;
    Compressor comp_;
    NoiseFilter denoise_;
    ColorMod color_;
    VoiceModeler voice_;
    Eq3 eq3_;
    Karaoke karaoke_;
    Eq eq_;
    Limiter lim_;
};

class BusChain {
public:
    void prepare(double fs, int channels, double max_delay_ms = 500);
    void process(const BusDspParams& p, float* buf, int frames, int channels);
    float lufs_momentary() const { return loud_.momentary(); }
    float lufs_short_term() const { return loud_.short_term(); }
private:
    Crossfeed crossfeed_;
    Hrtf hrtf_;
    Shaker shaker_;
    Loudness loud_;
    BusModeMatrix mode_;
    Eq eq_;
    Limiter lim_;
    Delay delay_;
};

}  // namespace sb::dsp
