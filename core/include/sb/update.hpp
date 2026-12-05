#pragma once
// SoundBar updates: release manifest (tools/release/make_release.py), update plan with delta,
// choosing the matching version from the GitHub releases per channel.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sb/semver.hpp"

namespace sb {

struct FileEntry {
    std::string path;  // relative, with "/"
    std::uint64_t size = 0;
    std::string sha256;
};

struct PackageRef {
    std::string name;
    std::uint64_t size = 0;
    std::string sha256;
};

struct DeltaRef : PackageRef {
    std::string from;                  // version the delta applies to
    std::vector<std::string> files;    // contained in the delta (changed or new)
    std::vector<std::string> removed;  // removed in the new version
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

    static ReleaseManifest parse(std::string_view json);  // throws sb::Error
    const FileEntry* file(std::string_view path) const;
};

struct UpdatePlan {
    SemVer from;  // 0.0.0 on first install
    SemVer to;
    PackageRef package;               // what is downloaded (delta or full package)
    bool is_delta = false;
    std::vector<std::string> reuse;   // taken unchanged from the installed version
    std::vector<std::string> fetch;   // from the package
    std::vector<std::string> removed;
    std::uint64_t download_bytes = 0;
    bool driver_changed = false;      // the helper service must update the driver
};

// installed = nullptr: first install. Throws if the updater is too old or the platform does not match.
UpdatePlan plan_update(const ReleaseManifest* installed, const ReleaseManifest& target, const SemVer& updater_version);

enum class Channel { stable, beta, nightly };
std::optional<Channel> parse_channel(std::string_view text);  // "stable", "beta", "nightly"

struct ReleaseRef {
    SemVer version;
    std::string tag;
    bool prerelease = false;
    std::map<std::string, std::string> assets;  // file name → download URL
};

// Response of GET /repos/{owner}/{repo}/releases; only tags v<SemVer>, no drafts.
std::vector<ReleaseRef> parse_github_releases(std::string_view json);
// Newest version above current in the channel; a skipped version is left out.
std::optional<ReleaseRef> pick_update(const std::vector<ReleaseRef>& releases, Channel channel, const SemVer& current,
                                      const std::string& skipped = {});

}  // namespace sb
