// Tone and voice modules, bus modes and the multiband compressor (architecture.md 5.4).
// Parameter mapping of Intellipan, the voice modeler's formant and the bus mode coefficients are
// documented assumptions (docs/deviations.md B).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "sb/dsp.hpp"

namespace sb::dsp {
namespace {
constexpr double kPi = 3.14159265358979323846;
inline double db_to_lin(double db) { return std::pow(10.0, db / 20.0); }
inline double lin_to_db(double v) { return v > 1e-12 ? 20.0 * std::log10(v) : -240.0; }
template <class T>
void cp(std::atomic<T>& a, const std::atomic<T>& b) { a.store(b.load()); }
}  // namespace

void ToneParams::copy_from(const ToneParams& o) {
    cp(color_x, o.color_x); cp(color_y, o.color_y); cp(mod_x, o.mod_x); cp(mod_y, o.mod_y);
    cp(voice_on, o.voice_on); cp(voice_pitch, o.voice_pitch); cp(voice_formant, o.voice_formant); cp(voice_drywet, o.voice_drywet);
    cp(eq3_bass, o.eq3_bass); cp(eq3_mid, o.eq3_mid); cp(eq3_treble, o.eq3_treble);
    cp(eq3_bass_f, o.eq3_bass_f); cp(eq3_mid_f, o.eq3_mid_f); cp(eq3_treble_f, o.eq3_treble_f);
    cp(karaoke, o.karaoke); cp(kar_low, o.kar_low); cp(kar_high, o.kar_high);
}

BusMode bus_mode_from(const char* key) {
    static const char* const names[] = {"normal", "amix", "bmix", "repeat", "composite", "tvmix", "upmix21", "upmix41", "upmix61",
                                        "leftonly", "rightonly", "centeronly", "lfeonly", "rearonly"};
    for (int i = 0; i < 14; ++i)
        if (std::strcmp(key, names[i]) == 0) return static_cast<BusMode>(i);
    return BusMode::normal;
}

// ─── Intellipan color / modulation ──────────────────────────────────────────

void ColorMod::prepare(double fs, int channels) {
    fs_ = fs;
    channels_ = std::clamp(channels, 1, kMaxDspChannels);
    cx_ = cy_ = -99;
    len_ = static_cast<std::size_t>(fs * 0.04) + 2;  // 40 ms chorus line
    line_.assign(len_ * static_cast<std::size_t>(channels_), 0.0f);
    pos_ = 0;
    phase_ = 0;
    for (auto& c : st_)
        for (auto& s : c) s.reset();
}

void ColorMod::process(const ToneParams& p, float* buf, int frames, int channels) {
    const float x = p.color_x.load(std::memory_order_relaxed), y = p.color_y.load(std::memory_order_relaxed);
    const float mx = p.mod_x.load(std::memory_order_relaxed), my = p.mod_y.load(std::memory_order_relaxed);
    const int ch = std::min(channels, channels_);
    if (x != 0.0f || y != 0.0f) {
        if (x != cx_ || y != cy_) {
            // Tilt around 1 kHz: x = ±0.5 → ±6 dB treble / ∓6 dB bass. Presence: up to +6 dB at 3 kHz.
            low_ = design(FilterType::lshelf, fs_, 250, 0.7, -12.0 * x);
            high_ = design(FilterType::hshelf, fs_, 4000, 0.7, 12.0 * x);
            pres_ = design(FilterType::peak, fs_, 3000, 0.9, 6.0 * y);
            cx_ = x;
            cy_ = y;
        }
        for (int n = 0; n < frames; ++n)
            for (int c = 0; c < ch; ++c) {
                float& v = buf[n * channels + c];
                auto& s = st_[static_cast<std::size_t>(c)];
                v = s[2].process(pres_, s[1].process(high_, s[0].process(low_, v)));
            }
    }
    if (my > 0.0f) {
        // Chorus: delay 7 … 25 ms swept by an LFO (0.2 … 2 Hz from mod_x), mixed by mod_y; channels in quadrature.
        const double rate = 0.2 * std::pow(10.0, (static_cast<double>(mx) + 0.5));
        const double inc = rate / fs_;
        for (int n = 0; n < frames; ++n) {
            for (int c = 0; c < ch; ++c) line_[pos_ * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)] = buf[n * channels + c];
            for (int c = 0; c < ch; ++c) {
                const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * (phase_ + 0.25 * c));
                const double d = (0.007 + 0.018 * lfo) * fs_;
                double rp = static_cast<double>(pos_) - d;
                while (rp < 0) rp += static_cast<double>(len_);
                const auto i0 = static_cast<std::size_t>(rp);
                const std::size_t i1 = (i0 + 1) % len_;
                const double f = rp - static_cast<double>(i0);
                const float a = line_[i0 * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)];
                const float b = line_[i1 * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)];
                const float wet = static_cast<float>(a + (b - a) * f);
                float& v = buf[n * channels + c];
                v = v * (1.0f - 0.5f * my) + wet * 0.5f * my;
            }
            pos_ = (pos_ + 1) % len_;
            phase_ += inc;
            if (phase_ >= 1.0) phase_ -= 1.0;
        }
    }
}

// ─── Voice modeler ──────────────────────────────────────────────────────────

void VoiceModeler::prepare(double fs, int channels) {
    fs_ = fs;
    channels_ = std::clamp(channels, 1, kMaxDspChannels);
    len_ = static_cast<std::size_t>(fs * 0.1) + 2;  // 100 ms
    line_.assign(len_ * static_cast<std::size_t>(channels_), 0.0f);
    pos_ = 0;
    phase_ = 0;
    formant_ = -99;
    for (auto& c : st_)
        for (auto& s : c) s.reset();
}

void VoiceModeler::process(const ToneParams& p, float* buf, int frames, int channels) {
    if (!p.voice_on.load(std::memory_order_relaxed)) return;
    const double pitch = p.voice_pitch.load(std::memory_order_relaxed);
    const float formant = p.voice_formant.load(std::memory_order_relaxed);
    const float mix = std::clamp(p.voice_drywet.load(std::memory_order_relaxed) / 100.0f, -1.0f, 1.0f);
    const int ch = std::min(channels, channels_);
    if (formant != formant_) {
        // Formant as a spectral tilt of the wet signal: +12 st ≈ +9 dB above 1.5 kHz and −4.5 dB below 300 Hz.
        tilt_hi_ = design(FilterType::hshelf, fs_, 1500, 0.7, 0.75 * formant);
        tilt_lo_ = design(FilterType::lshelf, fs_, 300, 0.7, -0.375 * formant);
        formant_ = formant;
    }
    const double ratio = std::pow(2.0, pitch / 12.0);
    const double window = 0.05 * fs_;               // 50 ms grain
    const double inc = (1.0 - ratio) / window;      // phase speed of the read taps
    for (int n = 0; n < frames; ++n) {
        for (int c = 0; c < ch; ++c) line_[pos_ * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)] = buf[n * channels + c];
        const double pa = phase_, pb = std::fmod(phase_ + 0.5, 1.0);
        const double ga = std::sin(kPi * pa), gb = std::sin(kPi * pb);  // crossfade windows (sum of squares = 1)
        for (int c = 0; c < ch; ++c) {
            auto tap = [&](double ph) {
                double rp = static_cast<double>(pos_) - (2.0 + ph * window);
                while (rp < 0) rp += static_cast<double>(len_);
                const auto i0 = static_cast<std::size_t>(rp) % len_;
                const std::size_t i1 = (i0 + 1) % len_;
                const double f = rp - std::floor(rp);
                const float a = line_[i0 * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)];
                const float b = line_[i1 * static_cast<std::size_t>(channels_) + static_cast<std::size_t>(c)];
                return a + (b - a) * f;
            };
            double wet = pitch == 0.0 ? tap(0.0) : tap(pa) * ga + tap(pb) * gb;
            auto& s = st_[static_cast<std::size_t>(c)];
            if (formant != 0.0f) wet = s[1].process(tilt_hi_, s[0].process(tilt_lo_, static_cast<float>(wet)));
            float& v = buf[n * channels + c];
            v = mix >= 0 ? v * (1.0f - mix) + static_cast<float>(wet) * mix : v * (1.0f + mix) - static_cast<float>(wet) * (-mix);
        }
        pos_ = (pos_ + 1) % len_;
        phase_ += inc;
        if (phase_ >= 1.0) phase_ -= 1.0;
        if (phase_ < 0.0) phase_ += 1.0;
    }
}

// ─── 3-band EQ ──────────────────────────────────────────────────────────────

void Eq3::prepare(double fs, int channels) {
    fs_ = fs;
    channels_ = std::clamp(channels, 1, kMaxDspChannels);
    for (int i = 0; i < 3; ++i) g_[i] = 0, f_[i] = -1;
    for (auto& c : st_)
        for (auto& s : c) s.reset();
}

void Eq3::process(const ToneParams& p, float* buf, int frames, int channels) {
    const float g[3] = {p.eq3_bass.load(std::memory_order_relaxed), p.eq3_mid.load(std::memory_order_relaxed),
                        p.eq3_treble.load(std::memory_order_relaxed)};
    if (g[0] == 0.0f && g[1] == 0.0f && g[2] == 0.0f) return;
    const float f[3] = {p.eq3_bass_f.load(std::memory_order_relaxed), p.eq3_mid_f.load(std::memory_order_relaxed),
                        p.eq3_treble_f.load(std::memory_order_relaxed)};
    for (int i = 0; i < 3; ++i) {
        if (g[i] == g_[i] && f[i] == f_[i]) continue;
        const FilterType t = i == 0 ? FilterType::lshelf : i == 1 ? FilterType::peak : FilterType::hshelf;
        c_[i] = design(t, fs_, std::clamp<double>(f[i], 10.0, fs_ * 0.45), i == 1 ? 0.7 : 0.707, g[i]);
        g_[i] = g[i];
        f_[i] = f[i];
    }
    const int ch = std::min(channels, channels_);
    for (int n = 0; n < frames; ++n)
        for (int c = 0; c < ch; ++c) {
            float& v = buf[n * channels + c];
            auto& s = st_[static_cast<std::size_t>(c)];
            for (int i = 0; i < 3; ++i)
                if (g[i] != 0.0f) v = s[static_cast<std::size_t>(i)].process(c_[i], v);
        }
}

// ─── Karaoke ────────────────────────────────────────────────────────────────

void Karaoke::process(const ToneParams& p, float* buf, int frames, int channels) {
    const int mode = p.karaoke.load(std::memory_order_relaxed);
    if (mode == 0 || channels < 2) return;
    const float lo = p.kar_low.load(std::memory_order_relaxed), hi = p.kar_high.load(std::memory_order_relaxed);
    if (lo != lo_f_ || hi != hi_f_) {
        hp_ = design(FilterType::hp, fs_, std::clamp<double>(lo, 10, fs_ * 0.45), 0.707, 0);
        lp_ = design(FilterType::lp, fs_, std::clamp<double>(hi, 20, fs_ * 0.45), 0.707, 0);
        bass_ = design(FilterType::lp, fs_, std::clamp<double>(lo, 10, fs_ * 0.45), 0.707, 0);
        lo_f_ = lo;
        hi_f_ = hi;
    }
    for (int n = 0; n < frames; ++n) {
        float& l = buf[n * channels];
        float& r = buf[n * channels + 1];
        const float side = l - r;
        const float mid = 0.5f * (l + r);
        switch (mode) {
            case 1: l = r = 0.7071f * side; break;  // K-m
            case 2: {                               // K-1
                const float nl = side, nr = -side;
                l = 0.7071f * nl;
                r = 0.7071f * nr;
                break;
            }
            case 3: {  // K-2: K-1 plus the bass of the centre
                const float bass = bass_st_[0].process(bass_, mid);
                l = 0.7071f * side + bass;
                r = -0.7071f * side + bass;
                break;
            }
            default: {  // Kv: remove the centre between lo and hi
                const float band = lp_st_[0].process(lp_, hp_st_[0].process(hp_, mid));
                l -= band;
                r -= band;
                break;
            }
        }
    }
}

// ─── Bus modes ──────────────────────────────────────────────────────────────

void BusModeMatrix::prepare(double fs) {
    lfe_ = design(FilterType::lp, fs, 120, 0.707, 0);
    lfe_st_[0].reset();
    lfe_st_[1].reset();
}

void BusModeMatrix::process(BusMode mode, float* buf, int frames, int ch) {
    if (mode == BusMode::normal || mode == BusMode::composite || ch < 2) return;
    constexpr float k = 0.7071f;
    for (int n = 0; n < frames; ++n) {
        float* x = buf + n * ch;
        float v[8] = {};
        for (int c = 0; c < std::min(ch, 8); ++c) v[c] = x[c];
        auto set = [&](int c, float s) { if (c < ch) x[c] = s; };
        switch (mode) {
            case BusMode::amix:  // ITU-R BS.775 downmix to stereo
            case BusMode::bmix: {
                const float lfe = mode == BusMode::bmix ? 0.5f * v[3] : 0.0f;
                const float sur = mode == BusMode::bmix ? 0.5f : k;
                const float l = v[0] + k * v[2] + sur * (v[4] + v[6]) + lfe;
                const float r = v[1] + k * v[2] + sur * (v[5] + v[7]) + lfe;
                for (int c = 2; c < ch; ++c) x[c] = 0;
                x[0] = l;
                x[1] = r;
                break;
            }
            case BusMode::repeat:  // stereo pair on every pair
                for (int c = 2; c < ch; ++c) x[c] = v[c % 2];
                break;
            case BusMode::tvmix:
            case BusMode::upmix21:
            case BusMode::upmix41:
            case BusMode::upmix61: {
                const float m = 0.5f * (v[0] + v[1]);
                const float lfe = lfe_st_[0].process(lfe_, m);
                for (int c = 2; c < ch; ++c) x[c] = 0;
                if (mode == BusMode::tvmix) {
                    set(2, m * k);
                    set(3, lfe);
                    set(4, 0.5f * v[0]);
                    set(5, 0.5f * v[1]);
                } else if (mode == BusMode::upmix21) {
                    set(3, lfe);
                } else if (mode == BusMode::upmix41) {
                    set(3, lfe);
                    set(4, 0.6f * v[0]);
                    set(5, 0.6f * v[1]);
                } else {
                    set(2, m * k);
                    set(3, lfe);
                    set(4, 0.6f * v[0]);
                    set(5, 0.6f * v[1]);
                    set(6, 0.35f * (v[0] + v[1]) * 0.5f);
                    set(7, 0.35f * (v[0] + v[1]) * 0.5f);
                }
                break;
            }
            case BusMode::leftonly:
                for (int c = 1; c < ch; ++c) x[c] = c == 1 ? v[0] : 0.0f;
                break;
            case BusMode::rightonly:
                x[0] = v[1];
                for (int c = 2; c < ch; ++c) x[c] = 0;
                break;
            case BusMode::centeronly:
                for (int c = 0; c < ch; ++c) x[c] = c == 2 ? v[2] : 0.0f;
                break;
            case BusMode::lfeonly:
                for (int c = 0; c < ch; ++c) x[c] = c == 3 ? v[3] : 0.0f;
                break;
            case BusMode::rearonly:
                for (int c = 0; c < std::min(ch, 4); ++c) x[c] = 0;
                break;
            default: break;
        }
    }
}

// ─── Multiband compressor ───────────────────────────────────────────────────

void MultibandComp::prepare(double fs) {
    fs_ = fs;
    for (float& f : xf_) f = -1;
    std::memset(lp_st_, 0, sizeof lp_st_);
    std::memset(hp_st_, 0, sizeof hp_st_);
    for (double& e : env_) e = 0;
}

void MultibandComp::process(const FxParams& p, const float* in, float* out, int frames) {
    for (int i = 0; i < 4; ++i) {
        float f = std::clamp(p.mb_xover[static_cast<std::size_t>(i)].load(std::memory_order_relaxed), 20.0f, static_cast<float>(fs_ * 0.45));
        if (i > 0) f = std::max(f, xf_[i - 1] + 1.0f);
        if (f != xf_[i]) {
            lp_[i] = design(FilterType::lp, fs_, f, 0.7071, 0);  // two cascaded Butterworth = Linkwitz-Riley 24 dB/oct
            hp_[i] = design(FilterType::hp, fs_, f, 0.7071, 0);
            xf_[i] = f;
        }
    }
    struct B {
        float gin, thr, ratio, knee, gout, limit, dist;
        double att, rel;
    } b[5];
    for (int i = 0; i < 5; ++i) {
        const auto& s = p.bands[static_cast<std::size_t>(i)];
        b[i].gin = static_cast<float>(db_to_lin(s.gain_in.load(std::memory_order_relaxed)));
        b[i].thr = s.threshold.load(std::memory_order_relaxed);
        b[i].ratio = std::max(1.0f, s.ratio.load(std::memory_order_relaxed));
        b[i].knee = std::max(0.0f, s.knee.load(std::memory_order_relaxed)) * 12.0f;
        b[i].gout = static_cast<float>(db_to_lin(s.gain_out.load(std::memory_order_relaxed)));
        b[i].limit = static_cast<float>(db_to_lin(s.limit.load(std::memory_order_relaxed)));
        b[i].dist = s.distortion.load(std::memory_order_relaxed) / 100.0f;
        b[i].att = std::exp(-1.0 / (std::max(0.05f, s.attack.load(std::memory_order_relaxed)) * 0.001 * fs_));
        b[i].rel = std::exp(-1.0 / (std::max(1.0f, s.release.load(std::memory_order_relaxed)) * 0.001 * fs_));
    }
    const int link = p.mb_link.load(std::memory_order_relaxed);
    for (int n = 0; n < frames; ++n) {
        float band[5][2];
        for (int c = 0; c < 2; ++c) {
            float rest = in[n * 2 + c];
            for (int i = 0; i < 4; ++i) {
                const float lo = lp_st_[i][1][c].process(lp_[i], lp_st_[i][0][c].process(lp_[i], rest));
                const float hi = hp_st_[i][1][c].process(hp_[i], hp_st_[i][0][c].process(hp_[i], rest));
                band[i][c] = lo;
                rest = hi;
            }
            band[4][c] = rest;
        }
        double gr[5];
        for (int i = 0; i < 5; ++i) {
            const double lvl = std::max(std::fabs(band[i][0]), std::fabs(band[i][1])) * b[i].gin;
            const double coef = lvl > env_[i] ? b[i].att : b[i].rel;
            env_[i] = lvl + coef * (env_[i] - lvl);
            const double over = lin_to_db(env_[i]) - b[i].thr;
            double red = 0;
            if (2 * over > b[i].knee) red = over * (1 - 1 / b[i].ratio);
            else if (b[i].knee > 0 && 2 * std::fabs(over) <= b[i].knee) red = (1 - 1 / b[i].ratio) * (over + b[i].knee / 2) * (over + b[i].knee / 2) / (2 * b[i].knee);
            gr[i] = red;
        }
        if (link == 2) {
            const double m = *std::max_element(gr, gr + 5);
            for (double& g : gr) g = m;
        } else if (link == 1) {
            double l[5];
            for (int i = 0; i < 5; ++i) l[i] = std::max({gr[i], i > 0 ? gr[i - 1] : 0.0, i < 4 ? gr[i + 1] : 0.0});
            std::copy(l, l + 5, gr);
        }
        for (int c = 0; c < 2; ++c) {
            float sum = 0;
            for (int i = 0; i < 5; ++i) {
                float v = band[i][c] * b[i].gin * static_cast<float>(db_to_lin(-gr[i]));
                if (b[i].dist > 0) v = (1 - b[i].dist) * v + b[i].dist * std::tanh(3.0f * v) / 3.0f;
                v = std::clamp(v, -b[i].limit, b[i].limit) * b[i].gout;
                sum += v;
            }
            out[n * 2 + c] = sum;
        }
    }
}

}  // namespace sb::dsp
