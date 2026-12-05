#pragma once
// KlangWerk-Updates: Release-Manifest (tools/release/make_release.py), Update-Plan mit Delta,
// Auswahl der passenden Version aus den GitHub-Releases je Kanal.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kw/semver.hpp"

namespace kw {

struct FileEntry {
    std::string path;  // relativ, mit "/"
    std::uint64_t size = 0;
    std::string sha256;
};

struct PackageRef {
    std::string name;
    std::uint64_t size = 0;
    std::string sha256;
};

struct DeltaRef : PackageRef {
    std::string from;                  // Version, für die das Delta gilt
    std::vector<std::string> files;    // im Delta enthalten (geändert oder neu)
    std::vector<std::string> removed;  // in der neuen Version entfernt
};

struct ReleaseManifest {
    std::string product;
    SemVer version;
    std::string channel;
    std::string platform;
    SemVer min_updater;
    std::optional<std::string> driver_version;
    std::vector<FileEntry> files;
    PackageRef full;
    std::vector<DeltaRef> deltas;

    static ReleaseManifest parse(std::string_view json);  // wirft kw::Error
    const FileEntry* file(std::string_view path) const;
};

struct UpdatePlan {
    SemVer from;  // 0.0.0 bei Erstinstallation
    SemVer to;
    PackageRef package;               // was geladen wird (Delta oder Vollpaket)
    bool is_delta = false;
    std::vector<std::string> reuse;   // unverändert aus der installierten Version übernehmen
    std::vector<std::string> fetch;   // aus dem Paket
    std::vector<std::string> removed;
    std::uint64_t download_bytes = 0;
    bool driver_changed = false;      // Helfer-Dienst muss den Treiber aktualisieren
};

// installed = nullptr: Erstinstallation. Wirft, wenn der Updater zu alt ist oder die Plattform nicht passt.
UpdatePlan plan_update(const ReleaseManifest* installed, const ReleaseManifest& target, const SemVer& updater_version);

enum class Channel { stable, beta, nightly };
std::optional<Channel> parse_channel(std::string_view text);  // "stable"/"stabil", "beta", "nightly"

struct ReleaseRef {
    SemVer version;
    std::string tag;
    bool prerelease = false;
    std::map<std::string, std::string> assets;  // Dateiname → Download-URL
};

// Antwort von GET /repos/{owner}/{repo}/releases; nur Tags v<SemVer>, keine Entwürfe.
std::vector<ReleaseRef> parse_github_releases(std::string_view json);
// Neueste Version über current im Kanal; übersprungene Version wird ausgelassen.
std::optional<ReleaseRef> pick_update(const std::vector<ReleaseRef>& releases, Channel channel, const SemVer& current,
                                      const std::string& skipped = {});

}  // namespace kw
