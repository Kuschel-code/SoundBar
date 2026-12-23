#pragma once
// App Manager in the engine (docs/apps.md): signed catalog from GitHub, background installs through the
// AppHost, enable/disable/remove, bundled packages as an offline fallback, language folders of installed apps.

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/apphost.hpp"
#include "sb/catalog.hpp"
#include "sb/minisign.hpp"
#include "sb/platform.hpp"

namespace sb::engine {

struct AppManagerOptions {
    std::filesystem::path root;             // installed apps (%LOCALAPPDATA%\SoundBar\apps)
    std::filesystem::path bundled_dir;      // packages shipped with the installer (bundled-apps)
    std::string repo = "Kuschel-code/SoundBar";
    std::string host_version = "1.0.0";
    std::string release_pubkey;             // minisign public key (Base64 line)
    bool allow_prerelease = false;
};

class AppManager {
public:
    explicit AppManager(AppManagerOptions opt);
    ~AppManager();
    AppManager(const AppManager&) = delete;
    AppManager& operator=(const AppManager&) = delete;

    // Loads the install state and starts enabled apps. Nothing is installed on its own.
    std::vector<std::string> start();
    void stop();
    void supervise();  // call every few seconds

    // Downloads and verifies the catalog. Returns an error text or "".
    std::string refresh();
    nlohmann::json list();
    // Starts a background install/update (with dependencies). Returns an error text or "".
    std::string install(const std::string& id);
    std::string remove(const std::string& id, bool keep_settings);
    std::string enable(const std::string& id, bool enabled);
    bool running(const std::string& id);
    std::optional<std::string> ui_script(const std::string& id);

    std::vector<std::filesystem::path> language_dirs();
    // IDs of the installed and enabled apps (the interface shows the matching features).
    nlohmann::json installed_ids();

private:
    HostInfo host_info() const;
    void worker(std::string id);
    std::filesystem::path bundled_package(const std::string& id) const;

    AppManagerOptions opt_;
    std::unique_ptr<ModuleLoader> loader_;
    std::unique_ptr<ProcessLauncher> launcher_;
    std::unique_ptr<HttpClient> http_;
    std::unique_ptr<AppHost> host_;
    std::optional<Catalog> catalog_;
    std::string catalog_error_;
    std::mutex refresh_mutex_;
    std::mutex mutex_;
    std::set<std::string> busy_;
    std::vector<std::string> last_errors_;
    std::vector<std::thread> workers_;
    std::atomic<bool> stopping_{false};
};

}  // namespace sb::engine
