#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sb/error.hpp"
#include "sb/install_state.hpp"
#include "sb/minisign.hpp"
#include "sb/update.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path data_dir = SB_TEST_DATA_DIR;
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
sb::SemVer v(const char* s) { return *sb::SemVer::parse(s); }
}  // namespace

TEST_CASE("Reading the release manifest (format of make_release.py)") {
    const auto m = sb::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.1.json"));
    CHECK(m.product == "SoundBar");
    CHECK(m.version == v("2.0.1"));
    CHECK(m.channel == "stable");
    CHECK(m.driver_version == std::string("2.0.0.1"));
    CHECK(m.files.size() == 4);
    REQUIRE(m.deltas.size() == 1);
    CHECK(m.deltas[0].from == "2.0.0");
    CHECK(m.deltas[0].removed == std::vector<std::string>{"docs/old.txt"});
    CHECK_THROWS_AS(sb::ReleaseManifest::parse("{\"format\": 1, \"product\": \"Other\"}"), sb::Error);
}

TEST_CASE("Release manifest is signed") {
    const auto key = sb::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    const auto sig = sb::MinisignSignature::parse(read(data_dir / "release-manifest-2.0.1.json.minisig"));
    REQUIRE(key.has_value());
    REQUIRE(sig.has_value());
    CHECK(sb::minisign_verify_file(*key, *sig, data_dir / "release-manifest-2.0.1.json") == sb::VerifyStatus::ok);
}

TEST_CASE("Update plan: delta, full package, first install") {
    const auto m200 = sb::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.0.json"));
    const auto m201 = sb::ReleaseManifest::parse(read(data_dir / "release-manifest-2.0.1.json"));

    const auto delta = sb::plan_update(&m200, m201, v("2.0.0"));
    CHECK(delta.is_delta);
    CHECK(delta.package.name == "SoundBar-2.0.0-to-2.0.1-win-x64.zip");
    CHECK(delta.fetch == std::vector<std::string>{"bin/sbtool.exe", "docs/new.txt"});
    CHECK(delta.reuse == std::vector<std::string>{"sdk/include/soundbar/sb_module.h", "version.json"});
    CHECK(delta.removed == std::vector<std::string>{"docs/old.txt"});
    CHECK_FALSE(delta.driver_changed);

    auto tampered = m200;  // installed file differs → delta does not fit → full package
    for (auto& f : tampered.files)
        if (f.path == "version.json") f.sha256 = std::string(64, '0');
    const auto full = sb::plan_update(&tampered, m201, v("2.0.0"));
    CHECK_FALSE(full.is_delta);
    CHECK(full.package.name == "SoundBar-2.0.1-win-x64.zip");
    CHECK(full.fetch.size() == 4);
    CHECK(full.removed == std::vector<std::string>{"docs/old.txt"});

    const auto first = sb::plan_update(nullptr, m201, v("2.0.0"));
    CHECK_FALSE(first.is_delta);
    CHECK(first.driver_changed);

    CHECK_THROWS_AS(sb::plan_update(&m200, m201, v("2.0.0-alpha.0")), sb::Error);  // updater too old
}

TEST_CASE("GitHub releases: choice per channel") {
    const auto rel = sb::parse_github_releases(read(data_dir / "github-releases.json"));
    CHECK(rel.size() == 5);  // without draft, app release and catalog
    auto pick = sb::pick_update(rel, sb::Channel::stable, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.0.1");
    CHECK(pick->assets.at("release-manifest.json").find("/v2.0.1/") != std::string::npos);
    pick = sb::pick_update(rel, sb::Channel::beta, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.1.0-beta.1");
    pick = sb::pick_update(rel, sb::Channel::nightly, v("2.0.0"));
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.1.0-nightly.20261205");
    CHECK_FALSE(sb::pick_update(rel, sb::Channel::stable, v("2.0.1")).has_value());
    CHECK_FALSE(sb::pick_update(rel, sb::Channel::stable, v("2.0.0"), "2.0.1").has_value());
    pick = sb::pick_update(rel, sb::Channel::stable, v("1.0.0"), "2.0.1");  // v1.9.0 has no manifest
    REQUIRE(pick.has_value());
    CHECK(pick->tag == "v2.0.0");
    CHECK(sb::parse_channel("stable") == sb::Channel::stable);
    CHECK_FALSE(sb::parse_channel("whatever").has_value());
}

TEST_CASE("Rollback after two starts without a healthy report") {
    sb::InstallState s;
    s.current = "2.0.0";
    sb::install_pending(s, "2.0.1");
    auto d = sb::begin_start(s, 2);
    CHECK(d.version == "2.0.1");
    d = sb::begin_start(s, 2);
    CHECK(d.version == "2.0.1");
    d = sb::begin_start(s, 2);  // did not become healthy twice
    CHECK(d.rolled_back);
    CHECK(d.version == "2.0.0");
    CHECK(d.failed_version == "2.0.1");
    CHECK(s.failed == std::vector<std::string>{"2.0.1"});
    CHECK(s.pending.empty());

    sb::install_pending(s, "2.0.2");
    d = sb::begin_start(s, 2);
    sb::mark_healthy(s, "2.0.2");
    CHECK(s.current == "2.0.2");
    CHECK(s.previous == "2.0.0");
    CHECK(sb::removable_versions(s, {"2.0.0", "2.0.1", "2.0.2"}) == std::vector<std::string>{"2.0.1"});

    const auto back = sb::InstallState::parse(s.to_json());
    CHECK(back.current == "2.0.2");
    CHECK(back.failed == s.failed);
}
