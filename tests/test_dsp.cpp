#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "sb/dsp.hpp"
#include "sb/mixer.hpp"

using namespace sb::dsp;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double fs = 48000;

std::vector<float> sine(double f, double amp, int frames, int channels = 2) {
    std::vector<float> v(static_cast<std::size_t>(frames * channels));
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) v[static_cast<std::size_t>(i * channels + c)] = static_cast<float>(amp * std::sin(2 * kPi * f * i / fs));
    return v;
}

double rms_db(const std::vector<float>& v, int channels, int from_frame) {
    double s = 0;
    std::size_t n = 0;
    for (std::size_t i = static_cast<std::size_t>(from_frame * channels); i < v.size(); i += static_cast<std::size_t>(channels)) {
        s += static_cast<double>(v[i]) * v[i];
        ++n;
    }
    return 10 * std::log10(s / static_cast<double>(n) + 1e-30);
}

double peak(const std::vector<float>& v, int from) {
    double p = 0;
    for (std::size_t i = static_cast<std::size_t>(from); i < v.size(); ++i) p = std::max(p, static_cast<double>(std::fabs(v[i])));
    return p;
}
}  // namespace

TEST_CASE("Biquad designs follow the RBJ cookbook") {
    const auto pk = design(FilterType::peak, fs, 1000, 1.41, 6);
    CHECK(magnitude_db(pk, fs, 1000) == doctest::Approx(6).epsilon(0.01));
    CHECK(std::fabs(magnitude_db(pk, fs, 20)) < 0.1);
    const auto lp = design(FilterType::lp, fs, 1000, 0.7071, 0);
    CHECK(magnitude_db(lp, fs, 1000) == doctest::Approx(-3.01).epsilon(0.01));
    CHECK(magnitude_db(lp, fs, 10000) < -35);
    const auto hp = design(FilterType::hp, fs, 1000, 0.7071, 0);
    CHECK(magnitude_db(hp, fs, 100) < -35);
    const auto ls = design(FilterType::lshelf, fs, 200, 0.7071, -12);
    CHECK(magnitude_db(ls, fs, 20) == doctest::Approx(-12).epsilon(0.05));
    CHECK(std::fabs(magnitude_db(ls, fs, 10000)) < 0.2);
    const auto nt = design(FilterType::notch, fs, 1000, 5, 0);
    CHECK(magnitude_db(nt, fs, 1000) < -60);
    CHECK(filter_type_from("hshelf") == FilterType::hshelf);
    CHECK(filter_type_from("nonsense") == FilterType::peak);
}

TEST_CASE("EQ processes per channel and cascades low-pass stages") {
    EqParams p;
    p.on.store(true);
    p.ch[0][0].type.store(static_cast<int>(FilterType::peak));
    p.ch[0][0].freq.store(1000);
    p.ch[0][0].gain.store(6);
    p.ch[0][0].q.store(1.41f);
    Eq eq;
    eq.prepare(fs, 2);
    auto v = sine(1000, 0.1, 9600);
    eq.process(p, v.data(), 9600, 2);
    CHECK(rms_db(v, 2, 4800) - rms_db(sine(1000, 0.1, 9600), 2, 4800) == doctest::Approx(6).epsilon(0.03));

    // 48 dB/oct low-pass at 1 kHz: 4 kHz is two octaves away → about −96 dB.
    EqParams lp;
    lp.on.store(true);
    lp.ch[0][0].type.store(static_cast<int>(FilterType::lp));
    lp.ch[0][0].freq.store(1000);
    lp.ch[0][0].stages.store(4);
    Eq eq2;
    eq2.prepare(fs, 2);
    auto w = sine(4000, 0.5, 9600);
    eq2.process(lp, w.data(), 9600, 2);
    CHECK(rms_db(w, 2, 4800) < -80);

    // EQ off leaves the signal untouched.
    EqParams off;
    auto u = sine(1000, 0.1, 480);
    const auto ref = u;
    eq.process(off, u.data(), 480, 2);
    CHECK(u == ref);
}

TEST_CASE("Compressor reaches its ratio; single knob compresses") {
    DynParams p;
    p.comp_ratio.store(4);
    p.comp_threshold.store(-20);
    p.comp_knee.store(0);
    p.comp_attack.store(1);
    p.comp_release.store(50);
    Compressor c;
    c.prepare(fs);
    auto v = sine(1000, 1.0, 48000);  // peak 0 dBFS
    c.process(p, v.data(), 48000, 2);
    // Peak detector: 0 dB peak, 20 dB over → 15 dB reduction → peak −15 dBFS.
    CHECK(20 * std::log10(peak(v, 48000)) == doctest::Approx(-15).epsilon(0.05));
    CHECK(c.gain_reduction_db() == doctest::Approx(15).epsilon(0.05));

    DynParams knob;
    knob.comp_amount.store(5);
    Compressor k;
    k.prepare(fs);
    auto w = sine(1000, 1.0, 48000);
    k.process(knob, w.data(), 48000, 2);
    CHECK(k.gain_reduction_db() > 5);

    DynParams off;  // ratio 1 = bypass
    Compressor o;
    o.prepare(fs);
    auto u = sine(1000, 1.0, 480);
    const auto ref = u;
    o.process(off, u.data(), 480, 2);
    CHECK(u == ref);
}

TEST_CASE("Gate closes below the threshold and opens above") {
    DynParams p;
    p.gate_threshold.store(-40);
    p.gate_damping.store(-60);
    p.gate_hold.store(10);
    p.gate_release.store(20);
    Gate g;
    g.prepare(fs);
    auto quiet = sine(1000, 0.001, 48000);  // −60 dBFS
    g.process(p, quiet.data(), 48000, 2);
    CHECK(peak(quiet, 2 * 24000) < 0.001 * 0.01);
    auto loud = sine(1000, 0.5, 4800);
    g.process(p, loud.data(), 4800, 2);
    CHECK(peak(loud, 2 * 2400) > 0.49);
    CHECK(g.open());
}

TEST_CASE("Limiter, delay and the strip chain") {
    Limiter l;
    l.prepare(fs);
    auto v = sine(1000, 1.0, 4800);
    l.process(-6, v.data(), 4800, 2);
    CHECK(peak(v, 0) <= 0.5012 + 1e-4);

    Delay d;
    d.prepare(fs, 1, 100);
    std::vector<float> imp(1000, 0.0f);
    imp[0] = 1.0f;
    d.process(10, imp.data(), 1000, 1);  // 10 ms = 480 samples
    CHECK(imp[480] == 1.0f);
    CHECK(imp[0] == 0.0f);

    // Pan hard left keeps the left channel at full level and silences the right one.
    StripDspParams sp;
    sp.pan_x.store(-0.5f);
    StripChain chain;
    chain.prepare(fs, 2);
    std::vector<float> st = {1, 1, 1, 1};
    chain.pre_fader(sp, st.data(), 2, 2);
    CHECK(st[0] == doctest::Approx(1.0f));
    CHECK(std::fabs(st[1]) < 1e-6f);

    // Trim and phase.
    StripDspParams tp;
    tp.trim.store(-6.0206f);
    tp.phase.store(true);
    std::vector<float> t2 = {1, 1};
    chain.pre_fader(tp, t2.data(), 1, 2);
    CHECK(t2[0] == doctest::Approx(-0.5f).epsilon(1e-3));
}

TEST_CASE("Mixer applies strip and bus DSP") {
    sb::Mixer m;
    sb::MixerLayout l;
    l.sample_rate = fs;
    l.max_block = 512;
    l.smooth_ms = 0;
    l.strip_channels = {2};
    l.bus_channels = {2};
    m.configure(l);
    m.set_route(0, 0, true);
    m.strip_dsp(0)->limit.store(-6);
    auto in = sine(1000, 1.0, 512);
    std::vector<float> out(1024);
    const float* ip[] = {in.data()};
    float* op[] = {out.data()};
    m.process(ip, op, 512);
    CHECK(peak(out, 0) <= 0.5013);
    m.bus_dsp(0)->limit.store(-12);
    m.process(ip, op, 512);
    CHECK(peak(out, 0) <= 0.2513);
    // Values survive a reconfigure.
    m.configure(l);
    CHECK(m.strip_dsp(0)->limit.load() == -6.0f);
    CHECK(m.bus_dsp(0)->limit.load() == -12.0f);
    CHECK(m.strip_dsp(5) == nullptr);
}

#include "sb/vban.hpp"

TEST_CASE("VBAN packets round-trip") {
    CHECK(sb::vban::rate_index(48000) == 3);
    CHECK(sb::vban::rate_index(44100) == 16);
    CHECK(sb::vban::rate_index(47000) == -1);
    CHECK(sb::vban::max_frames_per_packet(2, sb::SampleFormat::pcm16) == 256);
    CHECK(sb::vban::max_frames_per_packet(8, sb::SampleFormat::pcm24) == 59);
    std::vector<float> x = {0.5f, -0.25f, 0.125f, -1.0f};
    for (auto fmt : {sb::SampleFormat::pcm16, sb::SampleFormat::pcm24, sb::SampleFormat::float32}) {
        const std::string p = sb::vban::audio_packet("Stream1", 44100, 2, fmt, 77, x.data(), 2);
        std::vector<float> out;
        const auto h = sb::vban::parse(p.data(), p.size(), &out, nullptr);
        REQUIRE(h.has_value());
        CHECK(h->stream == "Stream1");
        CHECK(h->sample_rate == 44100);
        CHECK(h->channels == 2);
        CHECK(h->samples == 2);
        CHECK(h->frame == 77);
        REQUIRE(out.size() == 4);
        for (std::size_t i = 0; i < 4; ++i) CHECK(out[i] == doctest::Approx(x[i]).epsilon(1e-3));
    }
    std::string text;
    const std::string tp = sb::vban::text_packet("Command1", 1, "Strip(0).Mute = 1");
    const auto th = sb::vban::parse(tp.data(), tp.size(), nullptr, &text);
    REQUIRE(th.has_value());
    CHECK(th->protocol == sb::vban::Protocol::text);
    CHECK(text == "Strip(0).Mute = 1");
    CHECK_FALSE(sb::vban::parse("NOPE", 4, nullptr, nullptr).has_value());
    std::string bad = sb::vban::audio_packet("S", 48000, 2, sb::SampleFormat::pcm16, 0, x.data(), 2);
    bad.pop_back();  // payload size no longer matches
    CHECK_FALSE(sb::vban::parse(bad.data(), bad.size(), nullptr, nullptr).has_value());
}

TEST_CASE("Reverb tail and multitap delay") {
    FxParams p;
    Reverb rv;
    rv.prepare(fs);
    std::vector<float> in(2 * 48000, 0.0f), out(2 * 48000, 0.0f);
    in[0] = in[1] = 1.0f;
    rv.process(p, in.data(), out.data(), 48000);
    double tail = 0;
    for (std::size_t i = 2 * 4800; i < 2 * 24000; ++i) tail = std::max(tail, static_cast<double>(std::fabs(out[i])));
    CHECK(tail > 1e-4);       // still ringing between 0.1 s and 0.5 s
    CHECK(tail < 1.0);
    p.rev_on.store(false);
    rv.process(p, in.data(), out.data(), 100);
    CHECK(out[0] == 0.0f);

    FxParams d;
    d.dly_feedback.store(0);
    d.taps[0].on.store(true);
    d.taps[0].time.store(250);
    d.taps[0].gain.store(-6.0206f);
    d.taps[0].pan.store(-1.0f);  // hard left
    MultiTap mt;
    mt.prepare(fs, 1000);
    std::vector<float> o2(2 * 24000, 0.0f);
    mt.process(d, in.data(), o2.data(), 24000);
    CHECK(o2[2 * 12000] == doctest::Approx(0.5f).epsilon(1e-3));  // 250 ms, −6 dB, left
    CHECK(std::fabs(o2[2 * 12000 + 1]) < 1e-6f);
    CHECK(o2[2 * 11999] == 0.0f);
}

TEST_CASE("Mixer: FX sends and returns") {
    sb::Mixer m;
    sb::MixerLayout l;
    l.sample_rate = fs;
    l.max_block = 512;
    l.smooth_ms = 0;
    l.strip_channels = {2};
    l.bus_channels = {2};
    m.configure(l);
    m.set_strip_mute(0, false);
    m.strip_dsp(0)->send_delay.store(10);
    m.bus_dsp(0)->ret_delay.store(10);
    m.fx()->taps[0].on.store(true);
    m.fx()->taps[0].time.store(5);  // 240 samples
    m.fx()->taps[0].gain.store(0);
    m.fx()->taps[0].pan.store(0);
    m.fx()->dly_feedback.store(0);
    std::vector<float> in(1024, 0.0f), out(1024, 0.0f);
    in[0] = in[1] = 1.0f;
    const float* ip[] = {in.data()};
    float* op[] = {out.data()};
    m.process(ip, op, 512);  // strip 0 is not routed to bus 0: only the delay return arrives
    CHECK(out[0] == 0.0f);
    CHECK(out[2 * 240] == doctest::Approx(std::cos(3.14159265358979 / 4)).epsilon(1e-3));
}

TEST_CASE("Karaoke, 3-band EQ and voice modeler") {
    sb::dsp::ToneParams p;
    sb::dsp::Karaoke k;
    k.prepare(48000);
    std::vector<float> st(2 * 256);
    for (int i = 0; i < 256; ++i) st[2 * i] = st[2 * i + 1] = std::sin(0.05f * i);  // centre only
    p.karaoke.store(1);  // K-m removes the centre completely
    k.process(p, st.data(), 256, 2);
    for (float v : st) CHECK(std::fabs(v) < 1e-6f);
    for (int i = 0; i < 256; ++i) st[2 * i] = std::sin(0.05f * i), st[2 * i + 1] = 0;  // left only survives
    p.karaoke.store(2);
    k.process(p, st.data(), 256, 2);
    CHECK(std::fabs(st[2 * 100]) > 0.1f);
    CHECK(st[2 * 100] == doctest::Approx(-st[2 * 100 + 1]));

    sb::dsp::Eq3 e;
    e.prepare(48000, 2);
    std::vector<float> x(2 * 64, 0.25f), y = x;
    e.process(p, y.data(), 64, 2);  // all gains 0 → untouched
    CHECK(x == y);

    sb::dsp::VoiceModeler v;
    v.prepare(48000, 1);
    p.voice_on.store(true);
    p.voice_pitch.store(12);
    std::vector<float> m(48000);
    for (int i = 0; i < 48000; ++i) m[static_cast<std::size_t>(i)] = std::sin(2 * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
    v.process(p, m.data(), 48000, 1);
    // An octave up: about twice the zero crossings of the input in the second half
    int zc = 0;
    for (int i = 24001; i < 48000; ++i) zc += (m[static_cast<std::size_t>(i - 1)] < 0) != (m[static_cast<std::size_t>(i)] < 0);
    CHECK(zc > 750);   // input: 440 Hz × 0.5 s × 2 = 440 crossings; an octave up ≈ 880
    CHECK(zc < 1100);
}

TEST_CASE("Bus modes") {
    using sb::dsp::BusMode;
    sb::dsp::BusModeMatrix m;
    m.prepare(48000);
    float f[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    m.process(BusMode::leftonly, f, 1, 8);
    CHECK(f[0] == 1);
    CHECK(f[1] == 1);
    CHECK(f[2] == 0);
    float g[8] = {1, 0, 1, 0, 1, 0, 1, 0};
    m.process(BusMode::amix, g, 1, 8);
    CHECK(g[0] == doctest::Approx(1 + 0.7071 + 0.7071 * 2).epsilon(1e-3));
    CHECK(g[2] == 0);
    float r[8] = {0.5f, -0.5f, 9, 9, 9, 9, 9, 9};
    m.process(BusMode::repeat, r, 1, 8);
    CHECK(r[6] == 0.5f);
    CHECK(r[7] == -0.5f);
    float s[2] = {0.3f, 0.6f};
    m.process(BusMode::upmix61, s, 1, 2);  // stereo bus: only L/R exist
    CHECK(s[0] == 0.3f);
    CHECK(sb::dsp::bus_mode_from("rearonly") == BusMode::rearonly);
    CHECK(sb::dsp::bus_mode_from("bogus") == BusMode::normal);
}

TEST_CASE("Multiband compressor: neutral settings pass the level") {
    sb::dsp::FxParams p;
    for (auto& b : p.bands) b.ratio.store(1.0f);
    sb::dsp::MultibandComp mb;
    mb.prepare(48000);
    const int n = 48000;
    std::vector<float> in(2 * n), out(2 * n);
    for (int i = 0; i < n; ++i) in[static_cast<std::size_t>(2 * i)] = in[static_cast<std::size_t>(2 * i + 1)] = 0.5f * std::sin(2 * 3.14159265f * 1000.0f * i / 48000.0f);
    mb.process(p, in.data(), out.data(), n);
    double ein = 0, eout = 0;
    for (int i = n / 2; i < n; ++i) ein += in[static_cast<std::size_t>(2 * i)] * in[static_cast<std::size_t>(2 * i)], eout += out[static_cast<std::size_t>(2 * i)] * out[static_cast<std::size_t>(2 * i)];
    CHECK(eout / ein == doctest::Approx(1.0).epsilon(0.15));  // crossover sum ≈ all-pass
    // Strong compression on every band lowers the level.
    for (auto& b : p.bands) b.ratio.store(10.0f), b.threshold.store(-40.0f);
    mb.process(p, in.data(), out.data(), n);
    double ecomp = 0;
    for (int i = n / 2; i < n; ++i) ecomp += out[static_cast<std::size_t>(2 * i)] * out[static_cast<std::size_t>(2 * i)];
    CHECK(ecomp < 0.1 * eout);
}
