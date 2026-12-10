// Profiles, macro buttons and hotkey parsing in the engine (null devices, no server).
#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <thread>

#include "sb/engine/engine.hpp"
#include "sb/engine/hotkeys.hpp"
#include "sb/engine/serial_bridge.hpp"
#include "sb/engine/vban_video.hpp"
#include "sb/vban.hpp"

namespace fs = std::filesystem;

TEST_CASE("Hotkey parsing") {
    using sb::engine::Hotkeys;
    const auto a = Hotkeys::parse("Ctrl+Alt+F1");
    REQUIRE(a);
    CHECK(a->mods == 3u);
    CHECK(a->vk == 0x70u);
    CHECK(Hotkeys::parse("Strg+Alt+F1") == a);
    const auto b = Hotkeys::parse("shift + num5");
    REQUIRE(b);
    CHECK(b->mods == 4u);
    CHECK(b->vk == 0x65u);
    CHECK(Hotkeys::parse("Win+M")->vk == static_cast<unsigned>('M'));
    CHECK(Hotkeys::parse("MediaPlay")->mods == 0u);
    CHECK_FALSE(Hotkeys::parse("Hyper+F1"));
    CHECK_FALSE(Hotkeys::parse("Ctrl+"));
    CHECK_FALSE(Hotkeys::parse("Ctrl+Banana"));
}

TEST_CASE("Hotkeys: push and toggle events, volume keys") {
    sb::engine::Hotkeys hk;
    std::vector<std::pair<int, bool>> got;
    std::vector<int> vol;
    std::mutex m;
    hk.start(
        [&](int i, bool down) {
            std::lock_guard<std::mutex> lk(m);
            got.emplace_back(i, down);
        },
        [&](int k) {
            std::lock_guard<std::mutex> lk(m);
            vol.push_back(k);
        });
    hk.set({"Ctrl+F1", "", "F2"});
    CHECK_FALSE(hk.on_key(0x70, true, 0));   // F1 without Ctrl: nothing
    CHECK_FALSE(hk.on_key(0x70, true, 1));   // Ctrl+F1 down
    CHECK_FALSE(hk.on_key(0x70, true, 1));   // auto-repeat: ignored
    CHECK_FALSE(hk.on_key(0x70, false, 1));  // up
    CHECK_FALSE(hk.on_key(0xAF, true, 0));   // volume keys off: not swallowed
    hk.set_volume_keys(true);
    CHECK(hk.on_key(0xAF, true, 0));
    CHECK(hk.on_key(0xAD, true, 0));
    for (int i = 0; i < 100; ++i) {
        {
            std::lock_guard<std::mutex> lk(m);
            if (got.size() >= 2 && vol.size() >= 2) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    hk.stop();
    REQUIRE(got.size() == 2);
    CHECK(got[0] == std::make_pair(0, true));
    CHECK(got[1] == std::make_pair(0, false));
    REQUIRE(vol.size() == 2);
    CHECK(vol[0] == 1);
    CHECK(vol[1] == 0);
}

TEST_CASE("Engine: profiles and macro buttons") {
    const fs::path model_dir = SB_MODEL_DIR;
    if (!fs::exists(model_dir / "params.json")) return;
    const fs::path state = fs::temp_directory_path() / "sb-profile-test";
    fs::remove_all(state);
    fs::create_directories(state);
    sb::engine::EngineOptions eo;
    eo.model_dir = model_dir;
    eo.state_file = state / "state.json";
    eo.api = "null";
    eo.strips = 2;
    eo.buses = 2;
    sb::engine::Engine engine(eo);
    std::string err;
    REQUIRE_MESSAGE(engine.start(err), err);
    sb::ControlClient c;
    c.name = "test";
    auto req = [&](const nlohmann::json& j) { return engine.handle(j, c); };

    req({{"op", "set"}, {"path", "strip[0].gain"}, {"value", -6.0}});
    req({{"op", "set"}, {"path", "strip[1].mute"}, {"value", true}});
    req({{"op", "set"}, {"path", "ui.theme"}, {"value", "light"}});
    auto r = req({{"op", "profiles"}, {"action", "save"}, {"name", "Talk/../x"}});
    REQUIRE(r["ok"] == true);
    CHECK(r["name"] == "Talk..x");
    r = req({{"op", "profiles"}, {"action", "list"}});
    REQUIRE(r["profiles"].size() == 1);

    req({{"op", "set"}, {"path", "strip[0].gain"}, {"value", 3.0}});
    req({{"op", "set"}, {"path", "strip[1].mute"}, {"value", false}});
    req({{"op", "set"}, {"path", "bus[0].gain"}, {"value", -10.0}});  // not in the profile → default
    req({{"op", "set"}, {"path", "ui.theme"}, {"value", "dark"}});    // interface: untouched
    r = req({{"op", "profiles"}, {"action", "load"}, {"name", "Talk..x"}});
    REQUIRE(r["ok"] == true);
    auto get = [&](const std::string& k) { return req({{"op", "get"}, {"paths", {k}}})["values"][k]; };
    CHECK(get("strip[0].gain").get<double>() == doctest::Approx(-6.0));
    CHECK(get("strip[1].mute") == true);
    CHECK(get("bus[0].gain").get<double>() == doctest::Approx(0.0));
    CHECK(get("ui.theme") == "dark");
    CHECK(req({{"op", "profiles"}, {"action", "load"}, {"name", "nope"}})["ok"] == false);
    CHECK(req({{"op", "profiles"}, {"action", "delete"}, {"name", "Talk..x"}})["ok"] == true);

    // Macro buttons: push runs "on" on press and "off" on release; toggle alternates.
    r = req({{"op", "macro"}, {"action", "set"}, {"buttons", {
        {{"label", "Talk"}, {"mode", "push"}, {"hotkey", "Ctrl+F1"}, {"on", "Strip(0).Mute = 0"}, {"off", "Strip(0).Mute = 1"}},
        {{"label", "Music"}, {"mode", "toggle"}, {"on", "Bus(1).Gain = -20"}, {"off", "Bus(1).Gain = 0"}}}}});
    REQUIRE(r["ok"] == true);
    req({{"op", "macro"}, {"action", "press"}, {"index", 0}});
    CHECK(get("strip[0].mute") == false);
    req({{"op", "macro"}, {"action", "release"}, {"index", 0}});
    CHECK(get("strip[0].mute") == true);
    req({{"op", "macro"}, {"action", "press"}, {"index", 1}});
    CHECK(get("bus[1].gain").get<double>() == doctest::Approx(-20.0));
    req({{"op", "macro"}, {"action", "press"}, {"index", 1}});
    CHECK(get("bus[1].gain").get<double>() == doctest::Approx(0.0));
    CHECK(req({{"op", "macro"}, {"action", "set"}, {"buttons", {{{"hotkey", "Bogus+1"}}}}})["ok"] == false);
    CHECK(fs::exists(state / "macros.json"));
    engine.stop();
}

TEST_CASE("Engine: device checker with null devices") {
    const fs::path model_dir = SB_MODEL_DIR;
    if (!fs::exists(model_dir / "params.json")) return;
    sb::engine::EngineOptions eo;
    eo.model_dir = model_dir;
    eo.api = "null";
    eo.null_tone_hz = 1000;
    eo.strips = 1;
    eo.buses = 1;
    sb::engine::Engine engine(eo);
    std::string err;
    REQUIRE_MESSAGE(engine.start(err), err);
    sb::ControlClient c;
    auto r = engine.handle({{"op", "device_test"}, {"action", "start"}, {"dir", "in"}, {"id", "null:in:0"}}, c);
    REQUIRE_MESSAGE(r["ok"] == true, r.dump());
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    r = engine.handle({{"op", "device_test"}, {"action", "status"}}, c);
    CHECK(r["running"] == true);
    REQUIRE(!r["peaks"].empty());
    CHECK(r["peaks"][0].get<double>() > -40.0);  // the null input plays a tone
    r = engine.handle({{"op", "device_test"}, {"action", "start"}, {"dir", "out"}, {"id", ""}, {"tone_hz", 440}}, c);
    CHECK(r["ok"] == true);
    CHECK(r["dir"] == "out");
    // Over the control protocol "id" is the request id (a number); the device travels in "device".
    r = engine.handle({{"op", "device_test"}, {"action", "start"}, {"dir", "in"}, {"id", 7}, {"device", "null:in:0"}}, c);
    CHECK_MESSAGE(r["ok"] == true, r.dump());
    r = engine.handle({{"op", "device_test"}, {"action", "stop"}}, c);
    CHECK(r["running"] == false);
    engine.stop();
}

TEST_CASE("VBAN serial packets and MIDI parsing") {
    const std::string p = sb::vban::serial_packet("MIDI1", 7, std::string("\x90\x3c\x7f", 3), 0, true);
    CHECK(p.size() == sb::vban::kHeaderSize + 3);
    CHECK((static_cast<unsigned char>(p[4]) & 0xE0) == 0x20);
    std::string serial;
    const auto h = sb::vban::parse(p.data(), p.size(), nullptr, nullptr, &serial);
    REQUIRE(h);
    CHECK(h->protocol == sb::vban::Protocol::serial);
    CHECK(h->stream == "MIDI1");
    CHECK(h->sample_rate == 31250);
    CHECK(serial == std::string("\x90\x3c\x7f", 3));
    CHECK(sb::vban::baud_index(115200) == 14);
    CHECK(sb::vban::baud_from_index(8) == 9600);

    sb::engine::MidiParser mp;
    std::vector<std::array<int, 3>> got;
    auto emit = [&](unsigned char s, unsigned char a, unsigned char b) { got.push_back({s, a, b}); };
    mp.feed(std::string("\xB0\x07\x40\x08\x7f", 5), emit);       // CC + running status
    mp.feed(std::string("\xF8\xC1\x05\xF0\x01\x02\xF7", 7), emit);  // clock, program change, SysEx ignored
    mp.feed(std::string("\x90\x3c", 2), emit);                     // split message …
    mp.feed(std::string("\x40", 1), emit);                         // … completed
    REQUIRE(got.size() == 4);
    CHECK(got[0] == std::array<int, 3>{0xB0, 7, 0x40});
    CHECK(got[1] == std::array<int, 3>{0xB0, 8, 0x7f});
    CHECK(got[2] == std::array<int, 3>{0xC1, 5, 0});
    CHECK(got[3] == std::array<int, 3>{0x90, 0x3c, 0x40});
}

TEST_CASE("VBAN FRAME packets (video) and reassembly") {
    std::string img(5000, '\0');
    for (std::size_t i = 0; i < img.size(); ++i) img[i] = static_cast<char>(i * 7);
    const auto pk = sb::vban::frame_packets("Video1", 42, img);
    REQUIRE(pk.size() == 4);  // 1436 × 3 + 692
    CHECK(static_cast<unsigned char>(pk[0][4]) == 0x89);  // FRAME, 12 Mbps index
    CHECK(pk[0][7] == 0x01);
    CHECK(pk[1][7] == 0x02);
    CHECK(pk[3][7] == 0x04);
    CHECK(static_cast<unsigned char>(pk[2][5]) == 2);
    sb::vban::FrameAssembler a;
    std::string stream, out;
    for (std::size_t i = 0; i < pk.size(); ++i) {
        const bool done = a.feed(pk[i].data(), pk[i].size(), stream, out);
        CHECK(done == (i + 1 == pk.size()));
    }
    CHECK(stream == "Video1");
    CHECK(out == img);
    // A lost packet drops the frame; the next frame is complete again.
    const auto pk2 = sb::vban::frame_packets("Video1", 43, img);
    out.clear();
    CHECK_FALSE(a.feed(pk2[0].data(), pk2[0].size(), stream, out));
    CHECK_FALSE(a.feed(pk2[2].data(), pk2[2].size(), stream, out));
    CHECK_FALSE(a.feed(pk2[3].data(), pk2[3].size(), stream, out));
    CHECK(out.empty());
    const auto one = sb::vban::frame_packets("Video1", 44, std::string("tiny"));
    REQUIRE(one.size() == 1);
    CHECK(one[0][7] == 0x05);
    CHECK(a.feed(one[0].data(), one[0].size(), stream, out));
    CHECK(out == "tiny");
    CHECK(sb::engine::base64("Man") == "TWFu");
    CHECK(sb::engine::base64("Ma") == "TWE=");
}
