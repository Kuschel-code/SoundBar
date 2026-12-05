#pragma once
// App-Katalog (catalog.json aus tools/release/make_catalog.py): lesen, Signatur und Sequenz prüfen,
// passende Version wählen, Installationsreihenfolge mit Abhängigkeiten planen. docs/apps.md 5–7.

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "kw/minisign.hpp"
#include "kw/semver.hpp"

namespace kw {

struct CatalogVersion {
    SemVer version;
    bool prerelease = false;
    std::string requires_klangwerk;  // SemVer-Bereich
    int module_abi = 0;              // 0 = kein Audio-Modul
    int control_protocol = 0;
    std::string platform;
    std::vector<std::string> depends;
    std::vector<std::string> permissions;
    std::string url;
    std::uint64_t size = 0;
    std::string sha256;
    std::string manifest_sha256;
    std::string changelog;
};

struct CatalogApp {
    std::string id, name, summary, category, publisher, icon_url;
    bool preinstalled = false;
    std::vector<CatalogVersion> versions;  // neueste zuerst
};

struct Catalog {
    std::uint64_t sequence = 0;
    std::string source;
    std::string generated;
    std::vector<CatalogApp> apps;

    static Catalog parse(std::string_view json);  // wirft kw::Error
    const CatalogApp* find(std::string_view id) const;
};

struct HostInfo {
    SemVer klangwerk;
    int module_abi = 1;
    int control_protocol = 1;
    std::string platform = "windows-x64";
    bool allow_prerelease = false;  // Beta-/Nightly-Kanal
};

enum class Compat { ok, klangwerk_version, module_abi, control_protocol, platform };
Compat check_compat(const CatalogVersion& v, const HostInfo& host);
const char* describe(Compat c);

// Neueste kompatible Version; Vorabversionen nur mit allow_prerelease. nullptr = keine.
const CatalogVersion* best_version(const CatalogApp& app, const HostInfo& host);

struct InstallStep {
    std::string id;
    const CatalogVersion* version = nullptr;
    bool dependency = false;  // wird nur wegen einer Abhängigkeit installiert
};

// Reihenfolge: Abhängigkeiten zuerst; bereits installierte werden übersprungen.
// Wirft bei unbekannter App, fehlender kompatibler Version oder Abhängigkeitskreis.
std::vector<InstallStep> plan_install(const Catalog& catalog, const std::string& id, const HostInfo& host,
                                      const std::set<std::string>& installed);

// Prüft Signatur (prehashed, eigener Schlüssel), den Kommentar "sequence=N" und dass die Sequenz
// nicht kleiner ist als die zuletzt gesehene (Schutz gegen alte Kataloge). Wirft kw::Error.
Catalog load_verified_catalog(std::string_view json, std::string_view minisig, const MinisignPublicKey& key,
                              std::uint64_t last_sequence);

}  // namespace kw
