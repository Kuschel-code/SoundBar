#include "sb/dsp_tools.hpp"

#include "sb/dsp.hpp"
#include "sb/fft.hpp"

#include <algorithm>
#include <cmath>

namespace sb::dsp {
namespace {

constexpr double kEps = 1e-12;
inline double lin_of_db(double db) { return std::pow(10.0, db / 20.0); }
inline double db_of_lin(double x) { return 20.0 * std::log10(std::max(x, kEps)); }
// One-pole coefficient for a time constant in ms (per sample).
inline double coef_ms(double ms, double fs) { return ms <= 0.01 ? 1.0 : 1.0 - std::exp(-1.0 / (ms * 0.001 * fs)); }
inline float peak_of(const float* buf, int frames, int channels) {
    float p = 0;
    for (int i = 0; i < frames * channels; ++i) p = std::max(p, std::fabs(buf[i]));
    return p;
}

}  // namespace

void ToolsParams::copy_from(const ToolsParams& o) {
    auto cp = [](auto& a, const auto& b) { a.store(b.load()); };
    cp(deess_on, o.deess_on); cp(deess_freq, o.deess_freq); cp(deess_threshold, o.deess_threshold); cp(deess_reduction, o.deess_reduction);
    cp(exp_on, o.exp_on); cp(exp_threshold, o.exp_threshold); cp(exp_ratio, o.exp_ratio); cp(exp_attack, o.exp_attack); cp(exp_release, o.exp_release);
    cp(exc_amount, o.exc_amount); cp(exc_freq, o.exc_freq); cp(exc_harmonics, o.exc_harmonics);
    cp(sat_drive, o.sat_drive); cp(sat_mix, o.sat_mix); cp(sat_kind, o.sat_kind);
    cp(duck_on, o.duck_on); cp(duck_source, o.duck_source); cp(duck_depth, o.duck_depth); cp(duck_threshold, o.duck_threshold);
    cp(duck_attack, o.duck_attack); cp(duck_hold, o.duck_hold); cp(duck_release, o.duck_release);
    cp(loud_on, o.loud_on); cp(loud_target, o.loud_target); cp(loud_max_gain, o.loud_max_gain); cp(loud_speed, o.loud_speed);
    cp(denoise_on, o.denoise_on); cp(denoise_amount, o.denoise_amount); cp(denoise_voice, o.denoise_voice);
}

void BusToolsParams::copy_from(const BusToolsParams& o) {
    auto cp = [](auto& a, const auto& b) { a.store(b.load()); };
    cp(crossfeed_level, o.crossfeed_level); cp(crossfeed_cutoff, o.crossfeed_cutoff); cp(crossfeed_on, o.crossfeed_on);
    cp(shaker, o.shaker); cp(shaker_lowpass, o.shaker_lowpass); cp(shaker_comp, o.shaker_comp); cp(shaker_delay, o.shaker_delay);
    cp(shaker_stages, o.shaker_stages); cp(preamp, o.preamp); cp(hrtf_on, o.hrtf_on); cp(hrtf_room, o.hrtf_room);
}

// ─── De-esser ───────────────────────────────────────────────────────────────

void DeEsser::prepare(double fs, int) {
    fs_ = fs;
    freq_ = -1;
    for (auto& s : st_) s.reset();
    env_ = 0;
    gain_ = 1;
    red_db_ = 0;
}

void DeEsser::process(const ToolsParams& p, float* buf, int frames, int channels) {
    if (!p.deess_on.load(std::memory_order_relaxed)) {
        red_db_ = 0;
        return;
    }
    const float freq = p.deess_freq.load(std::memory_order_relaxed);
    if (freq != freq_) {
        bp_ = design(FilterType::bp, fs_, freq, 1.5, 0);
        freq_ = freq;
    }
    const double thr = p.deess_threshold.load(std::memory_order_relaxed);
    const double max_red = -std::min(0.0f, p.deess_reduction.load(std::memory_order_relaxed));
    const double att = coef_ms(1.0, fs_), rel = coef_ms(40.0, fs_), smooth = coef_ms(0.5, fs_);
    const int ch = std::min(channels, kMaxDspChannels);
    float band[kMaxDspChannels];
    double worst = 0;
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        double detect = 0;
        for (int c = 0; c < ch; ++c) {
            band[c] = st_[static_cast<std::size_t>(c)].process(bp_, f[c]);
            detect = std::max(detect, static_cast<double>(std::fabs(band[c])));
        }
        env_ += (detect > env_ ? att : rel) * (detect - env_);
        const double over = db_of_lin(env_) - thr;
        const double red = over > 0 ? std::min(max_red, over) : 0.0;
        const double target = lin_of_db(-red);
        gain_ += smooth * (target - gain_);
        for (int c = 0; c < ch; ++c) f[c] -= static_cast<float>((1.0 - gain_) * band[c]);
        worst = std::max(worst, -db_of_lin(gain_));
    }
    red_db_ = static_cast<float>(worst);
}

// ─── Expander ───────────────────────────────────────────────────────────────

void Expander::process(const ToolsParams& p, float* buf, int frames, int channels) {
    if (!p.exp_on.load(std::memory_order_relaxed)) {
        gain_ = 1;
        return;
    }
    const double thr = p.exp_threshold.load(std::memory_order_relaxed);
    const double ratio = std::max(1.0f, p.exp_ratio.load(std::memory_order_relaxed));
    const double open = coef_ms(p.exp_attack.load(std::memory_order_relaxed), fs_);
    const double close = coef_ms(p.exp_release.load(std::memory_order_relaxed), fs_);
    const double det_att = coef_ms(1.0, fs_), det_rel = coef_ms(30.0, fs_);
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        double level = 0;
        for (int c = 0; c < channels; ++c) level = std::max(level, static_cast<double>(std::fabs(f[c])));
        env_ += (level > env_ ? det_att : det_rel) * (level - env_);
        const double db = db_of_lin(env_);
        const double red = db < thr ? std::min(60.0, (thr - db) * (ratio - 1.0)) : 0.0;
        const double target = lin_of_db(-red);
        gain_ += (target > gain_ ? open : close) * (target - gain_);
        for (int c = 0; c < channels; ++c) f[c] = static_cast<float>(f[c] * gain_);
    }
}

// ─── Exciter ────────────────────────────────────────────────────────────────

void Exciter::prepare(double fs, int) {
    fs_ = fs;
    freq_ = -1;
    for (auto& s : in_) s.reset();
    for (auto& s : out_) s.reset();
    dc_.fill(0);
}

void Exciter::process(const ToolsParams& p, float* buf, int frames, int channels) {
    const double amount = p.exc_amount.load(std::memory_order_relaxed) / 100.0;
    if (amount <= 0) return;
    const float freq = p.exc_freq.load(std::memory_order_relaxed);
    if (freq != freq_) {
        hp_ = design(FilterType::hp, fs_, freq, 0.707, 0);
        freq_ = freq;
    }
    const int mode = p.exc_harmonics.load(std::memory_order_relaxed);
    const int ch = std::min(channels, kMaxDspChannels);
    const double dc_coef = coef_ms(20.0, fs_);
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        for (int c = 0; c < ch; ++c) {
            const std::size_t k = static_cast<std::size_t>(c);
            const double h = in_[k].process(hp_, f[c]);
            const double odd = std::tanh(4.0 * h) * 0.25;                 // odd harmonics (3rd, 5th …)
            const double rect = std::fabs(h);                             // even harmonics (2nd, 4th …)
            dc_[k] += dc_coef * (rect - dc_[k]);
            const double even = rect - dc_[k];
            const double h2 = mode == 0 ? odd : mode == 2 ? 0.5 * (odd + even) : even;
            const double add = out_[k].process(hp_, static_cast<float>(h2));  // only the new highs are added
            f[c] += static_cast<float>(amount * 2.0 * add);
        }
    }
}

// ─── Saturation ─────────────────────────────────────────────────────────────

void Saturation::process(const ToolsParams& p, float* buf, int frames, int channels) {
    const double drive = p.sat_drive.load(std::memory_order_relaxed);
    if (drive <= 0) return;
    const double mix = std::clamp(p.sat_mix.load(std::memory_order_relaxed) / 100.0, 0.0, 1.0);
    const int kind = p.sat_kind.load(std::memory_order_relaxed);
    const double g = lin_of_db(drive);
    const double makeup = lin_of_db(-0.5 * drive);  // half of the drive is taken back so it does not just get louder
    for (int i = 0; i < frames * channels; ++i) {
        const double x = buf[i];
        const double v = g * x;
        double y;
        if (kind == 1) y = v >= 0 ? std::tanh(v) : std::tanh(0.6 * v) / 0.6 * 0.9;  // tube: asymmetric
        else if (kind == 2) y = std::fabs(v) >= 1.5 ? (v > 0 ? 1.0 : -1.0) : v - v * v * v / 6.75;  // soft clip
        else y = std::tanh(v);                                                        // tape
        buf[i] = static_cast<float>((1.0 - mix) * x + mix * y * makeup);
    }
}

// ─── Ducking ────────────────────────────────────────────────────────────────

void Ducker::process(const ToolsParams& p, float trigger_db, float* buf, int frames, int channels) {
    if (!p.duck_on.load(std::memory_order_relaxed)) {
        gain_db_ = 0;
        hold_left_ = 0;
        return;
    }
    const double depth = std::min(0.0f, p.duck_depth.load(std::memory_order_relaxed));
    const bool trig = trigger_db > p.duck_threshold.load(std::memory_order_relaxed);
    if (trig) hold_left_ = static_cast<int>(p.duck_hold.load(std::memory_order_relaxed) * 0.001 * fs_);
    const double down = coef_ms(p.duck_attack.load(std::memory_order_relaxed), fs_);
    const double up = coef_ms(p.duck_release.load(std::memory_order_relaxed), fs_);
    for (int i = 0; i < frames; ++i) {
        const bool active = trig || hold_left_ > 0;
        if (!trig && hold_left_ > 0) --hold_left_;
        const double target = active ? depth : 0.0;
        gain_db_ += (target < gain_db_ ? down : up) * (target - gain_db_);
        const float g = static_cast<float>(lin_of_db(gain_db_));
        float* f = buf + i * channels;
        for (int c = 0; c < channels; ++c) f[c] *= g;
    }
}

// ─── Loudness (BS.1770 / R128) ──────────────────────────────────────────────

void Loudness::prepare(double fs, int) {
    fs_ = fs;
    shelf_ = design(FilterType::hshelf, fs, 1681.97, 0.7071, 4.0);  // stage 1: head-related high shelf
    hp_ = design(FilterType::hp, fs, 38.135, 0.5003, 0);            // stage 2: revised low-frequency B-curve
    for (auto& s : sh_) s.reset();
    for (auto& s : hs_) s.reset();
    ms_m_ = ms_s_ = 0;
    momentary_ = short_term_ = -144;
}

void Loudness::measure(const float* buf, int frames, int channels) {
    const int ch = std::min(channels, kMaxDspChannels);
    const double am = coef_ms(200.0, fs_), as = coef_ms(1500.0, fs_);  // ≈ 400 ms and 3 s windows
    for (int i = 0; i < frames; ++i) {
        const float* f = buf + i * channels;
        double sum = 0;
        for (int c = 0; c < ch; ++c) {
            const std::size_t k = static_cast<std::size_t>(c);
            const double y = hs_[k].process(hp_, sh_[k].process(shelf_, f[c]));
            sum += y * y;
        }
        ms_m_ += am * (sum - ms_m_);
        ms_s_ += as * (sum - ms_s_);
    }
    auto lufs = [](double ms) { return ms < 1e-12 ? -144.0f : static_cast<float>(-0.691 + 10.0 * std::log10(ms)); };
    momentary_ = lufs(ms_m_);
    short_term_ = lufs(ms_s_);
}

void LoudNorm::process(const ToolsParams& p, float short_term_lufs, float* buf, int frames, int channels) {
    if (!p.loud_on.load(std::memory_order_relaxed)) {
        gain_db_ = 0;
        prev_lin_ = 1;
        return;
    }
    if (short_term_lufs > -50.0f) {  // silence and very quiet passages do not pull the gain up
        const double want = std::clamp(static_cast<double>(p.loud_target.load(std::memory_order_relaxed)) - short_term_lufs, -24.0,
                                       static_cast<double>(p.loud_max_gain.load(std::memory_order_relaxed)));
        const int speed = p.loud_speed.load(std::memory_order_relaxed);
        const double tau = speed == 2 ? 0.5 : speed == 1 ? 2.0 : 6.0;
        gain_db_ += (want - gain_db_) * (1.0 - std::exp(-static_cast<double>(frames) / (fs_ * tau)));
    }
    const double target = lin_of_db(gain_db_);
    for (int i = 0; i < frames; ++i) {
        const double g = prev_lin_ + (target - prev_lin_) * (static_cast<double>(i + 1) / frames);
        float* f = buf + i * channels;
        for (int c = 0; c < channels; ++c) f[c] = static_cast<float>(f[c] * g);
    }
    prev_lin_ = target;
}

// ─── Noise filter ───────────────────────────────────────────────────────────

void NoiseFilter::prepare(double, int) {
    for (auto& c : ch_) c = Chan{};
    for (int i = 0; i < kN; ++i) window_[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(3.14159265358979323846 * (i + 0.5) / kN));  // sqrt-Hann
}

void NoiseFilter::frame(Chan& c, double amount, bool voice) {
    auto& re = real_;
    auto& im = imaginary_;
    im.fill(0.0);
    for (int i = 0; i < kN; ++i) re[static_cast<std::size_t>(i)] = static_cast<double>(c.in[static_cast<std::size_t>(i)]) * window_[static_cast<std::size_t>(i)];
    fft_inplace(re, im);
    const double strength = 1.0 + 2.0 * amount;      // over-subtraction 1 … 3
    const double floor_gain = 0.06 + 0.5 * (1.0 - amount) * (1.0 - amount);  // a stronger setting may turn bins down further
    constexpr std::size_t bins = kN / 2 + 1;
    std::size_t rising = 0;
    for (std::size_t k = 0; k < bins; ++k) {
        const double magnitude = std::hypot(re[k], im[k]) + 1e-9;
        if (!c.primed) { c.noise[k] = magnitude; c.smooth[k] = magnitude; c.gain[k] = 1.0; }
        c.smooth[k] = 0.7 * c.smooth[k] + 0.3 * magnitude;
        if (voice && c.smooth[k] > 1.65 * c.noise[k]) ++rising;
    }
    const bool broadband_rise = voice && rising > bins * 3 / 5;
    for (std::size_t ku = 0; ku < bins; ++ku) {
        if (c.smooth[ku] < c.noise[ku]) {
            c.noise[ku] = c.smooth[ku];
        } else {
            // Voice mode follows a broadband change quickly. Narrow spectral peaks can
            // contain voiced speech, so their noise estimate keeps the slower rise.
            const auto lo = ku > 4 ? ku - 4 : 0;
            const auto hi = std::min(bins - 1, ku + 4);
            const bool peak = c.smooth[ku] > c.smooth[lo] + c.smooth[hi];
            const double rise = broadband_rise && !peak ? 1.065 : 1.0015;
            c.noise[ku] = voice ? std::min(c.smooth[ku], c.noise[ku] * rise) : c.noise[ku] * rise;
        }
        double g = 1.0 - strength * c.noise[ku] / c.smooth[ku];
        g = std::clamp(g, floor_gain, 1.0);
        c.gain[ku] = 0.5 * c.gain[ku] + 0.5 * g;
        re[ku] *= c.gain[ku];
        im[ku] *= c.gain[ku];
        if (ku > 0 && ku + 1 < bins) { re[static_cast<std::size_t>(kN) - ku] = re[ku]; im[static_cast<std::size_t>(kN) - ku] = -im[ku]; }
    }
    c.primed = true;
    // inverse FFT through conjugation
    for (auto& v : im) v = -v;
    fft_inplace(re, im);
    // overlap-add: the first half joins the tail of the previous frame and is finished, the second half is the new tail
    for (int i = 0; i < kHop; ++i) {
        const auto iu = static_cast<std::size_t>(i);
        c.next[iu] = c.tail[iu] + static_cast<float>(re[iu] / kN * window_[iu]);
        c.tail[iu] = static_cast<float>(re[iu + kHop] / kN * window_[iu + kHop]);
    }
}

void NoiseFilter::process(const ToolsParams& p, float* buf, int frames, int channels) {
    if (!p.denoise_on.load(std::memory_order_relaxed)) {
        for (auto& c : ch_) { c.fill = 0; c.primed = false; c.ready.fill(0.0f); c.tail.fill(0.0f); c.in.fill(0.0f); }
        return;
    }
    const bool voice = p.denoise_voice.load(std::memory_order_relaxed);
    const double amount = std::clamp(p.denoise_amount.load(std::memory_order_relaxed) / 100.0, 0.0, 1.0);
    const int ch = std::min(channels, kMaxDspChannels);
    for (int i = 0; i < frames; ++i) {
        for (int k = 0; k < ch; ++k) {
            Chan& c = ch_[static_cast<std::size_t>(k)];
            float& x = buf[i * channels + k];
            const float y = c.ready[static_cast<std::size_t>(c.fill)];  // the finished hop is played while the next one is collected
            c.in[static_cast<std::size_t>(kHop + c.fill)] = x;
            x = y;
            if (++c.fill == kHop) {
                frame(c, amount, voice);
                c.ready = c.next;
                for (int j = 0; j < kHop; ++j) c.in[static_cast<std::size_t>(j)] = c.in[static_cast<std::size_t>(kHop + j)];
                c.fill = 0;
            }
        }
    }
}

// ─── Virtual surround ───────────────────────────────────────────────────────

void Hrtf::prepare(double fs) {
    fs_ = fs;
    for (auto& l : line_) l.fill(0.0f);
    for (auto& s : shadow_) s.reset();
    pos_ = 0;
    static const double angle[8] = {-30, 30, 0, 0, -110, 110, -150, 150};  // degrees, − = left
    for (int s = 0; s < 8; ++s) {
        const double a = std::fabs(angle[s]) * 3.14159265358979323846 / 180.0;
        // Woodworth: interaural time difference of a source at azimuth a (head radius 8.75 cm)
        const double itd = s == 2 || s == 3 ? 0.0 : (0.0875 / 343.0) * (a + std::sin(std::min(a, 1.5707963)));
        delay_[static_cast<std::size_t>(s)] = std::clamp(static_cast<int>(std::lround(itd * fs)), 0, kLine - 1);
        coef_[static_cast<std::size_t>(s)] = design(FilterType::lp, fs, 5000.0 - 3200.0 * std::sin(std::min(a, 1.5707963)), 0.6, 0);
    }
    ready_ = true;
}

void Hrtf::process(const BusToolsParams& p, float* buf, int frames, int channels) {
    if (!p.hrtf_on.load(std::memory_order_relaxed) || channels < 6 || !ready_) return;
    const int speakers = std::min(channels, 8);
    static const int side[8] = {-1, 1, 0, 0, -1, 1, -1, 1};  // which ear is near
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        double l = 0, r = 0;
        for (int s = 0; s < speakers; ++s) {
            const auto su = static_cast<std::size_t>(s);
            const float x = f[s];
            if (s == 3) { l += 0.5 * x; r += 0.5 * x; continue; }  // LFE: same on both ears
            line_[su][pos_ & (kLine - 1)] = x;
            const float far_x = shadow_[su].process(coef_[su], line_[su][(pos_ - static_cast<std::size_t>(delay_[su])) & (kLine - 1)]) * (s == 2 ? 1.0f : 0.8f);
            const double near_g = s == 2 ? 0.7 : 1.0;
            if (side[s] <= 0) { l += near_g * x; r += far_x * (s == 2 ? 0.7 : 1.0); }
            else { r += near_g * x; l += far_x; }
        }
        ++pos_;
        for (int c = 0; c < channels; ++c) f[c] = 0.0f;
        f[0] = static_cast<float>(l * 0.45);
        f[1] = static_cast<float>(r * 0.45);
    }
}

// ─── Crossfeed ──────────────────────────────────────────────────────────────

void Crossfeed::prepare(double fs) {
    fs_ = fs;
    cutoff_ = -1;
    st_[0].reset();
    st_[1].reset();
    line_[0].fill(0);
    line_[1].fill(0);
    pos_ = 0;
}

void Crossfeed::process(const BusToolsParams& p, float* buf, int frames, int channels) {
    const double level = p.crossfeed_level.load(std::memory_order_relaxed) / 100.0;
    if (!p.crossfeed_on.load(std::memory_order_relaxed) || level <= 0 || channels < 2) return;
    const float cutoff = p.crossfeed_cutoff.load(std::memory_order_relaxed);
    if (cutoff != cutoff_) {
        lp_ = design(FilterType::lp, fs_, cutoff, 0.707, 0);
        cutoff_ = cutoff;
    }
    const std::size_t delay = std::clamp<std::size_t>(static_cast<std::size_t>(std::lround(0.00028 * fs_)), 1, 63);
    const double cross = level * 0.5;           // −6 dB at 100 %
    const double direct = 1.0 / (1.0 + cross);  // keeps the overall level
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        const float l = f[0], r = f[1];
        line_[0][pos_ & 63] = st_[0].process(lp_, l);
        line_[1][pos_ & 63] = st_[1].process(lp_, r);
        const float dl = line_[0][(pos_ - delay) & 63], dr = line_[1][(pos_ - delay) & 63];
        ++pos_;
        f[0] = static_cast<float>(direct * (l + cross * dr));
        f[1] = static_cast<float>(direct * (r + cross * dl));
    }
}

// ─── Bass shaker ────────────────────────────────────────────────────────────

void Shaker::prepare(double fs, int channels) {
    fs_ = fs;
    channels_ = std::clamp(channels, 1, kMaxDspChannels);
    freq_ = -1;
    for (auto& a : st_)
        for (auto& s : a) s.reset();
    env_ = 0;
    len_ = static_cast<std::size_t>(fs * 1.0) + 2;
    line_.assign(len_ * static_cast<std::size_t>(channels_), 0.0f);
    pos_ = 0;
}

void Shaker::process(const BusToolsParams& p, float* buf, int frames, int channels) {
    if (!p.shaker.load(std::memory_order_relaxed)) return;
    const float freq = p.shaker_lowpass.load(std::memory_order_relaxed);
    if (freq != freq_) {
        lp_ = design(FilterType::lp, fs_, freq, 0.707, 0);
        freq_ = freq;
    }
    const int stages = std::clamp(p.shaker_stages.load(std::memory_order_relaxed), 1, 4);
    const double ratio = 1.0 + p.shaker_comp.load(std::memory_order_relaxed) * 1.1;  // 0 … 10 → 1 … 12
    const double thr_db = -18.0;
    const std::size_t delay = std::min(len_ - 1, static_cast<std::size_t>(std::max(0.0f, p.shaker_delay.load(std::memory_order_relaxed)) * 0.001 * fs_));
    const double att = coef_ms(5.0, fs_), rel = coef_ms(120.0, fs_);
    const int ch = std::min(channels, channels_);
    for (int i = 0; i < frames; ++i) {
        float* f = buf + i * channels;
        double level = 0;
        for (int c = 0; c < ch; ++c) {
            float y = f[c];
            for (int s = 0; s < stages; ++s) y = st_[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)].process(lp_, y);
            f[c] = y;
            level = std::max(level, static_cast<double>(std::fabs(y)));
        }
        env_ += (level > env_ ? att : rel) * (level - env_);
        const double over = db_of_lin(env_) - thr_db;
        const float g = over > 0 && ratio > 1.0 ? static_cast<float>(lin_of_db(-over * (1.0 - 1.0 / ratio))) : 1.0f;
        for (int c = 0; c < ch; ++c) {
            f[c] *= g;
            if (delay > 0) {
                const std::size_t w = (pos_ % len_) * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c);
                const std::size_t r = ((pos_ + len_ - delay) % len_) * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c);
                line_[w] = f[c];
                f[c] = line_[r];
            }
        }
        for (int c = ch; c < channels; ++c) f[c] = 0.0f;
        ++pos_;
    }
}

}  // namespace sb::dsp
