#pragma once
// AppHost: manages installed apps, loads audio modules, starts and supervises services.
// Runs in the engine (user session, no admin rights). docs/apps.md 6–8.
//
// Layout:  <root>/<app-id>/<version>/…        unpacked, verified app
//          <root>/apps-state.json              installed versions, on/off, catalog sequence
//          <root>/settings/<app-id>.json       settings (kept on removal if the user wants)

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <soundbar/sb_module.h>

#include "sb/app_package.hpp"
#include "sb/platform.hpp"
#include "sb/semver.hpp"

namespace sb {

struct InstalledApp {
    std::string id;
    SemVer version;
    bool enabled = true;
    std::filesystem::path dir;
    AppManifest manifest;
};

struct NodeTypeRef {
    std::string app_id;
    std::string id;  // within the app
    std::string name;
    std::uint32_t slot = 0;
    std::string params_scope;
    const sb_node_type* type = nullptr;  // valid while the app is loaded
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
        int module_abi = SB_MODULE_ABI;
        int control_protocol = 1;
        std::string platform = "windows-x64";
        std::string pipe_name = "\\\\.\\pipe\\soundbar";
        double crash_window_s = 60.0;  // second crash within this window → app off
        int max_crashes = 2;
        int keep_versions = 2;         // version folders kept per app (rollback)
    };

    AppHost(Options options, ModuleLoader& loader, ProcessLauncher& launcher);
    ~AppHost();
    AppHost(const AppHost&) = delete;
    AppHost& operator=(const AppHost&) = delete;

    // Load/save state; problems while loading (missing folders, broken files) become events.
    std::vector<AppEvent> load_state();
    void save_state() const;
    const std::map<std::string, InstalledApp>& installed() const { return apps_; }
    std::uint64_t catalog_sequence() const { return catalog_sequence_; }
    void set_catalog_sequence(std::uint64_t s);

    // Install or update a package (verified beforehand: package SHA-256 by the catalog client).
    // A running app is stopped first; call start_app() afterwards.
    const InstalledApp& install(const std::filesystem::path& package, const std::string& expected_manifest_sha256);
    void remove(const std::string& id, bool keep_settings);
    void set_enabled(const std::string& id, bool enabled);

    // Compatibility of a manifest with this host; nullopt = fits.
    std::optional<std::string> incompatibility(const AppManifest& m) const;

    // Runtime
    std::vector<AppEvent> start_all(double now);
    std::vector<AppEvent> start_app(const std::string& id, double now);
    std::vector<AppEvent> supervise(double now);  // call regularly (e.g. every second)
    void stop_app(const std::string& id);
    void stop_all();
    bool is_running(const std::string& id) const;
    std::vector<NodeTypeRef> node_types() const;
    std::string token_for(const std::string& id) const;  // app token for the control protocol

    // Language folders of installed, enabled apps with a lang component (e.g. sb.language-pack),
    // in app ID order. Feed them to Translations::load_language_dir().
    std::vector<std::filesystem::path> language_dirs() const;

private:
    struct Running {
        std::unique_ptr<LoadedModule> module;
        const sb_module_info* info = nullptr;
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

}  // namespace sb
