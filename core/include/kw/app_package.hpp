#pragma once
// App-Pakete (.kwapp = ZIP mit klangwerk-app.json, tools/release/make_app_package.py):
// Manifest lesen, sicher entpacken, jede Datei gegen Größe und SHA-256 prüfen. docs/apps.md 3–4.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kw/semver.hpp"
#include "kw/update.hpp"

namespace kw {

inline constexpr const char* kAppManifestName = "klangwerk-app.json";

struct AppManifest {
    std::string id, name, publisher, category, summary;
    SemVer version;
    std::string requires_klangwerk;
    int module_abi = 0;
    int control_protocol = 0;
    std::string platform;
    std::vector<std::string> depends, permissions, features;
    std::optional<std::string> engine_module;  // components.engine.module
    std::optional<std::string> service_exe;    // components.service.exe
    std::optional<std::string> ui_entry;       // components.ui.entry
    std::vector<FileEntry> files;

    static AppManifest parse(std::string_view json);  // wirft kw::Error
};

// Relativer Pfad ohne "..", Laufwerk, Backslash oder führenden Schrägstrich.
bool safe_relative_path(std::string_view path);

// Prüft installierte Dateien gegen das Manifest; liefert die Probleme (leer = alles in Ordnung).
std::vector<std::string> verify_app_files(const AppManifest& manifest, const std::filesystem::path& dir);

// Entpackt ein Paket nach dest (darf noch nicht existieren). Prüft: SHA-256 des Manifests gegen den
// Katalog (wenn angegeben), sichere Pfade, jede Datei im Manifest mit Größe und SHA-256, keine
// zusätzlichen Dateien. Bei Fehlern bleibt nichts zurück. Wirft kw::Error.
AppManifest extract_kwapp(const std::filesystem::path& package, const std::filesystem::path& dest,
                          const std::string& expected_manifest_sha256);

}  // namespace kw
