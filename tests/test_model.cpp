#include <doctest/doctest.h>

#include <filesystem>
#include <set>
#include <string>

#include "kw/error.hpp"
#include "kw/features.hpp"
#include "kw/model.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path model_dir = KW_MODEL_DIR;
bool have_model() { return fs::exists(model_dir / "params.json") && fs::exists(model_dir / "features.json"); }
}  // namespace

TEST_CASE("Namen zerlegen") {
    std::string pattern;
    std::vector<int> index;
    REQUIRE(kw::split_indices("Strip(0).EQ.channel[1].cell[12].f", pattern, index));
    CHECK(pattern == "strip[].eq.channel[].cell[].f");
    CHECK(index == std::vector<int>{0, 1, 12});
    CHECK_FALSE(kw::split_indices("strip[0", pattern, index));
    CHECK_FALSE(kw::split_indices("strip(0].gain", pattern, index));
    CHECK_FALSE(kw::split_indices("strip[].gain", pattern, index));
    CHECK_FALSE(kw::split_indices("", pattern, index));
}

TEST_CASE("Parameter-Register: kanonische und Voicemeeter-Namen") {
    if (!have_model()) {
        MESSAGE("Datenmodell fehlt (Python beim Konfigurieren nicht gefunden) – übersprungen");
        return;
    }
    const auto reg = kw::Registry::from_file(model_dir / "params.json");
    CHECK(reg.size() > 400);

    auto r = reg.resolve("Strip(0).Gain");
    REQUIRE(r.has_value());
    CHECK(r->param->path == "strip[].gain");
    CHECK(r->index == std::vector<int>{0});

    r = reg.resolve("Strip[1].A1");
    REQUIRE(r.has_value());
    CHECK(r->param->path == "strip[].route[]");
    CHECK(r->index == std::vector<int>{1, 0});

    r = reg.resolve("Strip[1].B3");
    REQUIRE(r.has_value());
    CHECK(r->index == std::vector<int>{1, 7});

    r = reg.resolve("bus[2].mode.amix");
    REQUIRE(r.has_value());
    CHECK(r->param->path == "bus[].mode");
    CHECK(r->enum_value == 1);

    r = reg.resolve("Bus[0].EQ.channel[1].cell[3].f");
    REQUIRE(r.has_value());
    CHECK(r->param->path == "bus[].eq.ch[].cell[].freq");
    CHECK(r->index == std::vector<int>{0, 1, 3});

    r = reg.resolve("soundboard.page[0].pad[3].gain");
    REQUIRE(r.has_value());
    CHECK(r->param->app == "kw.soundboard");

    CHECK_FALSE(reg.resolve("strip[0].gibtsnicht").has_value());
    CHECK_FALSE(reg.resolve("strip.gain").has_value());  // Index fehlt
}

TEST_CASE("Parameter-Register: Bereiche und Sonderwerte") {
    if (!have_model()) return;
    const auto reg = kw::Registry::from_file(model_dir / "params.json");
    const kw::ParamInfo* gain = reg.find("strip[].gain");
    REQUIRE(gain != nullptr);
    CHECK(reg.clamp(*gain, 20, false) == doctest::Approx(12));
    CHECK(reg.clamp(*gain, 20, true) == doctest::Approx(20));
    CHECK(reg.clamp(*gain, -500, true) == doctest::Approx(-144));
    const kw::ParamInfo* stop = reg.find("recorder.stop_after_s");
    REQUIRE(stop != nullptr);
    CHECK(reg.clamp(*stop, 0, false) == doctest::Approx(0));  // Sonderwert "aus"
    const kw::ParamInfo* vban_sr = reg.find("vban.out[].sr");
    REQUIRE(vban_sr != nullptr);
    CHECK(reg.clamp(*vban_sr, 48000, false).has_value());
    CHECK_FALSE(reg.clamp(*vban_sr, 47000, false).has_value());  // nicht in der VBAN-Tabelle
}

TEST_CASE("Funktionsschalter: Profile, Abhängigkeiten, Apps") {
    if (!have_model()) return;
    const auto fs_ = kw::FeatureSet::from_file(model_dir / "features.json");
    const auto potato = fs_.profile('P');
    CHECK(potato.count("rec.recorder") == 1);  // Aufnahme ist eingebaut und an
    CHECK(potato.count("rec.soundboard") == 0);

    std::set<std::string> on;
    const auto added = fs_.enable(on, "rec.soundboard_keys");
    CHECK(on.count("rec.soundboard") == 1);
    CHECK(on.count("ch.type_player") == 1);
    CHECK(on.count("rec.player") == 1);
    CHECK(on.count("ctl.hotkeys") == 1);
    CHECK(added.size() == 4);
    CHECK(fs_.required_apps(on) == std::set<std::string>{"kw.soundboard", "kw.macro-buttons"});

    auto p = potato;
    CHECK_THROWS_AS(fs_.disable(p, "ctl.macro", false), kw::Error);
    const auto removed = fs_.disable(p, "ctl.macro", true);
    CHECK(p.count("ctl.gamepad") == 0);
    CHECK(!removed.empty());
    CHECK(kw::feature_effective(true, true, std::nullopt, false) == false);
    CHECK(kw::feature_effective(true, true, true, std::nullopt) == true);
}
