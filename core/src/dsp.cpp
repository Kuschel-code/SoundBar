#include "sb/dsp.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

namespace sb::dsp {
namespace {

constexpr double kPi = 3.14159265358979323846;

inline double db_to_lin(double db) { return std::pow(10.0, db / 20.0); }
inline double lin_to_db(double v) { return v <= 1e-12 ? -240.0 : 20.0 * std::log10(v); }
inline double coef(double ms, double fs) { return ms <= 0 ? 0.0 : std::exp(-1.0 / (0.001 * ms * fs)); }

}  // namespace

FilterType filter_type_from(const char* key) {
    static const char* names[] = {"peak", "lshelf", "hshelf", "lp", "hp", "notch", "bp"};
    for (int i = 0; i < 7; ++i)
        if (std::strcmp(key, names[i]) == 0) return static_cast<FilterType>(i);
    return FilterType::peak;
}

BiquadCoef design(FilterType type, double fs, double freq, double q, double gain_db) {
    freq = std::clamp(freq, 1.0, fs * 0.49);
    q = std::max(q, 0.05);
    const double w0 = 2 * kPi * freq / fs;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2 * q);
    const double a = std::pow(10.0, gain_db / 40.0);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (type) {
        case FilterType::peak:
            b0 = 1 + alpha * a; b1 = -2 * cw; b2 = 1 - alpha * a;
            a0 = 1 + alpha / a; a1 = -2 * cw; a2 = 1 - alpha / a;
            break;
        case FilterType::lshelf: {
            const double s = 2 * std::sqrt(a) * alpha;
            b0 = a * ((a + 1) - (a - 1) * cw + s); b1 = 2 * a * ((a - 1) - (a + 1) * cw); b2 = a * ((a + 1) - (a - 1) * cw - s);
            a0 = (a + 1) + (a - 1) * cw + s; a1 = -2 * ((a - 1) + (a + 1) * cw); a2 = (a + 1) + (a - 1) * cw - s;
            break;
        }
        case FilterType::hshelf: {
            const double s = 2 * std::sqrt(a) * alpha;
            b0 = a * ((a + 1) + (a - 1) * cw + s); b1 = -2 * a * ((a - 1) + (a + 1) * cw); b2 = a * ((a + 1) + (a - 1) * cw - s);
            a0 = (a + 1) - (a - 1) * cw + s; a1 = 2 * ((a - 1) - (a + 1) * cw); a2 = (a + 1) - (a - 1) * cw - s;
            break;
        }
        case FilterType::lp:
            b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case FilterType::hp:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case FilterType::notch:
            b0 = 1; b1 = -2 * cw; b2 = 1;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case FilterType::bp:
            b0 = alpha; b1 = 0; b2 = -alpha;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

double magnitude_db(const BiquadCoef& c, double fs, double f) {
    const std::complex<double> z1 = std::polar(1.0, -2 * kPi * f / fs);
    const std::complex<double> z2 = z1 * z1;
    const std::complex<double> h = (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    return lin_to_db(std::abs(h));
}

void StripDspParams::copy_from(const StripDspParams& o) {
    send_reverb.store(o.send_reverb.load());
    send_delay.store(o.send_delay.load());
    post_reverb.store(o.post_reverb.load());
    post_delay.store(o.post_delay.load());
    for (std::size_t i = 0; i < 2; ++i) send_ext[i].store(o.send_ext[i].load()), post_ext[i].store(o.post_ext[i].load());
    trim.store(o.trim.load());
    phase.store(o.phase.load());
    pan_x.store(o.pan_x.load());
    limit.store(o.limit.load());
    auto cp = [](auto& a, const auto& b) { a.store(b.load()); };
    cp(dyn.comp_amount, o.dyn.comp_amount); cp(dyn.comp_ratio, o.dyn.comp_ratio); cp(dyn.comp_threshold, o.dyn.comp_threshold);
    cp(dyn.comp_attack, o.dyn.comp_attack); cp(dyn.comp_release, o.dyn.comp_release); cp(dyn.comp_knee, o.dyn.comp_knee);
    cp(dyn.comp_gain_in, o.dyn.comp_gain_in); cp(dyn.comp_gain_out, o.dyn.comp_gain_out); cp(dyn.comp_makeup, o.dyn.comp_makeup);
    cp(dyn.gate_amount, o.dyn.gate_amount); cp(dyn.gate_threshold, o.dyn.gate_threshold); cp(dyn.gate_damping, o.dyn.gate_damping);
    cp(dyn.gate_attack, o.dyn.gate_attack); cp(dyn.gate_hold, o.dyn.gate_hold); cp(dyn.gate_release, o.dyn.gate_release);
    cp(eq.on, o.eq.on); cp(eq.link, o.eq.link); cp(eq.cells, o.eq.cells);
    for (int c = 0; c < kMaxDspChannels; ++c)
        for (int i = 0; i < kMaxEqCells; ++i) {
            auto& d = eq.ch[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            const auto& s = o.eq.ch[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            cp(d.on, s.on); cp(d.type, s.type); cp(d.stages, s.stages); cp(d.freq, s.freq); cp(d.gain, s.gain); cp(d.q, s.q);
        }
    tone.copy_from(o.tone);
    tools.copy_from(o.tools);
}

void BusDspParams::copy_from(const BusDspParams& o) {
    ret_reverb.store(o.ret_reverb.load());
    ret_delay.store(o.ret_delay.load());
    for (std::size_t i = 0; i < 2; ++i) ret_ext[i].store(o.ret_ext[i].load());
    limit.store(o.limit.load());
    delay_ms.store(o.delay_ms.load());
    mode.store(o.mode.load());
    eq.on.store(o.eq.on.load());
    eq.link.store(o.eq.link.load());
    eq.cells.store(o.eq.cells.load());
    for (int c = 0; c < kMaxDspChannels; ++c)
        for (int i = 0; i < kMaxEqCells; ++i) {
            auto& d = eq.ch[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            const auto& s = o.eq.ch[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            d.on.store(s.on.load()); d.type.store(s.type.load()); d.stages.store(s.stages.load());
            d.freq.store(s.freq.load()); d.gain.store(s.gain.load()); d.q.store(s.q.load());
        }
    tools.copy_from(o.tools);
}

// ─── EQ ─────────────────────────────────────────────────────────────────────

void Eq::prepare(double fs, int channels) {
    fs_ = fs;
    channels_ = std::clamp(channels, 1, kMaxDspChannels);
    for (auto& ch : cells_)
        for (auto& c : ch) c = Cell{};
}

void Eq::process(const EqParams& p, float* buf, int frames, int channels) {
    if (!p.on.load(std::memory_order_relaxed)) return;
    const int nch = std::min({channels, channels_, kMaxDspChannels});
    const int ncells = std::clamp(p.cells.load(std::memory_order_relaxed), 0, kMaxEqCells);
    const bool link = p.link.load(std::memory_order_relaxed);
    for (int ch = 0; ch < nch; ++ch) {
        const auto& pc = p.ch[static_cast<std::size_t>(link ? 0 : ch)];
        for (int i = 0; i < ncells; ++i) {
            const EqCellParams& cp = pc[static_cast<std::size_t>(i)];
            Cell& cell = cells_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i)];
            const bool on = cp.on.load(std::memory_order_relaxed);
            const int type = cp.type.load(std::memory_order_relaxed);
            const int stages = std::clamp(cp.stages.load(std::memory_order_relaxed), 1, 4);
            const float f = cp.freq.load(std::memory_order_relaxed), g = cp.gain.load(std::memory_order_relaxed),
                        q = cp.q.load(std::memory_order_relaxed);
            if (!on) {
                cell.on = false;
                continue;
            }
            const auto ft = static_cast<FilterType>(type);
            const bool cascade = ft == FilterType::lp || ft == FilterType::hp;
            // Peak with 0 dB does nothing; skip it (common default).
            if (ft == FilterType::peak && g == 0.0f) {
                cell.on = false;
                continue;
            }
            if (!cell.on || cell.type != type || cell.freq != f || cell.gain != g || cell.q != q || cell.stages != stages) {
                cell.c = design(ft, fs_, f, cascade ? 0.7071 : q, g);
                if (cell.type != type) for (auto& s : cell.st) s.reset();
                cell.type = type;
                cell.freq = f;
                cell.gain = g;
                cell.q = q;
                cell.stages = cascade ? stages : 1;
                cell.on = true;
            }
            for (int n = 0; n < frames; ++n) {
                float x = buf[n * channels + ch];
                for (int s = 0; s < cell.stages; ++s) x = cell.st[static_cast<std::size_t>(s)].process(cell.c, x);
                buf[n * channels + ch] = x;
            }
        }
    }
}

// ─── Dynamics ───────────────────────────────────────────────────────────────

void Compressor::process(const DynParams& p, float* buf, int frames, int channels) {
    const float amount = p.comp_amount.load(std::memory_order_relaxed);
    double ratio = p.comp_ratio.load(std::memory_order_relaxed);
    double thr = p.comp_threshold.load(std::memory_order_relaxed);
    double knee = p.comp_knee.load(std::memory_order_relaxed) * 12.0;  // 0 … 1 → 0 … 12 dB
    bool makeup = p.comp_makeup.load(std::memory_order_relaxed);
    if (amount > 0) {
        // Single knob (Voicemeeter "Comp"): assumption, see deviations.md B.
        ratio = 1.0 + 0.5 * amount;
        thr = -10.0 - 2.0 * amount;
        knee = 6.0;
        makeup = true;
    }
    if (ratio <= 1.0001) {
        gr_db_ = 0;
        return;
    }
    const double gin = db_to_lin(p.comp_gain_in.load(std::memory_order_relaxed));
    const double gout_db = p.comp_gain_out.load(std::memory_order_relaxed) + (makeup ? -(thr - thr / ratio) * 0.5 : 0.0);
    const double gout = db_to_lin(gout_db);
    const double att = coef(std::max(0.1f, p.comp_attack.load(std::memory_order_relaxed)), fs_);
    const double rel = coef(std::max(1.0f, p.comp_release.load(std::memory_order_relaxed)), fs_);
    float max_gr = 0;
    for (int n = 0; n < frames; ++n) {
        float* f = buf + n * channels;
        double peak = 0;
        for (int c = 0; c < channels; ++c) peak = std::max(peak, std::fabs(f[c] * gin));
        const double lvl = lin_to_db(peak);
        // Gain computer with soft knee.
        double over = lvl - thr, gr = 0;
        if (knee > 0 && std::fabs(over) <= knee / 2) gr = (1.0 / ratio - 1.0) * (over + knee / 2) * (over + knee / 2) / (2 * knee);
        else if (over > 0) gr = (1.0 / ratio - 1.0) * over;
        // Envelope on the gain reduction (attack when reducing more).
        const double target = -gr;  // positive dB of reduction
        env_ = target > env_ ? att * env_ + (1 - att) * target : rel * env_ + (1 - rel) * target;
        const double g = gin * db_to_lin(-env_) * gout;
        for (int c = 0; c < channels; ++c) f[c] = static_cast<float>(f[c] * g);
        max_gr = std::max(max_gr, static_cast<float>(env_));
    }
    gr_db_ = max_gr;
}

void Gate::process(const DynParams& p, float* buf, int frames, int channels) {
    const float amount = p.gate_amount.load(std::memory_order_relaxed);
    double thr = p.gate_threshold.load(std::memory_order_relaxed);
    if (amount > 0) thr = -60.0 + 5.0 * amount;  // single knob: −60 … −10 dB (assumption)
    else if (thr <= -60.0) return;                // off
    const double floor_gain = db_to_lin(p.gate_damping.load(std::memory_order_relaxed) <= -60.0 ? -120.0 : p.gate_damping.load());
    const double att = coef(std::max(0.05f, p.gate_attack.load(std::memory_order_relaxed)), fs_);
    const double rel = coef(std::max(1.0f, p.gate_release.load(std::memory_order_relaxed)), fs_);
    const int hold = static_cast<int>(p.gate_hold.load(std::memory_order_relaxed) * 0.001 * fs_);
    const double det = coef(5.0, fs_);  // level detector release
    const double thr_lin = db_to_lin(thr);
    for (int n = 0; n < frames; ++n) {
        float* f = buf + n * channels;
        double peak = 0;
        for (int c = 0; c < channels; ++c) peak = std::max(peak, static_cast<double>(std::fabs(f[c])));
        env_ = peak > env_ ? peak : det * env_ + (1 - det) * peak;
        double target;
        if (env_ >= thr_lin) {
            target = 1.0;
            hold_left_ = hold;
        } else if (hold_left_ > 0) {
            --hold_left_;
            target = 1.0;
        } else {
            target = floor_gain;
        }
        gain_ = target > gain_ ? att * gain_ + (1 - att) * target : rel * gain_ + (1 - rel) * target;
        for (int c = 0; c < channels; ++c) f[c] = static_cast<float>(f[c] * gain_);
    }
}

void Limiter::process(float threshold_db, float* buf, int frames, int channels) {
    const double thr = db_to_lin(threshold_db);
    const double rel = coef(50.0, fs_);
    for (int n = 0; n < frames; ++n) {
        float* f = buf + n * channels;
        double peak = 0;
        for (int c = 0; c < channels; ++c) peak = std::max(peak, static_cast<double>(std::fabs(f[c])));
        // Release towards unity first, then clamp so the output never exceeds the threshold.
        gain_ = rel * gain_ + (1 - rel);
        if (peak * gain_ > thr) gain_ = thr / peak;
        for (int c = 0; c < channels; ++c) f[c] = static_cast<float>(f[c] * gain_);
    }
}

void Delay::prepare(double fs, int channels, double max_ms) {
    fs_ = fs;
    channels_ = std::max(1, channels);
    len_ = static_cast<std::size_t>(max_ms * 0.001 * fs) + 1;
    line_.assign(len_ * static_cast<std::size_t>(channels_), 0.0f);
    pos_ = 0;
}

void Delay::process(float ms, float* buf, int frames, int channels) {
    if (ms <= 0 || len_ <= 1 || channels != channels_) return;
    const std::size_t d = std::min(len_ - 1, static_cast<std::size_t>(ms * 0.001 * fs_));
    if (d == 0) return;
    const std::size_t ch = static_cast<std::size_t>(channels);
    for (int n = 0; n < frames; ++n) {
        const std::size_t rd = (pos_ + len_ - d) % len_;
        for (std::size_t c = 0; c < ch; ++c) {
            const float in = buf[static_cast<std::size_t>(n) * ch + c];
            buf[static_cast<std::size_t>(n) * ch + c] = line_[rd * ch + c];
            line_[pos_ * ch + c] = in;
        }
        pos_ = (pos_ + 1) % len_;
    }
}

// ─── Chains ─────────────────────────────────────────────────────────────────

void StripChain::prepare(double fs, int channels) {
    gate_.prepare(fs);
    comp_.prepare(fs);
    color_.prepare(fs, channels);
    voice_.prepare(fs, channels);
    eq3_.prepare(fs, channels);
    karaoke_.prepare(fs);
    eq_.prepare(fs, channels);
    lim_.prepare(fs);
    deess_.prepare(fs, channels);
    exp_.prepare(fs);
    denoise_.prepare(fs, channels);
    exc_.prepare(fs, channels);
    duck_.prepare(fs);
    loud_.prepare(fs, channels);
    norm_.prepare(fs);
}

namespace {
inline float peak_in(const float* buf, int frames, int channels) {
    float p = 0;
    for (int i = 0; i < frames * channels; ++i) p = std::max(p, std::fabs(buf[i]));
    return p;
}
}  // namespace

void StripChain::pre_fader(const StripDspParams& p, float* buf, int frames, int channels, float duck_trigger_db) {
    const float trim = p.trim.load(std::memory_order_relaxed);
    const bool phase = p.phase.load(std::memory_order_relaxed);
    if (trim != 0.0f || phase) {
        const float g = static_cast<float>(db_to_lin(trim)) * (phase ? -1.0f : 1.0f);
        for (int i = 0; i < frames * channels; ++i) buf[i] *= g;
    }
    level_db_.store(static_cast<float>(lin_to_db(peak_in(buf, frames, channels))), std::memory_order_relaxed);
    gate_.process(p.dyn, buf, frames, channels);
    denoise_.process(p.tools, buf, frames, channels);
    exp_.process(p.tools, buf, frames, channels);
    deess_.process(p.tools, buf, frames, channels);
    comp_.process(p.dyn, buf, frames, channels);
    color_.process(p.tone, buf, frames, channels);
    voice_.process(p.tone, buf, frames, channels);
    eq3_.process(p.tone, buf, frames, channels);
    karaoke_.process(p.tone, buf, frames, channels);
    eq_.process(p.eq, buf, frames, channels);
    exc_.process(p.tools, buf, frames, channels);
    sat_.process(p.tools, buf, frames, channels);
    const float x = p.pan_x.load(std::memory_order_relaxed);
    if (x != 0.0f && channels >= 2) {
        // Balance with constant power: x = −0.5 (left) … +0.5 (right).
        const double a = (static_cast<double>(x) + 0.5) * kPi / 2;
        const float gl = static_cast<float>(std::cos(a) * std::sqrt(2.0)), gr = static_cast<float>(std::sin(a) * std::sqrt(2.0));
        for (int n = 0; n < frames; ++n) {
            buf[n * channels] *= std::min(1.0f, gl);
            buf[n * channels + 1] *= std::min(1.0f, gr);
        }
    }
    loud_.measure(buf, frames, channels);
    norm_.process(p.tools, loud_.short_term(), buf, frames, channels);
    duck_.process(p.tools, duck_trigger_db, buf, frames, channels);
}

void StripChain::post_fader(const StripDspParams& p, float* buf, int frames, int channels) {
    const float lim = p.limit.load(std::memory_order_relaxed);
    if (lim < 12.0f) lim_.process(lim, buf, frames, channels);
}

void BusChain::prepare(double fs, int channels, double max_delay_ms) {
    mode_.prepare(fs);
    eq_.prepare(fs, channels);
    lim_.prepare(fs);
    delay_.prepare(fs, channels, max_delay_ms);
    crossfeed_.prepare(fs);
    hrtf_.prepare(fs);
    shaker_.prepare(fs, channels);
    loud_.prepare(fs, channels);
}

void BusChain::process(const BusDspParams& p, float* buf, int frames, int channels) {
    mode_.process(static_cast<BusMode>(p.mode.load(std::memory_order_relaxed)), buf, frames, channels);
    eq_.process(p.eq, buf, frames, channels);
    const float preamp = p.tools.preamp.load(std::memory_order_relaxed);
    if (preamp != 0.0f) {
        const float g = static_cast<float>(db_to_lin(preamp));
        for (int i = 0; i < frames * channels; ++i) buf[i] *= g;
    }
    hrtf_.process(p.tools, buf, frames, channels);
    crossfeed_.process(p.tools, buf, frames, channels);
    shaker_.process(p.tools, buf, frames, channels);
    const float lim = p.limit.load(std::memory_order_relaxed);
    if (lim < 0.0f) lim_.process(lim, buf, frames, channels);
    delay_.process(p.delay_ms.load(std::memory_order_relaxed), buf, frames, channels);
    loud_.measure(buf, frames, channels);
}

// ─── Effects ────────────────────────────────────────────────────────────────

void FxParams::copy_from(const FxParams& o) {
    rev_on.store(o.rev_on.load()); rev_predelay.store(o.rev_predelay.load()); rev_decay.store(o.rev_decay.load());
    rev_drywet.store(o.rev_drywet.load()); rev_low.store(o.rev_low.load()); rev_high.store(o.rev_high.load());
    dly_on.store(o.dly_on.load()); dly_feedback.store(o.dly_feedback.load()); dly_lpf.store(o.dly_lpf.load()); dly_hpf.store(o.dly_hpf.load());
    for (int i = 0; i < kMaxTaps; ++i) {
        auto& d = taps[static_cast<std::size_t>(i)];
        const auto& s = o.taps[static_cast<std::size_t>(i)];
        d.on.store(s.on.load()); d.time.store(s.time.load()); d.gain.store(s.gain.load()); d.pan.store(s.pan.load());
    }
    dly_mode.store(o.dly_mode.load());
    mb_link.store(o.mb_link.load());
    for (std::size_t i = 0; i < mb_xover.size(); ++i) mb_xover[i].store(o.mb_xover[i].load());
    for (std::size_t i = 0; i < bands.size(); ++i) {
        auto& d = bands[i];
        const auto& s = o.bands[i];
        d.gain_in.store(s.gain_in.load()); d.threshold.store(s.threshold.load()); d.ratio.store(s.ratio.load());
        d.attack.store(s.attack.load()); d.release.store(s.release.load()); d.knee.store(s.knee.load());
        d.gain_out.store(s.gain_out.load()); d.limit.store(s.limit.load()); d.distortion.store(s.distortion.load());
    }
}

void Reverb::prepare(double fs) {
    fs_ = fs;
    static const int combs[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int aps[4] = {556, 441, 341, 225};
    const double k = fs / 44100.0;
    for (int ch = 0; ch < 2; ++ch) {
        const int spread = ch == 0 ? 0 : 23;
        for (int i = 0; i < 8; ++i) {
            auto& c = comb_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i)];
            c.buf.assign(static_cast<std::size_t>((combs[i] + spread) * k) + 1, 0.0f);
            c.pos = 0;
            c.store = 0;
        }
        for (int i = 0; i < 4; ++i) {
            auto& a = ap_[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i)];
            a.buf.assign(static_cast<std::size_t>((aps[i] + spread) * k) + 1, 0.0f);
            a.pos = 0;
        }
        low_[ch].reset();
        high_[ch].reset();
    }
    pre_.assign(static_cast<std::size_t>(fs * 2.1) * 2, 0.0f);  // up to 2 s pre-delay, stereo
    pre_pos_ = 0;
    cached_low_ = cached_high_ = -999;
}

void Reverb::process(const FxParams& p, const float* in, float* out, int frames) {
    if (!p.rev_on.load(std::memory_order_relaxed)) {
        std::fill(out, out + 2 * frames, 0.0f);
        return;
    }
    const double decay = std::clamp(p.rev_decay.load(std::memory_order_relaxed), 10.0f, 400.0f);
    const float feedback = static_cast<float>(std::min(0.985, 0.70 + 0.28 * (decay - 50.0) / 150.0));
    const float damp = 0.25f;
    const float wet = std::clamp(p.rev_drywet.load(std::memory_order_relaxed), 0.0f, 100.0f) / 100.0f;
    const std::size_t plen = pre_.size() / 2;
    const auto pd = std::min(plen - 1, static_cast<std::size_t>(p.rev_predelay.load(std::memory_order_relaxed) * 0.001 * fs_));
    const float lo = p.rev_low.load(std::memory_order_relaxed), hi = p.rev_high.load(std::memory_order_relaxed);
    if (lo != cached_low_) { low_c_ = design(FilterType::lshelf, fs_, 250, 0.7071, lo); cached_low_ = lo; }
    if (hi != cached_high_) { high_c_ = design(FilterType::hshelf, fs_, 4000, 0.7071, hi); cached_high_ = hi; }
    for (int n = 0; n < frames; ++n) {
        // Pre-delay line.
        pre_[pre_pos_ * 2] = in[2 * n];
        pre_[pre_pos_ * 2 + 1] = in[2 * n + 1];
        const std::size_t rd = (pre_pos_ + plen - pd) % plen;
        const float x = 0.5f * (pre_[rd * 2] + pre_[rd * 2 + 1]) * 0.015f;
        pre_pos_ = (pre_pos_ + 1) % plen;
        for (int ch = 0; ch < 2; ++ch) {
            float acc = 0;
            for (auto& c : comb_[static_cast<std::size_t>(ch)]) {
                const float y = c.buf[c.pos];
                c.store = y * (1 - damp) + c.store * damp;
                c.buf[c.pos] = x + c.store * feedback;
                c.pos = (c.pos + 1) % c.buf.size();
                acc += y;
            }
            for (auto& a : ap_[static_cast<std::size_t>(ch)]) {
                const float b = a.buf[a.pos];
                a.buf[a.pos] = acc + b * 0.5f;
                a.pos = (a.pos + 1) % a.buf.size();
                acc = b - acc;
            }
            float y = acc * wet;
            if (lo != 0.0f) y = low_[ch].process(low_c_, y);
            if (hi != 0.0f) y = high_[ch].process(high_c_, y);
            out[2 * n + ch] = y;
        }
    }
}

void MultiTap::prepare(double fs, double max_ms) {
    fs_ = fs;
    len_ = static_cast<std::size_t>(max_ms * 0.001 * fs) + 2;
    line_.assign(len_ * 2, 0.0f);
    pos_ = 0;
    for (int c = 0; c < 2; ++c) { lp_[c].reset(); hp_[c].reset(); }
    lpf_ = hpf_ = -1;
}

void MultiTap::process(const FxParams& p, const float* in, float* out, int frames) {
    if (!p.dly_on.load(std::memory_order_relaxed)) {
        std::fill(out, out + 2 * frames, 0.0f);
        return;
    }
    const float fb = std::clamp(p.dly_feedback.load(std::memory_order_relaxed), 0.0f, 110.0f) / 100.0f;
    const float lpf = p.dly_lpf.load(std::memory_order_relaxed), hpf = p.dly_hpf.load(std::memory_order_relaxed);
    if (lpf != lpf_) { lp_c_ = design(FilterType::lp, fs_, lpf, 0.7071, 0); lpf_ = lpf; }
    if (hpf != hpf_) { hp_c_ = design(FilterType::hp, fs_, hpf, 0.7071, 0); hpf_ = hpf; }
    struct T { std::size_t d; float gl, gr; };
    std::array<T, kMaxTaps> taps{};
    int nt = 0;
    std::size_t longest = 0;
    for (const auto& tp : p.taps) {
        if (!tp.on.load(std::memory_order_relaxed)) continue;
        const auto d = std::min(len_ - 1, std::max<std::size_t>(1, static_cast<std::size_t>(tp.time.load(std::memory_order_relaxed) * 0.001 * fs_)));
        const double g = std::pow(10.0, tp.gain.load(std::memory_order_relaxed) / 20.0);
        const double a = (std::clamp(tp.pan.load(std::memory_order_relaxed), -1.0f, 1.0f) + 1.0) * kPi / 4;  // −1 … +1
        taps[static_cast<std::size_t>(nt++)] = {d, static_cast<float>(g * std::cos(a)), static_cast<float>(g * std::sin(a))};
        longest = std::max(longest, d);
    }
    for (int n = 0; n < frames; ++n) {
        float l = 0, r = 0;
        for (int i = 0; i < nt; ++i) {
            const T& tp = taps[static_cast<std::size_t>(i)];
            const std::size_t rd = (pos_ + len_ - tp.d) % len_;
            const float m = 0.5f * (line_[rd * 2] + line_[rd * 2 + 1]);
            l += m * tp.gl;
            r += m * tp.gr;
        }
        // Feedback from the longest tap keeps the pattern repeating.
        float fl = 0, fr = 0;
        if (longest > 0 && fb > 0) {
            const std::size_t rd = (pos_ + len_ - longest) % len_;
            fl = line_[rd * 2] * fb;
            fr = line_[rd * 2 + 1] * fb;
        }
        line_[pos_ * 2] = in[2 * n] + fl;
        line_[pos_ * 2 + 1] = in[2 * n + 1] + fr;
        pos_ = (pos_ + 1) % len_;
        if (lpf < 19999.0f) { l = lp_[0].process(lp_c_, l); r = lp_[1].process(lp_c_, r); }
        if (hpf > 20.5f) { l = hp_[0].process(hp_c_, l); r = hp_[1].process(hp_c_, r); }
        out[2 * n] = l;
        out[2 * n + 1] = r;
    }
}

}  // namespace sb::dsp
