#include "sb/engine/app_manager.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iterator>

#include "sb/catalog_client.hpp"
#include "sb/error.hpp"
#include "sb/sha256.hpp"
#include "sb/utf8.hpp"

namespace sb::engine {
namespace fs = std::filesystem;

namespace {
const char* host_platform() {
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
    return "macos-arm64";
#elif defined(__APPLE__)
    return "macos-x64";
#elif defined(__linux__) && defined(__aarch64__)
    return "linux-arm64";
#elif defined(__linux__)
    return "linux-x64";
#else
    return "windows-x64";
#endif
}

double now_s() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// Official optional packages which may also be offered offline.
struct BundledApp { const char* id; const char* name; const char* category; };
constexpr std::array kBundledApps{
    BundledApp{"sb.language-pack", "Language Pack", "tools"},
    BundledApp{"sb.dj", "DJ Decks", "media"},
    BundledApp{"sb.soundboard", "Soundboard", "media"},
    BundledApp{"sb.ai-denoise", "Noise Filter", "voice"},
};

const BundledApp* bundled_app(const std::string& id) {
    const auto item = std::find_if(kBundledApps.begin(), kBundledApps.end(),
        [&id](const BundledApp& app) { return app.id == id; });
    return item != kBundledApps.end() ? &*item : nullptr;
}
std::optional<SemVer> bundled_version(const fs::path& path, const std::string& id) {
    if (path.extension() != ".sbapp") return std::nullopt;
    const std::string stem = path_to_utf8(path.stem());
    const std::string prefix = id + "-";
    return stem.starts_with(prefix) ? SemVer::parse(stem.substr(prefix.size())) : std::nullopt;
}
}  // namespace

AppManager::AppManager(AppManagerOptions opt) : opt_(std::move(opt)) {
    loader_ = make_native_module_loader();
    launcher_ = make_native_process_launcher();
    http_ = make_native_http_client();
    AppHost::Options ho;
    ho.root = opt_.root;
    ho.host_version = SemVer::parse(opt_.host_version).value_or(SemVer{});
    ho.platform = host_platform();
    host_ = std::make_unique<AppHost>(ho, *loader_, *launcher_);
}

AppManager::~AppManager() { stop(); }

HostInfo AppManager::host_info() const {
    HostInfo h;
    h.soundbar = SemVer::parse(opt_.host_version).value_or(SemVer{});
    h.platform = host_platform();
    h.allow_prerelease = opt_.allow_prerelease;
    return h;
}

std::vector<std::string> AppManager::start() {
    std::lock_guard<std::mutex> lk(mutex_);
    std::vector<std::string> problems;
    for (const auto& e : host_->load_state()) problems.push_back(e.app_id + ": " + e.message);
    // Nothing is installed behind the user's back: packages in bundled-apps/ are only an offline fallback for
    // an install the user asked for.
    for (const auto& e : host_->start_all(now_s())) problems.push_back(e.app_id + ": " + e.message);
    for (const auto& event : problems) if (!event.ends_with(": started")) last_errors_.push_back(event);
    return problems;
}

void AppManager::stop() {
    stopping_.store(true);
    std::vector<std::thread> workers;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        workers.swap(workers_);
    }
    for (auto& w : workers)
        if (w.joinable()) w.join();
    std::lock_guard<std::mutex> lk(mutex_);
    if (host_) host_->stop_all();
}

void AppManager::supervise() {
    std::lock_guard<std::mutex> lk(mutex_);
    for (const auto& e : host_->supervise(now_s())) last_errors_.push_back(e.app_id + ": " + e.message);
    if (last_errors_.size() > 20) last_errors_.erase(last_errors_.begin(), last_errors_.end() - 20);
}

std::string AppManager::refresh() {
    std::lock_guard<std::mutex> refresh_lock(refresh_mutex_);
    std::uint64_t seq;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        seq = host_->catalog_sequence();
    }
    try {
        if (!http_) throw Error("downloading apps is not available on this platform");
        const auto key = MinisignPublicKey::parse(opt_.release_pubkey);
        if (!key) throw Error("no release key built in – the catalog cannot be verified");
        CatalogClient client(*http_, *key, catalog_url_for(opt_.repo));
        Catalog c = client.fetch(seq);
        std::lock_guard<std::mutex> lk(mutex_);
        host_->set_catalog_sequence(c.sequence);
        catalog_ = std::move(c);
        catalog_error_.clear();
        return {};
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lk(mutex_);
        catalog_error_ = e.what();
        return catalog_error_;
    }
}

nlohmann::json AppManager::list() {
    std::lock_guard<std::mutex> lk(mutex_);
    const HostInfo hi = host_info();
    nlohmann::json apps = nlohmann::json::array();
    std::set<std::string> seen;
    auto add = [&](const std::string& id, const CatalogApp* ca) {
        nlohmann::json a = {{"id", id}};
        const auto inst = host_->installed().find(id);
        const CatalogVersion* best = ca != nullptr ? best_version(*ca, hi) : nullptr;
        const auto* bundled = bundled_app(id);
        const auto local_file = bundled ? bundled_package(id) : fs::path{};
        const auto local_version = bundled_version(local_file, id);
        const bool local = local_version && (!best || *local_version >= best->version);
        if (ca != nullptr) {
            a["name"] = ca->name;
            a["summary"] = ca->summary;
            a["category"] = ca->category;
            a["publisher"] = ca->publisher;
            a["preinstalled"] = ca->preinstalled;
            const CatalogVersion* newest = ca->versions.empty() ? nullptr : &ca->versions.front();
            if (best == nullptr && newest != nullptr) {
                a["needs"] = newest->requires_soundbar;
                a["latest"] = newest->version.str();
            }
        }
        if (local) {
            a["name"] = bundled->name;
            a["category"] = bundled->category;
            a["publisher"] = "SoundBar";
            a["latest"] = local_version->str();
            a["bundled"] = true;
            a.erase("needs");
            std::error_code ec;
            const auto size = fs::file_size(local_file, ec);
            if (!ec) a["size"] = size;
        } else if (best != nullptr) {
            a["latest"] = best->version.str();
            a["size"] = best->size;
            a["permissions"] = best->permissions;
            a["changelog"] = best->changelog;
        }
        if (inst != host_->installed().end()) {
            const InstalledApp& ia = inst->second;
            a["installed"] = ia.version.str();
            a["enabled"] = ia.enabled && host_->is_running(id);
            a["running"] = host_->is_running(id);
            if (!a.contains("name")) {
                a["name"] = ia.manifest.name;
                a["summary"] = ia.manifest.summary;
                a["category"] = ia.manifest.category;
                a["publisher"] = ia.manifest.publisher;
                a["permissions"] = ia.manifest.permissions;
            }
            const auto* latest = local ? &*local_version : best ? &best->version : nullptr;
            a["state"] = latest && *latest > ia.version ? "update" : "installed";
        } else {
            a["state"] = (local || best) ? "available" : "incompatible";
        }
        a["busy"] = busy_.count(id) != 0;
        apps.push_back(a);
        seen.insert(id);
    };
    if (catalog_)
        for (const auto& ca : catalog_->apps) add(ca.id, &ca);
    for (const auto& app : kBundledApps)
        if (seen.count(app.id) == 0 && !bundled_package(app.id).empty()) add(app.id, nullptr);
    for (const auto& [id, app] : host_->installed())
        if (seen.count(id) == 0) add(id, nullptr);
    nlohmann::json r = {{"ok", true}, {"apps", apps}, {"signed", catalog_.has_value()}, {"errors", last_errors_}};
    if (catalog_) {
        r["sequence"] = catalog_->sequence;
        r["generated"] = catalog_->generated;
    }
    if (!catalog_error_.empty()) r["catalog_error"] = catalog_error_;
    return r;
}

// Package of an app shipped with the installer (offline fallback), or empty.
fs::path AppManager::bundled_package(const std::string& id) const {
    std::error_code ec;
    if (opt_.bundled_dir.empty() || !fs::is_directory(opt_.bundled_dir, ec)) return {};
    fs::path selected;
    std::optional<SemVer> latest;
    for (auto i = fs::directory_iterator(opt_.bundled_dir, ec); !ec && i != fs::directory_iterator{}; i.increment(ec)) {
        const auto version = bundled_version(i->path(), id);
        if (version && (!latest || *version > *latest) && i->is_regular_file(ec)) {
            latest = version;
            selected = i->path();
        }
    }
    return selected;
}

std::string AppManager::install(const std::string& id) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (stopping_.load()) return "the App Manager is shutting down";
        if (busy_.count(id) != 0) return {};
        const std::string prefix = id + ": ";
        std::erase_if(last_errors_, [&](const auto& e) { return e.starts_with(prefix); });
        const auto* ca = catalog_ ? catalog_->find(id) : nullptr;
        const auto* best = ca ? best_version(*ca, host_info()) : nullptr;
        const fs::path file = (!catalog_ || bundled_app(id)) ? bundled_package(id) : fs::path{};
        const auto local = bundled_version(file, id);
        if (local && (!best || *local >= best->version)) {
            try {
                host_->install(file, "");
                for (const auto& e : host_->start_app(id, now_s()))
                    if (e.message != "started") return e.message;
            } catch (const std::exception& e) {
                return e.what();
            }
            return {};
        }
        if (!catalog_) return catalog_error_.empty() ? "the catalog has not been loaded" : catalog_error_;
        if (!ca) return "app not in the catalog: " + id;
        busy_.insert(id);
        try {
            workers_.emplace_back([this, id] { worker(id); });
        } catch (const std::exception& e) {
            busy_.erase(id);
            return e.what();
        }
    }
    return {};
}

void AppManager::worker(std::string id) {
    std::vector<InstallStep> plan;
    Catalog catalog;
    try {
        {
            std::lock_guard<std::mutex> lk(mutex_);
            catalog = *catalog_;
            std::set<std::string> installed;
            for (const auto& [iid, app] : host_->installed())
                if (iid != id) installed.insert(iid);
            plan = plan_install(catalog, id, host_info(), installed);
        }
        const auto key = MinisignPublicKey::parse(opt_.release_pubkey);
        CatalogClient client(*http_, *key, catalog_url_for(opt_.repo));
        for (const auto& step : plan) {
            if (stopping_.load()) break;
            const CatalogApp* app = catalog.find(step.id);
            const fs::path file = client.download(*app, *step.version, opt_.root / "downloads");
            std::lock_guard<std::mutex> lk(mutex_);
            std::error_code ec;
            try {
                host_->install(file, step.version->manifest_sha256);
                for (const auto& e : host_->start_app(step.id, now_s()))
                    if (e.message != "started") throw Error(e.app_id + ": " + e.message);
            } catch (...) {
                fs::remove(file, ec);
                throw;
            }
            fs::remove(file, ec);
        }
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lk(mutex_);
        last_errors_.push_back(id + ": " + e.what());
    }
    std::lock_guard<std::mutex> lk(mutex_);
    busy_.erase(id);
}

std::string AppManager::remove(const std::string& id, bool keep_settings) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (busy_.count(id)) return "app installation in progress: " + id;
    try {
        host_->remove(id, keep_settings);
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

std::string AppManager::enable(const std::string& id, bool enabled) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (busy_.count(id)) return "app installation in progress: " + id;
    try {
        host_->set_enabled(id, enabled);
        if (enabled)
            for (const auto& e : host_->start_app(id, now_s()))
                if (e.message != "started") return e.message;
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

bool AppManager::running(const std::string& id) {
    std::lock_guard<std::mutex> lk(mutex_);
    return host_->is_running(id);
}

std::optional<std::string> AppManager::ui_script(const std::string& id) {
    std::lock_guard<std::mutex> lk(mutex_);
    const auto installed = host_->installed().find(id);
    if (installed == host_->installed().end() || !host_->is_running(id)) return std::nullopt;
    const auto& app = installed->second;
    if (!app.manifest.ui_entry) return std::nullopt;
    const auto file = std::find_if(app.manifest.files.begin(), app.manifest.files.end(),
        [&](const FileEntry& f) { return f.path == *app.manifest.ui_entry; });
    if (file == app.manifest.files.end() || file->size > 262144) return std::nullopt;
    std::ifstream in(app.dir / path_from_utf8(file->path), std::ios::binary);
    if (!in) return std::nullopt;
    std::string script(static_cast<std::size_t>(file->size), '\0');
    if (!in.read(script.data(), static_cast<std::streamsize>(script.size())) ||
        in.peek() != std::char_traits<char>::eof() || sha256_hex(script) != file->sha256) return std::nullopt;
    return script;
}

nlohmann::json AppManager::installed_ids() {
    std::lock_guard<std::mutex> lk(mutex_);
    nlohmann::json ids = nlohmann::json::array();
    for (const auto& [id, app] : host_->installed())
        if (app.enabled && host_->is_running(id)) ids.push_back(id);
    return ids;
}

std::vector<fs::path> AppManager::language_dirs() {
    std::lock_guard<std::mutex> lk(mutex_);
    return host_->language_dirs();
}

}  // namespace sb::engine
