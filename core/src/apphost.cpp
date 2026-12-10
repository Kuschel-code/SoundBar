#include "sb/apphost.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "sb/error.hpp"
#include "sb/sha256.hpp"
#include "sb/utf8.hpp"

namespace sb {
namespace fs = std::filesystem;
namespace {

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw Error("file not readable: " + path_to_utf8(p));
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_text_atomic(const fs::path& p, const std::string& text) {
    const fs::path tmp = p.parent_path() / (p.filename().string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) throw Error("writing failed: " + path_to_utf8(tmp));
    }
    fs::rename(tmp, p);
}

std::string random_hex(std::size_t bytes) {
    std::vector<std::uint8_t> b(bytes);
    if (!secure_random(b.data(), b.size())) throw Error("system random source not available");
    return to_hex(b.data(), b.size());
}

bool valid_app_id(const std::string& id) {
    if (id.empty() || id.find('.') == std::string::npos || id.find("..") != std::string::npos) return false;
    if (id.front() == '.' || id.front() == '-' || id.back() == '.' || id.back() == '-') return false;
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
    });
}

}  // namespace

AppHost::AppHost(Options options, ModuleLoader& loader, ProcessLauncher& launcher)
    : opt_(std::move(options)), loader_(loader), launcher_(launcher) {}

AppHost::~AppHost() { stop_all(); }

std::vector<AppEvent> AppHost::load_state() {
    apps_.clear();
    std::vector<AppEvent> events;
    std::error_code ec;
    if (!fs::exists(state_file(), ec)) return events;
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(read_text(state_file()));
    } catch (const std::exception& e) {
        events.push_back({"", std::string("apps-state.json unreadable: ") + e.what()});
        return events;
    }
    catalog_sequence_ = doc.value("catalog_sequence", std::uint64_t{0});
    if (!doc.contains("apps") || !doc["apps"].is_object()) return events;
    for (auto it = doc["apps"].begin(); it != doc["apps"].end(); ++it) {
        const std::string id = it.key();
        const auto v = SemVer::parse(it.value().value("version", std::string()));
        if (!v || !valid_app_id(id)) {
            events.push_back({id, "invalid entry – skipped"});
            continue;
        }
        const fs::path dir = opt_.root / path_from_utf8(id) / path_from_utf8(v->str());
        try {
            AppManifest m = AppManifest::parse(read_text(dir / kAppManifestName));
            if (m.id != id || m.version != *v) throw Error("manifest does not match the folder");
            const auto problems = verify_app_files(m, dir);
            if (!problems.empty()) throw Error(problems.front());
            apps_[id] = InstalledApp{id, *v, it.value().value("enabled", true), dir, std::move(m)};
        } catch (const std::exception& e) {
            events.push_back({id, std::string("damaged, please reinstall: ") + e.what()});
        }
    }
    return events;
}

void AppHost::save_state() const {
    nlohmann::json apps = nlohmann::json::object();
    for (const auto& [id, a] : apps_) apps[id] = {{"version", a.version.str()}, {"enabled", a.enabled}};
    const nlohmann::json doc = {{"format", 1}, {"catalog_sequence", catalog_sequence_}, {"apps", apps}};
    fs::create_directories(opt_.root);
    write_text_atomic(state_file(), doc.dump(2) + "\n");
}

void AppHost::set_catalog_sequence(std::uint64_t s) {
    if (s <= catalog_sequence_) return;
    catalog_sequence_ = s;
    save_state();
}

std::optional<std::string> AppHost::incompatibility(const AppManifest& m) const {
    if (!m.platform.empty() && m.platform != opt_.platform) return "different platform: " + m.platform;
    if (!m.requires_soundbar.empty()) {
        const auto range = SemVerRange::parse(m.requires_soundbar);
        if (!range) return "invalid version range: " + m.requires_soundbar;
        if (!range->contains(opt_.host_version, true)) return "needs a different SoundBar version: " + m.requires_soundbar;
    }
    if (m.engine_module && m.module_abi != opt_.module_abi)
        return "module interface " + std::to_string(m.module_abi) + " instead of " + std::to_string(opt_.module_abi);
    if (m.control_protocol > opt_.control_protocol)
        return "needs control protocol " + std::to_string(m.control_protocol);
    return std::nullopt;
}

const InstalledApp& AppHost::install(const fs::path& package, const std::string& expected_manifest_sha256) {
    fs::create_directories(opt_.root);
    const fs::path staging = opt_.root / (".install-" + random_hex(8));
    AppManifest m = extract_sbapp(package, staging, expected_manifest_sha256);
    std::error_code ec;
    try {
        if (!valid_app_id(m.id)) throw Error("invalid app ID: " + m.id);
        if (const auto why = incompatibility(m)) throw Error(m.id + " " + m.version.str() + ": " + *why);
        for (const auto& d : m.depends)
            if (apps_.count(d) == 0) throw Error(m.id + " needs " + d + " – install it first");
    } catch (...) {
        fs::remove_all(staging, ec);
        throw;
    }
    const std::string id = m.id;
    const SemVer version = m.version;
    const fs::path dir = opt_.root / path_from_utf8(id) / path_from_utf8(version.str());
    fs::path backup = staging;
    backup += "-previous";
    const auto old = apps_.find(id);
    const std::optional<InstalledApp> previous = old == apps_.end() ? std::nullopt : std::optional(old->second);
    const bool running = is_running(id);
    bool backed_up = false, moved = false;
    if (running) stop_app(id);
    try {
        fs::create_directories(dir.parent_path());
        if (fs::exists(dir)) {
            fs::rename(dir, backup);
            backed_up = true;
        }
        fs::rename(staging, dir);
        moved = true;
        apps_[id] = InstalledApp{id, version, !previous || previous->enabled, dir, std::move(m)};
        save_state();
    } catch (const std::exception& e) {
        if (previous) apps_[id] = *previous;
        else apps_.erase(id);
        fs::remove_all(staging, ec);
        if (moved) fs::remove_all(dir, ec);
        if (!ec && backed_up) fs::rename(backup, dir, ec);
        if (ec) throw Error(std::string(e.what()) + "; app rollback failed: " + ec.message());
        if (running) start_app(id, 0);
        throw;
    }
    if (backed_up) fs::remove_all(backup, ec);
    prune_versions(id);
    return apps_.at(id);
}

void AppHost::prune_versions(const std::string& id) {
    const fs::path base = opt_.root / path_from_utf8(id);
    std::vector<SemVer> versions;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(base, ec)) {
        if (!e.is_directory(ec)) continue;
        if (const auto v = SemVer::parse(path_to_utf8(e.path().filename()))) versions.push_back(*v);
    }
    std::sort(versions.begin(), versions.end(), [](const SemVer& a, const SemVer& b) { return a > b; });
    const SemVer current = apps_.at(id).version;
    int others = 0;
    for (const auto& v : versions) {
        if (v == current) continue;
        if (others < opt_.keep_versions - 1) {
            ++others;
            continue;
        }
        fs::remove_all(base / path_from_utf8(v.str()), ec);
    }
}

void AppHost::remove(const std::string& id, bool keep_settings) {
    const auto it = apps_.find(id);
    if (it == apps_.end()) throw Error("not installed: " + id);
    for (const auto& [other, app] : apps_) {
        if (other == id) continue;
        const auto& deps = app.manifest.depends;
        if (std::find(deps.begin(), deps.end(), id) != deps.end()) throw Error(other + " needs " + id);
    }
    const auto directory = opt_.root / path_from_utf8(id);
    const auto settings = opt_.root / "settings" / path_from_utf8(id + ".json");
    const auto staging = opt_.root / (".remove-" + random_hex(8));
    const bool running = is_running(id);
    bool moved_app = false, moved_settings = false;
    decltype(apps_)::node_type previous;
    fs::create_directory(staging);
    stop_app(id);
    try {
        if (fs::exists(directory)) {
            fs::rename(directory, staging / "app");
            moved_app = true;
        }
        if (!keep_settings && fs::exists(settings)) {
            fs::rename(settings, staging / "settings");
            moved_settings = true;
        }
        previous = apps_.extract(it);
        save_state();
    } catch (const std::exception& e) {
        if (previous) apps_.insert(std::move(previous));
        std::error_code app_error, settings_error, cleanup_error;
        if (moved_app) fs::rename(staging / "app", directory, app_error);
        if (moved_settings) fs::rename(staging / "settings", settings, settings_error);
        if (app_error || settings_error)
            throw Error(std::string(e.what()) + "; app rollback failed: " + (app_error ? app_error : settings_error).message());
        fs::remove(staging, cleanup_error);
        if (running) start_app(id, 0);
        throw;
    }
    fs::remove_all(staging);
}

void AppHost::set_enabled(const std::string& id, bool enabled) {
    const auto it = apps_.find(id);
    if (it == apps_.end()) throw Error("not installed: " + id);
    it->second.enabled = enabled;
    if (!enabled) stop_app(id);
    save_state();
}

std::vector<AppEvent> AppHost::start_all(double now) {
    std::vector<AppEvent> events;
    for (const auto& [id, app] : apps_) {
        if (!app.enabled || is_running(id)) continue;
        auto ev = start_app(id, now);
        events.insert(events.end(), ev.begin(), ev.end());
    }
    return events;
}

std::vector<AppEvent> AppHost::start_app(const std::string& id, double /*now*/) {
    std::vector<AppEvent> events;
    const auto it = apps_.find(id);
    if (it == apps_.end()) {
        events.push_back({id, "not installed"});
        return events;
    }
    const InstalledApp& app = it->second;
    if (!app.enabled || is_running(id)) return events;
    if (const auto why = incompatibility(app.manifest)) {
        events.push_back({id, "not started: " + *why});
        return events;
    }
    const auto problems = verify_app_files(app.manifest, app.dir);
    if (!problems.empty()) {
        events.push_back({id, "damaged, please repair: " + problems.front()});
        return events;
    }
    Running run;
    run.token = random_hex(32);
    if (app.manifest.engine_module) {
        if (const auto err = load_module(app, run)) {
            events.push_back({id, *err});
            return events;
        }
    }
    if (app.manifest.service_exe) {
        if (const auto err = start_service(app, run)) {
            events.push_back({id, *err});
            return events;
        }
    }
    running_[id] = std::move(run);
    events.push_back({id, "started"});
    return events;
}

std::optional<std::string> AppHost::load_module(const InstalledApp& app, Running& run) {
    std::string err;
    const fs::path file = app.dir / path_from_utf8(*app.manifest.engine_module);
    auto mod = loader_.load(file, err);
    if (!mod) return "audio module cannot be loaded: " + err;
    void* sym = mod->symbol("sb_module_get");
    if (sym == nullptr) return std::string("audio module without sb_module_get");
    sb_module_get_fn get = nullptr;
    static_assert(sizeof(get) == sizeof(sym), "function pointer and void* must have the same size");
    std::memcpy(&get, &sym, sizeof get);
    const sb_module_info* info = get(static_cast<std::uint32_t>(opt_.module_abi));
    if (info == nullptr) return "audio module does not support interface " + std::to_string(opt_.module_abi);
    if (info->abi != static_cast<std::uint32_t>(opt_.module_abi))
        return std::string("audio module reports a different interface version");
    if (info->app_id == nullptr || app.id != info->app_id) return std::string("audio module belongs to a different app");
    if (info->version == nullptr || app.version.str() != info->version)
        return std::string("audio module has a different version than the manifest");
    if (info->node_type_count > 0 && info->node_types == nullptr) return std::string("audio module: node types missing");
    for (std::uint32_t i = 0; i < info->node_type_count; ++i) {
        const sb_node_type& t = info->node_types[i];
        if (t.id == nullptr || t.create == nullptr || t.destroy == nullptr || t.prepare == nullptr || t.process == nullptr)
            return std::string("audio module: incomplete node type");
    }
    run.module = std::move(mod);
    run.info = info;
    return std::nullopt;
}

std::optional<std::string> AppHost::start_service(const InstalledApp& app, Running& run) {
    std::string err;
    const fs::path exe = app.dir / path_from_utf8(*app.manifest.service_exe);
    const EnvVars env = {{"SOUNDBAR_PIPE", opt_.pipe_name},
                         {"SOUNDBAR_APP_TOKEN", run.token},
                         {"SOUNDBAR_APP_ID", app.id},
                         {"SOUNDBAR_APP_DIR", path_to_utf8(app.dir)}};
    run.service = launcher_.start(exe, {}, env, err);
    if (!run.service) return "service cannot be started: " + err;
    return std::nullopt;
}

std::vector<AppEvent> AppHost::supervise(double now) {
    std::vector<AppEvent> events;
    std::vector<std::string> give_up;
    for (auto& [id, run] : running_) {
        if (!run.service || run.service->running()) continue;
        const auto code = run.service->exit_code();
        run.crashes.push_back(now);
        const double window = opt_.crash_window_s;
        run.crashes.erase(std::remove_if(run.crashes.begin(), run.crashes.end(),
                                         [now, window](double t) { return now - t > window; }),
                          run.crashes.end());
        const std::string how = "service exited (code " + (code ? std::to_string(*code) : std::string("?")) + ")";
        if (static_cast<int>(run.crashes.size()) >= opt_.max_crashes) {
            give_up.push_back(id);
            events.push_back({id, how + " – twice in a short time, app switched off"});
            continue;
        }
        const auto app = apps_.find(id);
        if (app == apps_.end()) continue;
        if (const auto err = start_service(app->second, run)) {
            give_up.push_back(id);
            events.push_back({id, how + "; restart failed: " + *err});
        } else {
            events.push_back({id, how + " – restarted"});
        }
    }
    for (const auto& id : give_up) {
        stop_app(id);
        if (const auto it = apps_.find(id); it != apps_.end()) it->second.enabled = false;
    }
    if (!give_up.empty()) save_state();
    return events;
}

void AppHost::stop_app(const std::string& id) {
    const auto it = running_.find(id);
    if (it == running_.end()) return;
    if (it->second.service) it->second.service->terminate();
    running_.erase(it);  // the module is unloaded here; the engine removes its nodes beforehand
}

void AppHost::stop_all() {
    for (auto& [id, run] : running_)
        if (run.service) run.service->terminate();
    running_.clear();
}

bool AppHost::is_running(const std::string& id) const { return running_.count(id) != 0; }

std::vector<NodeTypeRef> AppHost::node_types() const {
    std::vector<NodeTypeRef> out;
    for (const auto& [id, run] : running_) {
        if (run.info == nullptr) continue;
        for (std::uint32_t i = 0; i < run.info->node_type_count; ++i) {
            const sb_node_type& t = run.info->node_types[i];
            out.push_back(NodeTypeRef{id, t.id, t.name ? t.name : t.id, t.slot,
                                      t.params_scope ? t.params_scope : "", &t});
        }
    }
    return out;
}

std::string AppHost::token_for(const std::string& id) const {
    const auto it = running_.find(id);
    return it == running_.end() ? std::string() : it->second.token;
}

std::vector<fs::path> AppHost::language_dirs() const {
    std::vector<fs::path> dirs;
    for (const auto& [id, app] : apps_) {
        if (app.enabled && is_running(id) && app.manifest.lang_dir) dirs.push_back(app.dir / path_from_utf8(*app.manifest.lang_dir));
    }
    return dirs;
}

}  // namespace sb
