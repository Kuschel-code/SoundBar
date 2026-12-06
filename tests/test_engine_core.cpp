#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "sb/control.hpp"
#include "sb/mixer.hpp"
#include "sb/mixer_binding.hpp"
#include "sb/param_store.hpp"
#include "sb/resampler.hpp"
#include "sb/rt.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path model_dir = SB_MODEL_DIR;
bool have_model() { return fs::exists(model_dir / "params.json"); }

constexpr double kPi = 3.14159265358979323846;

sb::MixerLayout layout(int strips, int buses, int strip_ch = 2, int bus_ch = 2) {
    sb::MixerLayout l;
    l.sample_rate = 48000;
    l.max_block = 256;
    l.smooth_ms = 0;  // no ramps: exact values in tests
    l.strip_channels.assign(static_cast<std::size_t>(strips), strip_ch);
    l.bus_channels.assign(static_cast<std::size_t>(buses), bus_ch);
    return l;
}

// Runs one block with constant input value per strip; returns bus outputs.
std::vector<std::vector<float>> run(sb::Mixer& m, const std::vector<float>& level, int frames = 64) {
    std::vector<std::vector<float>> in(level.size()), out(static_cast<std::size_t>(m.buses()));
    std::vector<const float*> ip;
    std::vector<float*> op;
    for (std::size_t s = 0; s < level.size(); ++s) {
        in[s].assign(static_cast<std::size_t>(frames * m.layout().strip_channels[s]), level[s]);
        ip.push_back(in[s].data());
    }
    for (std::size_t b = 0; b < out.size(); ++b) {
        out[b].assign(static_cast<std::size_t>(frames * m.layout().bus_channels[b]), -1.0f);
        op.push_back(out[b].data());
    }
    m.process(ip.data(), op.data(), frames);
    return out;
}
}  // namespace

TEST_CASE("SPSC queue and audio ring") {
    sb::SpscQueue<int> q(3);
    CHECK(q.capacity() == 4);
    for (int i = 0; i < 4; ++i) CHECK(q.push(i));
    CHECK_FALSE(q.push(99));
    int v = -1;
    CHECK(q.pop(v));
    CHECK(v == 0);
    CHECK(q.size() == 3);

    sb::AudioRing r;
    r.prepare(2, 8);
    const float a[] = {1, 2, 3, 4, 5, 6};
    CHECK(r.write(a, 3) == 3);
    CHECK(r.fill() == 3);
    float b[8] = {};
    CHECK(r.read(b, 4) == 3);  // one frame missing → silence
    CHECK(b[0] == 1);
    CHECK(b[5] == 6);
    CHECK(b[6] == 0);
    for (int i = 0; i < 10; ++i) r.write(a, 3);  // wraps and overruns
    CHECK(r.fill() == 8);
}

TEST_CASE("Smoother and level helpers") {
    sb::LinearSmoother s;
    s.reset(0);
    s.set_target(1, 4);
    CHECK(s.next() == doctest::Approx(0.25));
    s.next();
    s.next();
    CHECK(s.next() == doctest::Approx(1.0));
    CHECK(s.settled());
    CHECK(sb::db_to_gain(0) == doctest::Approx(1.0));
    CHECK(sb::db_to_gain(-6.0206f) == doctest::Approx(0.5).epsilon(1e-4));
    CHECK(sb::db_to_gain(-200) == 0.0f);
    sb::PeakMeter pm;
    pm.update(0.5f);
    pm.update(0.25f);
    CHECK(pm.take() == doctest::Approx(0.5));
    CHECK(pm.take() == 0.0f);
}

TEST_CASE("Resampler keeps level and rate") {
    sb::Resampler rs;
    rs.prepare(1, 512);
    // Constant signal stays constant.
    std::vector<float> ones(512, 1.0f), out(1024, 0.0f);
    std::size_t n = rs.process(ones.data(), ones.size(), out.data(), out.size(), 1.0);
    CHECK(n >= 500);
    for (std::size_t i = 1; i < n; ++i) REQUIRE(out[i] == doctest::Approx(1.0f));

    // 44.1 kHz sine → 48 kHz: output count follows the ratio, amplitude is preserved.
    rs.reset();
    const double ratio = 44100.0 / 48000.0;
    std::size_t produced = 0;
    double sumsq = 0;
    std::size_t counted = 0;
    for (int block = 0; block < 100; ++block) {
        std::vector<float> in(441);
        for (int i = 0; i < 441; ++i)
            in[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(2 * kPi * 1000.0 * (block * 441 + i) / 44100.0));
        const std::size_t got = rs.process(in.data(), in.size(), out.data(), out.size(), ratio);
        if (block > 2)
            for (std::size_t i = 0; i < got; ++i) {
                sumsq += static_cast<double>(out[i]) * out[i];
                ++counted;
            }
        produced += got;
    }
    CHECK(static_cast<double>(produced) == doctest::Approx(44100.0 / ratio).epsilon(0.001));
    CHECK(std::sqrt(sumsq / static_cast<double>(counted)) == doctest::Approx(std::sqrt(0.5)).epsilon(0.01));
}

TEST_CASE("Drift controller pushes the ratio towards the target fill") {
    sb::DriftController d;
    d.configure(1000, 500);
    CHECK(d.update(1500) > 1.0);
    d.reset();
    CHECK(d.update(500) < 1.0);
    d.reset();
    for (int i = 0; i < 100000; ++i) d.update(5000);
    CHECK(d.factor() <= 1.0 + 500e-6 + 1e-12);
}

TEST_CASE("Mixer: routing, gain layer, mute, solo, mono") {
    sb::Mixer m;
    m.configure(layout(2, 2));
    auto out = run(m, {0.5f, 0.25f});
    CHECK(out[0][0] == 0.0f);  // nothing routed yet

    m.set_route(0, 0, true);
    m.set_route(1, 0, true);
    m.set_route(1, 1, true);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[0][0] == doctest::Approx(0.75));
    CHECK(out[1][1] == doctest::Approx(0.25));

    m.set_strip_gain(0, -6.0206f);
    m.set_layer(1, 1, -6.0206f);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[0][0] == doctest::Approx(0.5).epsilon(1e-3));
    CHECK(out[1][0] == doctest::Approx(0.125).epsilon(1e-3));

    m.set_layer_post(0, 0, false);  // pre-fader tap ignores the strip fader
    out = run(m, {0.5f, 0.25f});
    CHECK(out[0][0] == doctest::Approx(0.75).epsilon(1e-3));

    m.set_strip_mute(1, true);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[1][0] == 0.0f);
    m.set_strip_mute(1, false);

    m.set_strip_solo(1, true);
    m.set_layer_post(0, 0, true);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[0][0] == doctest::Approx(0.25));  // only the solo strip
    m.set_strip_solo(1, false);

    m.set_bus_mute(1, true);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[1][0] == 0.0f);
    m.set_bus_mute(1, false);
    m.set_bus_gain(1, -144.0f);
    out = run(m, {0.5f, 0.25f});
    CHECK(out[1][0] == 0.0f);
}

TEST_CASE("Mixer: channel mapping, mono, meters and reconfigure") {
    sb::Mixer m;
    sb::MixerLayout l = layout(1, 1, 1, 8);  // mono strip into an 8-channel bus
    m.configure(l);
    m.set_route(0, 0, true);
    auto out = run(m, {0.5f});
    CHECK(out[0][0] == doctest::Approx(0.5));
    CHECK(out[0][1] == doctest::Approx(0.5));
    CHECK(out[0][2] == 0.0f);
    CHECK(m.take_strip_peak(0, 0) == doctest::Approx(0.5));
    CHECK(m.take_bus_peak(0, 1) == doctest::Approx(0.5));
    CHECK(m.take_bus_peak(0, 1) == 0.0f);

    // Stereo strip with different channels; strip mono averages, bus swap exchanges L/R.
    sb::Mixer s;
    s.configure(layout(1, 1));
    s.set_route(0, 0, true);
    std::vector<float> in = {1.0f, 0.0f, 1.0f, 0.0f};
    std::vector<float> o(4, 0);
    const float* ip[] = {in.data()};
    float* op[] = {o.data()};
    s.set_bus_mono(0, sb::BusMono::swap);
    s.process(ip, op, 2);
    CHECK(o[0] == 0.0f);
    CHECK(o[1] == 1.0f);
    s.set_strip_mono(0, true);
    s.process(ip, op, 2);
    CHECK(o[0] == doctest::Approx(0.5));
    CHECK(o[1] == doctest::Approx(0.5));

    // Reconfigure keeps values of existing strips and adds new ones with defaults.
    s.set_strip_gain(0, -6.0206f);
    s.configure(layout(2, 2));
    s.collect_garbage();
    auto r = run(s, {1.0f, 1.0f});
    CHECK(r[0][0] == doctest::Approx(0.5).epsilon(1e-3));  // strip 0 still routed to bus 0 at −6 dB, mono on
    CHECK(r[1][0] == 0.0f);
    CHECK(s.generation() == 2);

    // Blocks larger than max_block are processed in chunks.
    auto big = run(s, {1.0f, 1.0f}, 1000);
    CHECK(big[0][2 * 999] == doctest::Approx(0.5).epsilon(1e-3));
}

TEST_CASE("Mixer: gain changes are smoothed") {
    sb::Mixer m;
    sb::MixerLayout l = layout(1, 1);
    l.smooth_ms = 1;  // 48 samples
    m.configure(l);
    m.set_route(0, 0, true);
    run(m, {1.0f});
    m.set_strip_gain(0, -144.0f);
    auto out = run(m, {1.0f}, 96);
    CHECK(out[0][0] < 1.0f);
    CHECK(out[0][0] > 0.9f);              // first sample barely moved
    CHECK(out[0][2 * 95] == 0.0f);        // ramp finished
}

TEST_CASE("Script parser and pattern matching") {
    std::vector<std::string> errors;
    const auto st = sb::parse_script("Strip(0).Gain = -6; Bus(2).Mute = 1;\nStrip[0].Gain += 3\nStrip[1].Label = \"Mic; 1\"\nbroken", errors);
    REQUIRE(st.size() == 4);
    CHECK(st[0].target == "Strip(0).Gain");
    CHECK(st[0].value == -6);
    CHECK(st[2].op == '+');
    CHECK(st[3].value == "Mic; 1");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].find("line 4") == 0);

    CHECK(sb::pattern_matches("strip[*]", "strip[3].gain"));
    CHECK(sb::pattern_matches("strip[*].gain", "strip[3].gain"));
    CHECK_FALSE(sb::pattern_matches("strip[*].gain", "strip[3].gain_in"));
    CHECK(sb::pattern_matches("bus[1]", "bus[1].eq.ch[0].cell[2].freq"));
    CHECK_FALSE(sb::pattern_matches("bus[1]", "bus[10].mute"));
}

TEST_CASE("Parameter store, control protocol and mixer binding") {
    if (!have_model()) {
        MESSAGE("data model missing (Python not found at configure time) – skipped");
        return;
    }
    const auto reg = sb::Registry::from_file(model_dir / "params.json");
    sb::ParamStore store(reg, {8, 8});

    // Defaults from the model, incl. array defaults and def_type.
    CHECK(*store.get("strip[0].gain") == 0);
    CHECK(*store.get("strip[0].route[0]") == true);
    CHECK(*store.get("strip[0].route[1]") == false);
    CHECK(*store.get("strip[0].route[5]") == true);
    CHECK(*store.get("strip[2].in.channels") == 2);
    store.set("strip[2].type", "virtual");
    CHECK(*store.get("strip[2].in.channels") == 8);

    // Validation: clamping, enums, aliases, bounds.
    auto r = store.set("Strip(0).Gain", 99);
    CHECK(r.ok);
    CHECK(r.key == "strip[0].gain");
    CHECK(r.value == 12);
    CHECK(store.set("strip[0].gain", 30, true).value == 30);  // expert range
    CHECK(store.set("Strip[1].B2", 1).key == "strip[1].route[6]");
    CHECK(*store.get("strip[1].route[6]") == true);
    CHECK(store.set("bus[0].mode", "amix").ok);
    CHECK_FALSE(store.set("bus[0].mode", "nonsense").ok);
    CHECK(store.set("bus[0].mode", "normal").ok);
    CHECK(store.set("Bus[0].Mode.Amix", 1).value == "amix");
    CHECK_FALSE(store.set("strip[8].gain", 0).ok);          // only 8 strips
    CHECK_FALSE(store.set("strip[0].route[8]", true).ok);  // only 8 buses
    CHECK_FALSE(store.set("strip[0].gain", "loud").ok);
    CHECK_FALSE(store.set("strip[0].nothing", 1).ok);
    CHECK(store.add("strip[0].gain", -40).value == -10);
    CHECK(store.expand("strip[*].gain").size() == 8);
    CHECK(store.expand("strip[0].route[*]").size() == 8);
    CHECK(store.expand("bus[1]").size() > 10);

    // Control protocol.
    sb::Control control(store);
    std::vector<std::string> changed;
    control.on_change([&](const std::string& key, const nlohmann::json&, const std::string&) { changed.push_back(key); });
    control.on_command([](const std::string& cmd, const nlohmann::json&) { return cmd == "restart" ? std::string() : std::string("unknown command"); });
    sb::ControlClient ui;
    auto rep = control.handle_text(R"({"op":"hello","client":"ui","protocol":1,"id":1})", ui);
    CHECK(rep["ok"] == true);
    CHECK(rep["id"] == 1);
    CHECK(ui.name == "ui");
    rep = control.handle({{"op", "set"}, {"path", "Strip(1).Mute"}, {"value", true}}, ui);
    CHECK(rep["ok"] == true);
    CHECK(rep["path"] == "strip[1].mute");
    CHECK(changed.back() == "strip[1].mute");
    rep = control.handle({{"op", "get"}, {"paths", {"strip[*].mute", "bus[0].gain"}}}, ui);
    CHECK(rep["values"]["strip[1].mute"] == true);
    CHECK(rep["values"].size() == 9);
    rep = control.handle({{"op", "script"}, {"text", "Strip(2).Gain = -6; Bus(1).Mute = 1; Command.Restart = 1; Nope = 1"}}, ui);
    CHECK(rep["applied"] == 3);
    CHECK(rep["errors"].size() == 1);
    rep = control.handle({{"op", "subscribe"}, {"paths", {"strip[*]"}}}, ui);
    CHECK(rep["ok"] == true);
    CHECK(sb::Control::event_for(ui, "strip[2].gain", -6, "midi")["ev"] == "changed");
    CHECK(sb::Control::event_for(ui, "bus[1].mute", true, "midi").is_null());
    CHECK(control.handle({{"op", "fly"}}, ui)["ok"] == false);
    CHECK(control.handle_text("{not json", ui)["ok"] == false);

    // Binding: the store drives the mixer.
    sb::Mixer mixer;
    sb::ParamStore small(reg, {2, 2});
    mixer.configure(sb::layout_from_store(small, 48000, 256));
    CHECK(mixer.strips() == 2);
    CHECK(mixer.layout().bus_channels[0] == 8);
    sb::Control c2(small);
    c2.on_change([&](const std::string& key, const nlohmann::json& v, const std::string&) { sb::apply_to_mixer(mixer, key, v); });
    sb::sync_mixer(mixer, small);  // default: strip → A1 (bus 0); bus 1 = B1 index 5 does not exist here
    c2.run_script("Strip(0).Gain = -6.0206; Strip(1).A2 = 1", "test");
    std::vector<float> in0(2 * 64, 1.0f), in1(2 * 64, 1.0f), o0(8 * 64), o1(8 * 64);
    const float* ip[] = {in0.data(), in1.data()};
    float* op[] = {o0.data(), o1.data()};
    for (int i = 0; i < 10; ++i) mixer.process(ip, op, 64);  // let the 10 ms ramps finish
    CHECK(o0[8 * 63] == doctest::Approx(1.5).epsilon(1e-3));  // strip 0 (−6 dB) + strip 1 on A1
    CHECK(o1[8 * 63] == doctest::Approx(1.0).epsilon(1e-3));  // strip 1 on A2
}

TEST_CASE("Mixer: external effects FX1/FX2 send and return") {
    sb::Mixer m;
    m.configure(layout(1, 1));
    m.strip_dsp(0)->send_ext[0].store(10.0f);  // full send (pre-fader)
    m.set_strip_mute(0, true);                 // pre-fader send still works
    auto out = run(m, {0.5f});
    const float* s = m.ext_send(0);
    REQUIRE(s != nullptr);
    CHECK(s[0] == doctest::Approx(0.5f));
    CHECK(s[1] == doctest::Approx(0.5f));
    CHECK(m.ext_send(1)[0] == 0.0f);
    CHECK(out[0][0] == 0.0f);
    // Return into the bus with ret.fx1 = 5 (half).
    m.bus_dsp(0)->ret_ext[0].store(5.0f);
    std::vector<float> ret(2 * 64, 0.4f);
    m.set_ext_return(0, ret.data(), 64);
    out = run(m, {0.0f});
    CHECK(out[0][0] == doctest::Approx(0.2f));
    m.set_ext_return(0, nullptr, 64);
    out = run(m, {0.0f});
    CHECK(out[0][0] == 0.0f);
}
