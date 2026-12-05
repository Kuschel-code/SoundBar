#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

#include "sb/catalog.hpp"
#include "sb/catalog_client.hpp"
#include "sb/error.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path data_dir = SB_TEST_DATA_DIR;
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
sb::SemVer v(const char* s) { return *sb::SemVer::parse(s); }
sb::MinisignPublicKey test_key() { return *sb::MinisignPublicKey::parse(read(data_dir / "test.pub")); }

sb::HostInfo host(const char* version, bool beta = false) {
    sb::HostInfo h;
    h.soundbar = v(version);
    h.allow_prerelease = beta;
    return h;
}

// Returns fixed answers instead of using the network.
class FakeHttp : public sb::HttpClient {
public:
    std::map<std::string, std::string> pages;
    std::map<std::string, std::string> files;
    sb::HttpResponse get(const std::string& url) override {
        const auto it = pages.find(url);
        if (it == pages.end()) return {404, "", ""};
        return {200, it->second, ""};
    }
    bool download(const std::string& url, const fs::path& to, std::string& error) override {
        const auto it = files.find(url);
        if (it == files.end()) {
            error = "HTTP 404";
            return false;
        }
        std::ofstream out(to, std::ios::binary);
        out << it->second;
        return true;
    }
};
}  // namespace

TEST_CASE("Catalog: signature and sequence") {
    const std::string json = read(data_dir / "catalog.json");
    const std::string sig = read(data_dir / "catalog.json.minisig");
    const auto c = sb::load_verified_catalog(json, sig, test_key(), 5);
    CHECK(c.sequence == 7);
    CHECK(c.apps.size() == 5);
    CHECK_NOTHROW(sb::load_verified_catalog(json, sig, test_key(), 7));
    CHECK_THROWS_AS(sb::load_verified_catalog(json, sig, test_key(), 8), sb::Error);  // older than known
    CHECK_THROWS_AS(sb::load_verified_catalog(json + " ", sig, test_key(), 0), sb::Error);  // modified
    CHECK_THROWS_AS(sb::load_verified_catalog(json, read(data_dir / "catalog-badseq.json.minisig"), test_key(), 0),
                    sb::Error);  // signed sequence does not match
}

TEST_CASE("Catalog: choose a matching version") {
    const auto c = sb::Catalog::parse(read(data_dir / "catalog.json"));
    const sb::CatalogApp* sb = c.find("sb.soundboard");
    REQUIRE(sb != nullptr);
    CHECK(sb->versions.front().version == v("1.1.0-beta.1"));  // newest first
    const auto* stable = sb::best_version(*sb, host("2.0.0"));
    REQUIRE(stable != nullptr);
    CHECK(stable->version == v("1.0.0"));
    const auto* beta = sb::best_version(*sb, host("2.0.0", true));
    REQUIRE(beta != nullptr);
    CHECK(beta->version == v("1.1.0-beta.1"));
    const auto* old = sb::best_version(*sb, host("1.5.0"));
    REQUIRE(old != nullptr);
    CHECK(old->version == v("0.9.0"));

    const sb::CatalogApp* vst = c.find("sb.vst3-host");
    REQUIRE(vst != nullptr);
    CHECK(sb::best_version(*vst, host("2.0.0")) == nullptr);
    CHECK(sb::check_compat(vst->versions.front(), host("2.0.0")) == sb::Compat::soundbar_version);
    CHECK(sb::best_version(*vst, host("2.2.0-beta.1")) != nullptr);  // a host pre-release counts with its number
    CHECK(sb::best_version(*vst, host("2.1.0-beta.1")) == nullptr);  // 2.1.0-beta.1 comes before 2.1.0
    sb::HostInfo abi2 = host("2.1.0");
    abi2.module_abi = 2;
    CHECK(sb::check_compat(vst->versions.front(), abi2) == sb::Compat::module_abi);
}

TEST_CASE("Catalog: install plan with dependencies") {
    const auto c = sb::Catalog::parse(read(data_dir / "catalog.json"));
    auto steps = sb::plan_install(c, "sb.soundboard", host("2.0.0"), {});
    REQUIRE(steps.size() == 2);
    CHECK(steps[0].id == "sb.macro-buttons");
    CHECK(steps[0].dependency);
    CHECK(steps[1].id == "sb.soundboard");
    CHECK_FALSE(steps[1].dependency);
    steps = sb::plan_install(c, "sb.soundboard", host("2.0.0"), {"sb.macro-buttons"});
    REQUIRE(steps.size() == 1);
    CHECK_THROWS_AS(sb::plan_install(c, "sb.cycle-a", host("2.0.0"), {}), sb::Error);
    CHECK_THROWS_AS(sb::plan_install(c, "sb.does-not-exist", host("2.0.0"), {}), sb::Error);
    CHECK_THROWS_AS(sb::plan_install(c, "sb.vst3-host", host("2.0.0"), {}), sb::Error);
}

TEST_CASE("Catalog client: download, verify, fetch a package") {
    FakeHttp http;
    const std::string url = sb::catalog_url_for("Kuschel-code/SoundBar");
    CHECK(url == "https://github.com/Kuschel-code/SoundBar/releases/download/catalog/catalog.json");
    http.pages[url] = read(data_dir / "catalog.json");
    http.pages[url + ".minisig"] = read(data_dir / "catalog.json.minisig");
    sb::CatalogClient client(http, test_key(), url);
    const auto c = client.fetch(0);
    const sb::CatalogApp* sb = c.find("sb.soundboard");
    REQUIRE(sb != nullptr);
    const auto* ver = sb::best_version(*sb, host("2.0.0"));
    REQUIRE(ver != nullptr);

    const fs::path dir = fs::temp_directory_path() / "sb-test-download";
    fs::remove_all(dir);
    http.files[ver->url] = "sb.soundboard 1.0.0";  // content matches size and SHA-256 in the catalog
    const fs::path file = client.download(*sb, *ver, dir);
    CHECK(fs::exists(file));
    CHECK(file.filename().string() == "sb.soundboard-1.0.0.sbapp");

    http.files[ver->url] = "sb.soundboard 1.0.X";  // same size, different content
    CHECK_THROWS_AS(client.download(*sb, *ver, dir), sb::Error);
    CHECK_FALSE(fs::exists(file));
    fs::remove_all(dir);

    http.pages[url + ".minisig"] = read(data_dir / "hello.txt.minisig");  // wrong signature
    CHECK_THROWS_AS(client.fetch(0), sb::Error);
}
