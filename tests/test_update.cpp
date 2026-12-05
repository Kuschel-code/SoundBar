#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "kw/error.hpp"
#include "kw/install_state.hpp"
#include "kw/minisign.hpp"
#include "kw/update.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path data_dir = KW_TEST_DATA_DIR;
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
kw::SemVer v(const char* s) { return *kw::SemVer::parse(s); }
}  // namespace

TEST_CASE("Release-Manifest lesen (Format von make_release.py)") {
    const auto m = kw::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.1.json"));
    CHECK(m.product == "KlangWerk");
    CHECK(m.version == v("2.0.1"));
    CHECK(m.channel == "stable");
    CHECK(m.driver_version == std::string("2.0.0.1"));
    CHECK(m.files.size() == 4);
    REQUIRE(m.deltas.size() == 1);
    CHECK(m.deltas[0].from == "2.0.0");
    CHECK(m.deltas[0].removed == std::vector<std::string>{"docs/alt.txt"});
    CHECK_THROWS_AS(kw::ReleaseManifest::parse("{\"format\": 1, \"product\": \"Anderes\"}"), kw::Error);
}

TEST_CASE("Release-Manifest ist signiert") {
    const auto key = kw::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    const auto sig = kw::MinisignSignature::parse(read(data_dir / "release-manifest-2.0.1.json.minisig"));
    REQUIRE(key.has_value());
    REQUIRE(sig.has_value());
    CHECK(kw::minisign_verify_file(*key, *sig, data_dir / "release-manifest-2.0.1.json") == kw::VerifyStatus::ok);
}

TEST_CASE("Update-Plan: Delta, Vollpaket, Erstinstallation") {
    const auto m200 = kw::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.0.json"));
    const auto m201 = kw::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.1.json"));

    const auto delta = kw::plan_update(&m200, m201, v("2.0.0"));
    CHECK(delta.is_delta);
    CHECK(delta.package.name == "KlangWerk-2.0.0-to-2.0.1-win-x64.zip");
    CHECK(delta.fetch == std::vector<std::string>{"bin/kwtool.exe", "docs/neu.txt"});
    CHECK(delta.reuse == std::vector<std::string>{"sdk/include/klangwerk/kw_module.h", "version.json"});
    CHECK(delta.removed == std::vector<std::string>{"docs/alt.txt"});
    CHECK_FALSE(delta.driver_changed);

    auto tampered = m200;  // installierte Datei weicht ab → Delta passt nicht → Vollpaket
    for (auto& f : tampered.files)
        if (f.path == "version.json") f.sha256 = std::string(64, '0');
    const auto full = kw::plan_update(&tampered, m201, v("2.0.0"));
    CHECK_FALSE(full.is_delta);
    CHECK(full.package.name == "KlangWerk-2.0.1-win-x64.zip");
    CHECK(full.fetch.size() == 4);
    CHECK(full.removed == std::vector<std::string>{"docs/alt.txt"});

    const auto first = kw::plan_update(nullptr, m201, v("2.0.0"));
    CHECK_FALSE(first.is_delta);
    CHECK(first.driver_changed);

    CHECK_THROWS_AS(kw::plan_update(&m200, m201, v("2.0.0-alpha.0")), kw::Error);  // Updater zu alt
}

TEST_CASE("GitHub-Releases: Auswahl je Kanal") {
    const auto rel = kw::parse_github_releases(read(data_dir / "github-releases.json"));
    CHECK(rel.size() == 5);  // ohne Entwurf, App-Release und Katalog
    auto pick = kw::pick_update(rel, kw::Channel::stable, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.0.1");
    CHECK(pick->assets.at("release-manifest.json").find("/v2.0.1/") != std::string::npos);
    pick = kw::pick_update(rel, kw::Channel::beta, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.1.0-beta.1");
    pick = kw::pick_update(rel, kw::Channel::nightly, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.1.0-nightly.20261205");
    CHECK_FALSE(kw::pick_update(rel, kw::Channel::stable, v("2.0.1")).has_value());
    CHECK_FALSE(kw::pick_update(rel, kw::Channel::stable, v("2.0.0"), "2.0.1").has_value());
    pick = kw::pick_update(rel, kw::Channel::stable, v("1.0.0"), "2.0.1");  // v1.9.0 hat kein Manifest
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.0.0");
    CHECK(kw::parse_channel("stabil") == kw::Channel::stable);
    CHECK_FALSE(kw::parse_channel("irgendwas").has_value());
}

TEST_CASE("Rollback nach zwei Starts ohne Gesund-Meldung") {
    kw::InstallState s;
    s.current = "2.0.0";
    kw::install_pending(s, "2.0.1");
    auto d = kw::begin_start(s, 2);
    CHECK(d.version == "2.0.1");
    d = kw::begin_start(s, 2);
    CHECK(d.version == "2.0.1");
    d = kw::begin_start(s, 2);  // zweimal nicht gesund geworden
    CHECK(d.rolled_back);
    CHECK(d.version == "2.0.0");
    CHECK(d.failed_version == "2.0.1");
    CHECK(s.failed == std::vector<std::string>{"2.0.1"});
    CHECK(s.pending.empty());

    kw::install_pending(s, "2.0.2");
    d = kw::begin_start(s, 2);
    kw::mark_healthy(s, "2.0.2");
    CHECK(s.current == "2.0.2");
    CHECK(s.previous == "2.0.0");
    CHECK(kw::removable_versions(s, {"2.0.0", "2.0.1", "2.0.2"}) == std::vector<std::string>{"2.0.1"});

    const auto back = kw::InstallState::parse(s.to_json());
    CHECK(back.current == "2.0.2");
    CHECK(back.failed == s.failed);
}
