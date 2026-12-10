#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "sb/dsp.hpp"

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

TEST_CASE("De-esser lowers sibilance but leaves the body of the voice alone") {
    ToolsParams p;
    p.deess_on.store(true);
    p.deess_freq.store(6500);
    p.deess_threshold.store(-30);
    p.deess_reduction.store(-9);
    DeEsser d;
    d.prepare(fs, 2);
    auto hiss = sine(6500, 0.3, 48000);
    d.process(p, hiss.data(), 48000, 2);
    CHECK(rms_db(hiss, 2, 24000) < rms_db(sine(6500, 0.3, 48000), 2, 24000) - 5.0);
    DeEsser d2;
    d2.prepare(fs, 2);
    auto body = sine(200, 0.3, 48000);
    d2.process(p, body.data(), 48000, 2);
    CHECK(std::fabs(rms_db(body, 2, 24000) - rms_db(sine(200, 0.3, 48000), 2, 24000)) < 0.5);
    p.deess_on.store(false);
    auto same = sine(6500, 0.3, 4800);
    const auto ref = same;
    DeEsser d3;
    d3.prepare(fs, 2);
    d3.process(p, same.data(), 4800, 2);
    CHECK(same == ref);
}

TEST_CASE("Expander lowers quiet signals, loud ones pass") {
    ToolsParams p;
    p.exp_on.store(true);
    p.exp_threshold.store(-40);
    p.exp_ratio.store(3);
    Expander e;
    e.prepare(fs);
    auto quiet = sine(500, 0.0032, 96000);  // about −50 dBFS
    e.process(p, quiet.data(), 96000, 2);
    CHECK(rms_db(quiet, 2, 48000) < rms_db(sine(500, 0.0032, 96000), 2, 48000) - 10.0);
    Expander e2;
    e2.prepare(fs);
    auto loud = sine(500, 0.3, 96000);
    e2.process(p, loud.data(), 96000, 2);
    CHECK(std::fabs(rms_db(loud, 2, 48000) - rms_db(sine(500, 0.3, 96000), 2, 48000)) < 0.5);
}

TEST_CASE("Exciter adds high frequency content, saturation bends the waveform") {
    ToolsParams p;
    p.exc_amount.store(100);
    p.exc_freq.store(3000);
    p.exc_harmonics.store(2);
    Exciter x;
    x.prepare(fs, 2);
    auto s = sine(4000, 0.3, 48000);
    const auto ref = s;
    x.process(p, s.data(), 48000, 2);
    CHECK(s != ref);
    for (float v : s) CHECK(std::isfinite(v));
    ToolsParams q;
    q.sat_drive.store(24);
    Saturation sat;
    auto t = sine(200, 0.5, 4800);
    sat.process(q, t.data(), 4800, 2);
    CHECK(peak(t, 0) <= 0.26);   // tanh limit 1 × make-up of −12 dB
    CHECK(peak(t, 0) > 0.2);
    q.sat_drive.store(0);
    auto u = sine(200, 0.5, 4800);
    const auto uref = u;
    sat.process(q, u.data(), 4800, 2);
    CHECK(u == uref);  // 0 dB drive = off
}

TEST_CASE("Ducker lowers the channel while the trigger is loud") {
    ToolsParams p;
    p.duck_on.store(true);
    p.duck_depth.store(-12);
    p.duck_threshold.store(-40);
    p.duck_attack.store(10);
    p.duck_release.store(200);
    Ducker d;
    d.prepare(fs);
    auto a = sine(1000, 0.3, 48000);
    d.process(p, -10.0f, a.data(), 48000, 2);
    const double down = rms_db(sine(1000, 0.3, 48000), 2, 24000) - rms_db(a, 2, 24000);
    CHECK(down > 10.0);
    CHECK(down < 13.0);
    Ducker d2;
    d2.prepare(fs);
    auto b = sine(1000, 0.3, 48000);
    d2.process(p, -80.0f, b.data(), 48000, 2);
    CHECK(std::fabs(rms_db(b, 2, 0) - rms_db(sine(1000, 0.3, 48000), 2, 0)) < 0.1);
}

TEST_CASE("Loudness measures a stereo sine near the R128 value and normalization raises a quiet channel") {
    Loudness l;
    l.prepare(fs, 2);
    auto s = sine(1000, 0.1, 96000);  // −20 dBFS on both channels → about −20.7 LUFS
    l.measure(s.data(), 96000, 2);
    CHECK(l.short_term() == doctest::Approx(-20.7).epsilon(0.05));
    CHECK(l.momentary() == doctest::Approx(-20.7).epsilon(0.05));
    ToolsParams p;
    p.loud_on.store(true);
    p.loud_target.store(-16);
    p.loud_max_gain.store(12);
    p.loud_speed.store(2);
    LoudNorm n;
    n.prepare(fs);
    for (int i = 0; i < 20; ++i) {
        auto b = sine(1000, 0.1, 48000);
        n.process(p, l.short_term(), b.data(), 48000, 2);
    }
    CHECK(n.gain_db() > 4.0);
    CHECK(n.gain_db() <= 12.01);
    p.loud_on.store(false);
    auto off = sine(1000, 0.1, 480);
    const auto ref = off;
    n.process(p, l.short_term(), off.data(), 480, 2);
    CHECK(off == ref);
}

TEST_CASE("Crossfeed mixes some of each side into the other, bass shaker keeps only the lows") {
    BusToolsParams p;
    p.crossfeed_on.store(true);
    p.crossfeed_level.store(100);
    p.crossfeed_cutoff.store(700);
    Crossfeed c;
    c.prepare(fs);
    std::vector<float> lr(48000 * 2, 0.0f);
    for (int i = 0; i < 48000; ++i) lr[static_cast<std::size_t>(2 * i)] = static_cast<float>(0.5 * std::sin(2 * kPi * 300 * i / fs));  // left only
    c.process(p, lr.data(), 48000, 2);
    double right = 0;
    for (int i = 4800; i < 48000; ++i) right = std::max(right, static_cast<double>(std::fabs(lr[static_cast<std::size_t>(2 * i + 1)])));
    CHECK(right > 0.05);
    p.crossfeed_on.store(false);
    std::vector<float> off(480 * 2, 0.0f);
    off[0] = 1.0f;
    c.process(p, off.data(), 480, 2);
    CHECK(off[1] == 0.0f);

    BusToolsParams q;
    q.shaker.store(true);
    q.shaker_lowpass.store(80);
    q.shaker_stages.store(4);
    q.shaker_comp.store(0);
    Shaker sh;
    sh.prepare(fs, 2);
    auto low = sine(40, 0.5, 48000);
    auto high = sine(2000, 0.5, 48000);
    sh.process(q, low.data(), 48000, 2);
    Shaker sh2;
    sh2.prepare(fs, 2);
    sh2.process(q, high.data(), 48000, 2);
    CHECK(rms_db(low, 2, 24000) > rms_db(sine(40, 0.5, 48000), 2, 24000) - 3.0);
    CHECK(rms_db(high, 2, 24000) < rms_db(sine(2000, 0.5, 48000), 2, 24000) - 60.0);
}

TEST_CASE("The strip chain runs all tools without producing garbage") {
    StripDspParams p;
    p.tools.deess_on.store(true);
    p.tools.exp_on.store(true);
    p.tools.exc_amount.store(50);
    p.tools.sat_drive.store(6);
    p.tools.loud_on.store(true);
    p.tools.duck_on.store(true);
    StripChain chain;
    chain.prepare(fs, 2);
    for (int i = 0; i < 10; ++i) {
        auto b = sine(800, 0.2, 4800);
        chain.pre_fader(p, b.data(), 4800, 2, -20.0f);
        for (float v : b) CHECK(std::isfinite(v));
    }
    CHECK(chain.level_db() < 0.0f);
    CHECK(chain.lufs_momentary() > -60.0f);
}

#include "sb/engine/autoeq.hpp"

TEST_CASE("AutoEQ files are parsed into EQ filters") {
    const auto eq = sb::engine::parse_autoeq(
        "Preamp: -6.2 dB\n"
        "Filter 1: ON PK Fc 31 Hz Gain 3.5 dB Q 1.41\n"
        "Filter 2: ON LSC Fc 105 Hz Gain -2.1 dB Q 0.70\n"
        "Filter 3: OFF HSC Fc 10000 Hz Gain 4 dB\n"
        "Filter 4: ON XX Fc 500 Hz Gain 1 dB\n");
    CHECK(eq.preamp_db == doctest::Approx(-6.2));
    REQUIRE(eq.filters.size() == 3);
    CHECK(eq.filters[0].type == "peak");
    CHECK(eq.filters[0].freq == doctest::Approx(31));
    CHECK(eq.filters[1].type == "lshelf");
    CHECK(eq.filters[1].gain == doctest::Approx(-2.1));
    CHECK_FALSE(eq.filters[2].on);
    CHECK(eq.filters[2].type == "hshelf");
}

#include "sb/fft.hpp"

TEST_CASE("Spectrum shows a sine at its level and frequency") {
    std::vector<float> x(4096);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.5 * std::sin(2 * kPi * 1000.0 * static_cast<double>(i) / fs));
    const auto bands = sb::spectrum_bands_db(x.data(), x.size(), fs, 96);
    REQUIRE(bands.size() == 96);
    std::size_t best = 0;
    for (std::size_t i = 1; i < bands.size(); ++i) if (bands[i] > bands[best]) best = i;
    const double f = 20.0 * std::pow(1000.0, (static_cast<double>(best) + 0.5) / 96.0);  // 20 Hz … 20 kHz
    CHECK(f > 800.0);
    CHECK(f < 1250.0);
    CHECK(bands[best] == doctest::Approx(-6.0).epsilon(0.3));  // 0.5 amplitude = −6 dBFS
    sb::SampleRing ring;
    std::vector<float> in(2 * 1000, 0.25f);
    ring.push(in.data(), 1000, 2);
    std::vector<float> out(1000);
    ring.newest(out.data(), 1000);
    CHECK(out.front() == doctest::Approx(0.25f));
}

TEST_CASE("Noise filter lowers steady noise and lets a burst through") {
    ToolsParams p;
    p.denoise_on.store(true);
    p.denoise_amount.store(100);
    NoiseFilter nf;
    nf.prepare(fs, 1);
    std::uint32_t seed = 12345;
    auto noise = [&] { seed = seed * 1664525u + 1013904223u; return (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * 0.02f; };
    std::vector<float> in(48000 * 3), out;
    for (auto& v : in) v = noise();
    out = in;
    nf.process(p, out.data(), static_cast<int>(out.size()), 1);
    auto rms = [](const std::vector<float>& v, std::size_t from) {
        double s = 0;
        for (std::size_t i = from; i < v.size(); ++i) s += static_cast<double>(v[i]) * v[i];
        return std::sqrt(s / static_cast<double>(v.size() - from));
    };
    CHECK(rms(out, 96000) < 0.6 * rms(in, 96000));  // last second: noise went down by more than 4 dB
    // a burst of a tone appears after the noise floor has been learned
    std::vector<float> burst(24000);
    for (std::size_t i = 0; i < burst.size(); ++i) burst[i] = static_cast<float>(0.3 * std::sin(2 * kPi * 1000.0 * static_cast<double>(i) / fs)) + noise();
    auto burst_out = burst;
    nf.process(p, burst_out.data(), static_cast<int>(burst_out.size()), 1);
    CHECK(rms(burst_out, 6000) > 0.5 * rms(burst, 6000));  // the tone passes
    for (float v : burst_out) CHECK(std::isfinite(v));
    p.denoise_on.store(false);
    auto same = std::vector<float>(1000, 0.25f);
    nf.process(p, same.data(), 1000, 1);
    CHECK(same[0] == 0.25f);
}

TEST_CASE("Virtual surround puts the left speaker mostly in the left ear, later in the right") {
    BusToolsParams p;
    p.hrtf_on.store(true);
    Hrtf h;
    h.prepare(fs);
    std::vector<float> buf(8 * 4800, 0.0f);
    for (int i = 0; i < 4800; ++i) buf[static_cast<std::size_t>(i * 8)] = static_cast<float>(0.5 * std::sin(2 * kPi * 300.0 * i / fs));  // front left only
    h.process(p, buf.data(), 4800, 8);
    double l = 0, r = 0;
    for (int i = 480; i < 4800; ++i) { l += std::fabs(buf[static_cast<std::size_t>(i * 8)]); r += std::fabs(buf[static_cast<std::size_t>(i * 8 + 1)]); }
    CHECK(l > 1.2 * r);
    CHECK(r > 0.1 * l);  // the far ear still hears it
    for (int i = 0; i < 4800; ++i)
        for (int c = 2; c < 8; ++c) CHECK(buf[static_cast<std::size_t>(i * 8 + c)] == 0.0f);
    BusToolsParams off;
    std::vector<float> two(2 * 100, 0.1f);
    Hrtf h2;
    h2.prepare(fs);
    h2.process(p, two.data(), 100, 2);   // stereo bus: untouched
    CHECK(two[0] == 0.1f);
}

TEST_CASE("Speech noise reduction follows a broadband increase without losing a narrow signal") {
    ToolsParams p;
    p.denoise_on.store(true);
    NoiseFilter steady, speech;
    steady.prepare(fs, 1);
    speech.prepare(fs, 1);
    constexpr std::size_t count = 96000;
    std::uint32_t seed = 498652u;
    std::vector<float> unprocessed(count);
    for (std::size_t sample = 0; sample < count; ++sample) {
        seed = seed * 1664525u + 1013904223u;
        const float noise = static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
        const double time = static_cast<double>(sample) / fs;
        const float signal = time > 1.55 && time < 1.95
            ? static_cast<float>(0.22 * std::sin(2 * kPi * 562.5 * time)) : 0;
        unprocessed[sample] = noise * (time < 1.0 ? 0.01f : 0.075f) + signal;
    }
    auto steady_output = unprocessed;
    auto speech_output = unprocessed;
    steady.process(p, steady_output.data(), static_cast<int>(count), 1);
    p.denoise_voice.store(true);
    speech.process(p, speech_output.data(), static_cast<int>(count), 1);
    const auto energy = [](const std::vector<float>& data, std::size_t from, std::size_t to) {
        double total = 0;
        for (auto i = from; i < to; ++i) total += static_cast<double>(data[i]) * data[i];
        return total;
    };
    CHECK(energy(speech_output, 60000, 72500) < energy(steady_output, 60000, 72500) * 0.55);
    CHECK(energy(speech_output, 81000, 90000) > energy(unprocessed, 81000, 90000) * 0.50);
}
