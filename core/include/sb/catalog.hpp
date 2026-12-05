#pragma once
// App catalog (catalog.json from tools/release/make_catalog.py): read, verify signature and sequence,
// choose a matching version, plan the install order with dependencies. docs/apps.md 5–7.

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "sb/minisign.hpp"
#include "sb/semver.hpp"

namespace sb {

struct CatalogVersion {
    SemVer version;
    bool prerelease = false;
    std::string requires_soundbar;  // SemVer range
    int module_abi = 0;              // 0 = no audio module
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
    std::vector<CatalogVersion> versions;  // newest first
};

struct Catalog {
    std::uint64_t sequence = 0;
    std::string source;
    std::string generated;
    std::vector<CatalogApp> apps;

    static Catalog parse(std::string_view json);  // throws sb::Error
    const CatalogApp* find(std::string_view id) const;
};

struct HostInfo {
    SemVer soundbar;
    int module_abi = 1;
    int control_protocol = 1;
    std::string platform = "windows-x64";
    bool allow_prerelease = false;  // beta/nightly channel
};

enum class Compat { ok, soundbar_version, module_abi, control_protocol, platform };
Compat check_compat(const CatalogVersion& v, const HostInfo& host);
const char* describe(Compat c);

// Newest compatible version; pre-releases only with allow_prerelease. nullptr = none.
const CatalogVersion* best_version(const CatalogApp& app, const HostInfo& host);

struct InstallStep {
    std::string id;
    const CatalogVersion* version = nullptr;
    bool dependency = false;  // installed only because of a dependency
};

// Order: dependencies first; already installed apps are skipped.
// Throws on an unknown app, a missing compatible version or a dependency cycle.
std::vector<InstallStep> plan_install(const Catalog& catalog, const std::string& id, const HostInfo& host,
                                      const std::set<std::string>& installed);

// Verifies the signature (prehashed, our own key), the comment "sequence=N" and that the sequence
// is not lower than the last one seen (protection against old catalogs). Throws sb::Error.
Catalog load_verified_catalog(std::string_view json, std::string_view minisig, const MinisignPublicKey& key,
                              std::uint64_t last_sequence);

}  // namespace sb
