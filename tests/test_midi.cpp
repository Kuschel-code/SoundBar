#include <doctest/doctest.h>

#include <map>

#include "sb/midi.hpp"

using sb::MidiMap;
using sb::MidiMessage;
using sb::MidiMode;

TEST_CASE("MIDI: learn, absolute, toggle, momentary, push-to-talk, feedback") {
    MidiMap map;
    std::map<std::string, nlohmann::json> values;
    auto cur = [&](const std::string& k) { return values.count(k) ? values[k] : nlohmann::json(false); };
    auto apply = [&](const MidiMessage& m) {
        auto acts = map.handle(m, cur);
        for (const auto& a : acts) values[a.key] = a.value;
        return acts.size();
    };

    map.learn("strip[0].gain", MidiMode::absolute, -60, 12);
    CHECK(map.learning());
    CHECK(apply({0xB2, 7, 100}) == 0);  // learned, nothing applied yet
    CHECK_FALSE(map.learning());
    REQUIRE(map.bindings().size() == 1);
    CHECK(map.bindings()[0].channel == 2);
    CHECK(map.bindings()[0].number == 7);
    apply({0xB2, 7, 127});
    CHECK(values["strip[0].gain"].get<double>() == doctest::Approx(12));
    apply({0xB2, 7, 0});
    CHECK(values["strip[0].gain"].get<double>() == doctest::Approx(-60));
    CHECK(apply({0xB3, 7, 64}) == 0);  // other channel

    map.learn("strip[0].mute", MidiMode::toggle, 0, 1);
    apply({0x90, 36, 100});
    apply({0x90, 36, 100});
    CHECK(values["strip[0].mute"] == true);
    apply({0x80, 36, 0});  // release does not toggle
    CHECK(values["strip[0].mute"] == true);
    apply({0x90, 36, 100});
    CHECK(values["strip[0].mute"] == false);

    map.learn("bus[0].mute", MidiMode::push_to_talk, 0, 1);
    apply({0x90, 40, 127});  // learn
    apply({0x90, 40, 127});
    CHECK(values["bus[0].mute"] == false);  // pressed = talk
    apply({0x90, 40, 0});                    // note on with velocity 0 = release
    CHECK(values["bus[0].mute"] == true);

    // Feedback: CC scaled back to 0 … 127, toggles as on/off values.
    auto fb = map.feedback("strip[0].gain", -24.0);
    REQUIRE(fb.size() == 1);
    CHECK(fb[0].status == 0xB2);
    CHECK(fb[0].data2 == 64);  // (−24 + 60) / 72 × 127 ≈ 63.5 → 64
    fb = map.feedback("strip[0].mute", true, 127, 0);
    REQUIRE(fb.size() == 1);
    CHECK(fb[0].status == 0x90);
    CHECK(fb[0].data2 == 127);

    // JSON round trip; learning again replaces the old binding of the same control.
    const auto j = map.to_json();
    auto again = MidiMap::from_json(j);
    CHECK(again.bindings().size() == 3);
    again.learn("strip[1].gain", MidiMode::absolute, -60, 12);
    std::map<std::string, nlohmann::json> v2;
    again.handle({0xB2, 7, 1}, [&](const std::string&) { return nlohmann::json(); });
    CHECK(again.bindings().size() == 3);
    CHECK_FALSE(sb::MidiBinding::from_json({{"type", "cc"}, {"channel", 20}, {"target", "x"}}).has_value());
}
