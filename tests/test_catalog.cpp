#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

#include "kw/catalog.hpp"
#include "kw/catalog_client.hpp"
#include "kw/error.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path data_dir = KW_TEST_DATA_DIR;
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
kw::SemVer v(const char* s) { return *kw::SemVer::parse(s); }
kw::MinisignPublicKey test_key() { return *kw::MinisignPublicKey::parse(read(data_dir / "test.pub")); }

kw::HostInfo host(const char* version, bool beta = false) {
    kw::HostInfo h;
    h.klangwerk = v(version);
    h.allow_prerelease = beta;
    return h;
}

// Liefert feste Antworten statt Netzwerk.
class FakeHttp : public kw::HttpClient {
public:
    std::map<std::string, std::string> pages;
    std::map<std::string, std::string> files;
    kw::HttpResponse get(const std::string& url) override {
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

TEST_CASE("Katalog: Signatur und Sequenz") {
    const std::string json = read(data_dir / "catalog.json");
    const std::string sig = read(data_dir / "catalog.json.minisig");
    const auto c = kw::load_verified_catalog(json, sig, test_key(), 5);
    CHECK(c.sequence == 7);
    CHECK(c.apps.size() == 5);
    CHECK_NOTHROW(kw::load_verified_catalog(json, sig, test_key(), 7));
    CHECK_THROWS_AS(kw::load_verified_catalog(json, sig, test_key(), 8), kw::Error);  // älter als bekannt
    CHECK_THROWS_AS(kw::load_verified_catalog(json + " ", sig, test_key(), 0), kw::Error);  // verändert
    CHECK_THROWS_AS(kw::load_verified_catalog(json, read(data_dir / "catalog-badseq.json.minisig"), test_key(), 0),
                    kw::Error);  // signierte Sequenz passt nicht
}

TEST_CASE("Katalog: passende Version wählen") {
    const auto c = kw::Catalog::parse(read(data_dir / "catalog.json"));
    const kw::CatalogApp* sb = c.find("kw.soundboard");
    REQUIRE(sb != nullptr);
    CHECK(sb->versions.front().version == v("1.1.0-beta.1"));  // neueste zuerst
    const auto* stable = kw::best_version(*sb, host("2.0.0"));
    REQUIRE(stable != nullptr);
    CHECK(stable->version == v("1.0.0"));
    const auto* beta = kw::best_version(*sb, host("2.0.0", true));
    REQUIRE(beta != nullptr);
    CHECK(beta->version == v("1.1.0-beta.1"));
    const auto* old = kw::best_version(*sb, host("1.5.0"));
    REQUIRE(old != nullptr);
    CHECK(old->version == v("0.9.0"));

    const kw::CatalogApp* vst = c.find("kw.vst3-host");
    REQUIRE(vst != nullptr);
    CHECK(kw::best_version(*vst, host("2.0.0")) == nullptr);
    CHECK(kw::check_compat(vst->versions.front(), host("2.0.0")) == kw::Compat::klangwerk_version);
    CHECK(kw::best_version(*vst, host("2.2.0-beta.1")) != nullptr);  // Vorabversion des Hosts zählt mit Nummer
    CHECK(kw::best_version(*vst, host("2.1.0-beta.1")) == nullptr);  // 2.1.0-beta.1 liegt vor 2.1.0
    kw::HostInfo abi2 = host("2.1.0");
    abi2.module_abi = 2;
    CHECK(kw::check_compat(vst->versions.front(), abi2) == kw::Compat::module_abi);
}

TEST_CASE("Katalog: Installationsplan mit Abhängigkeiten") {
    const auto c = kw::Catalog::parse(read(data_dir / "catalog.json"));
    auto steps = kw::plan_install(c, "kw.soundboard", host("2.0.0"), {});
    REQUIRE(steps.size() == 2);
    CHECK(steps[0].id == "kw.macro-buttons");
    CHECK(steps[0].dependency);
    CHECK(steps[1].id == "kw.soundboard");
    CHECK_FALSE(steps[1].dependency);
    steps = kw::plan_install(c, "kw.soundboard", host("2.0.0"), {"kw.macro-buttons"});
    REQUIRE(steps.size() == 1);
    CHECK_THROWS_AS(kw::plan_install(c, "kw.kreis-a", host("2.0.0"), {}), kw::Error);
    CHECK_THROWS_AS(kw::plan_install(c, "kw.gibtsnicht", host("2.0.0"), {}), kw::Error);
    CHECK_THROWS_AS(kw::plan_install(c, "kw.vst3-host", host("2.0.0"), {}), kw::Error);
}

TEST_CASE("Katalog-Client: laden, prüfen, Paket herunterladen") {
    FakeHttp http;
    const std::string url = kw::catalog_url_for("Kuschel-code/KlangWerk");
    CHECK(url == "https://github.com/Kuschel-code/KlangWerk/releases/download/catalog/catalog.json");
    http.pages[url] = read(data_dir / "catalog.json");
    http.pages[url + ".minisig"] = read(data_dir / "catalog.json.minisig");
    kw::CatalogClient client(http, test_key(), url);
    const auto c = client.fetch(0);
    const kw::CatalogApp* sb = c.find("kw.soundboard");
    REQUIRE(sb != nullptr);
    const auto* ver = kw::best_version(*sb, host("2.0.0"));
    REQUIRE(ver != nullptr);

    const fs::path dir = fs::temp_directory_path() / "kw-test-download";
    fs::remove_all(dir);
    http.files[ver->url] = "kw.soundboard 1.0.0";  // Inhalt passt zu Größe und SHA-256 im Katalog
    const fs::path file = client.download(*sb, *ver, dir);
    CHECK(fs::exists(file));
    CHECK(file.filename().string() == "kw.soundboard-1.0.0.kwapp");

    http.files[ver->url] = "kw.soundboard 1.0.X";  // gleiche Größe, anderer Inhalt
    CHECK_THROWS_AS(client.download(*sb, *ver, dir), kw::Error);
    CHECK_FALSE(fs::exists(file));
    fs::remove_all(dir);

    http.pages[url + ".minisig"] = read(data_dir / "hello.txt.minisig");  // falsche Signatur
    CHECK_THROWS_AS(client.fetch(0), kw::Error);
}
