#pragma once
// AppHost: installierte Apps verwalten, Audio-Module laden, Dienste starten und überwachen.
// Läuft in der Engine (Benutzersitzung, ohne Admin-Rechte). docs/apps.md 6–8.
//
// Ablage:  <root>/<app-id>/<version>/…        entpackte, geprüfte App
//          <root>/apps-state.json              installierte Versionen, an/aus, Katalog-Sequenz
//          <root>/settings/<app-id>.json       Einstellungen (bleiben beim Entfernen auf Wunsch)

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <klangwerk/kw_module.h>

#include "kw/app_package.hpp"
#include "kw/platform.hpp"
#include "kw/semver.hpp"

namespace kw {

struct InstalledApp {
    std::string id;
    SemVer version;
    bool enabled = true;
    std::filesystem::path dir;
    AppManifest manifest;
};

struct NodeTypeRef {
    std::string app_id;
    std::string id;  // innerhalb der App
    std::string name;
    std::uint32_t slot = 0;
    std::string params_scope;
    const kw_node_type* type = nullptr;  // gültig, solange die App geladen ist
};

struct AppEvent {
    std::string app_id;
    std::string message;
};

class AppHost {
public:
    struct Options {
        std::filesystem::path root;
        SemVer host_version;
        int module_abi = KW_MODULE_ABI;
        int control_protocol = 1;
        std::string platform = "windows-x64";
        std::string pipe_name = "\\\\.\\pipe\\klangwerk";
        double crash_window_s = 60.0;  // zweiter Absturz in diesem Fenster → App aus
        int max_crashes = 2;
        int keep_versions = 2;         // so viele Versionsordner je App behalten (Rollback)
    };

    AppHost(Options options, ModuleLoader& loader, ProcessLauncher& launcher);
    ~AppHost();
    AppHost(const AppHost&) = delete;
    AppHost& operator=(const AppHost&) = delete;

    // Zustand laden/speichern; Probleme beim Laden (fehlende Ordner, kaputte Dateien) als Ereignisse.
    std::vector<AppEvent> load_state();
    void save_state() const;
    const std::map<std::string, InstalledApp>& installed() const { return apps_; }
    std::uint64_t catalog_sequence() const { return catalog_sequence_; }
    void set_catalog_sequence(std::uint64_t s);

    // Paket installieren oder aktualisieren (vorher geprüft: Paket-SHA-256 durch den Katalog-Client).
    // Läuft die App, wird sie vorher angehalten; danach start_app() aufrufen.
    const InstalledApp& install(const std::filesystem::path& package, const std::string& expected_manifest_sha256);
    void remove(const std::string& id, bool keep_settings);
    void set_enabled(const std::string& id, bool enabled);

    // Kompatibilität eines Manifests mit diesem Host; nullopt = passt.
    std::optional<std::string> incompatibility(const AppManifest& m) const;

    // Laufzeit
    std::vector<AppEvent> start_all(double now);
    std::vector<AppEvent> start_app(const std::string& id, double now);
    std::vector<AppEvent> supervise(double now);  // regelmäßig aufrufen (z. B. jede Sekunde)
    void stop_app(const std::string& id);
    void stop_all();
    bool is_running(const std::string& id) const;
    std::vector<NodeTypeRef> node_types() const;
    std::string token_for(const std::string& id) const;  // App-Token für das Steuerprotokoll

private:
    struct Running {
        std::unique_ptr<LoadedModule> module;
        const kw_module_info* info = nullptr;
        std::unique_ptr<Process> service;
        std::vector<double> crashes;
        std::string token;
    };

    std::optional<std::string> load_module(const InstalledApp& app, Running& run);
    std::optional<std::string> start_service(const InstalledApp& app, Running& run);
    void prune_versions(const std::string& id);
    std::filesystem::path state_file() const { return opt_.root / "apps-state.json"; }

    Options opt_;
    ModuleLoader& loader_;
    ProcessLauncher& launcher_;
    std::map<std::string, InstalledApp> apps_;
    std::map<std::string, Running> running_;
    std::uint64_t catalog_sequence_ = 0;
};

}  // namespace kw
