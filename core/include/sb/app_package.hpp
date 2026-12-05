#pragma once
// App packages (.sbapp = ZIP with soundbar-app.json, tools/release/make_app_package.py):
// read the manifest, unpack safely, verify every file against size and SHA-256. docs/apps.md 3–4.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sb/semver.hpp"
#include "sb/update.hpp"

namespace sb {

inline constexpr const char* kAppManifestName = "soundbar-app.json";

struct AppManifest {
    std::string id, name, publisher, category, summary;
    SemVer version;
    std::string requires_soundbar;
    int module_abi = 0;
    int control_protocol = 0;
    std::string platform;
    std::vector<std::string> depends, permissions, features;
    std::optional<std::string> engine_module;  // components.engine.module
    std::optional<std::string> service_exe;    // components.service.exe
    std::optional<std::string> ui_entry;       // components.ui.entry
    std::optional<std::string> lang_dir;       // components.lang.dir (language data, e.g. the language pack)
    std::vector<FileEntry> files;

    static AppManifest parse(std::string_view json);  // throws sb::Error
};

// Relative path without "..", drive, backslash or leading slash.
bool safe_relative_path(std::string_view path);

// Verifies installed files against the manifest; returns the problems (empty = all fine).
std::vector<std::string> verify_app_files(const AppManifest& manifest, const std::filesystem::path& dir);

// Unpacks a package to dest (must not exist yet). Verifies: SHA-256 of the manifest against the
// catalog (if given), safe paths, every file in the manifest with size and SHA-256, no
// extra files. Nothing is left behind on errors. Throws sb::Error.
AppManifest extract_sbapp(const std::filesystem::path& package, const std::filesystem::path& dest,
                          const std::string& expected_manifest_sha256);

}  // namespace sb
