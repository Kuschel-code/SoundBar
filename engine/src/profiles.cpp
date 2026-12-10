// Profiles (named snapshots of the mixer settings) and macro buttons (architecture.md 7.6).
//   {"op":"profiles","action":"list"}                     → names, saved times
//   {"op":"profiles","action":"save","name":"Podcast"}
//   {"op":"profiles","action":"load","name":"Podcast"}    → every value through the control path (events, MIDI feedback)
//   {"op":"profiles","action":"delete","name":"Podcast"}
//   {"op":"macro","action":"list"}                        → {"buttons":[…]}
//   {"op":"macro","action":"set","buttons":[…]}           → replaces the button list (saved as macros.json)
//   {"op":"macro","action":"press"|"release","index":n}
// Interface, app and remote settings are not part of a profile.
#include <cctype>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>

#include "sb/engine/engine.hpp"

namespace sb::engine {
namespace {

bool excluded(const std::string& key) {
    for (const char* p : {"ui.", "app.", "remote.", "update.", "diag.", "midi.in_device", "midi.out_device"})
        if (key.rfind(p, 0) == 0) return true;
    return false;
}

std::string safe_name(const std::string& name) {
    std::string out;
    for (char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x80 || std::isalnum(u) != 0 || c == ' ' || c == '-' || c == '_' || c == '.') out += c;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && out.front() == '.') out.erase(out.begin());
    if (out.size() > 80) out.resize(80);
    return out;
}

std::optional<nlohmann::json> read_json(const std::filesystem::path& f) {
    std::ifstream in(f, std::ios::binary);
    if (!in) return std::nullopt;
    try {
        return nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    } catch (...) {
        return std::nullopt;
    }
}

bool write_json(const std::filesystem::path& f, const nlohmann::json& j) {
    std::error_code ec;
    std::filesystem::create_directories(f.parent_path(), ec);
    const auto tmp = f.parent_path() / (f.filename().string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << j.dump(1) << '\n';
    }
    std::filesystem::rename(tmp, f, ec);
    return !ec;
}

std::string now_iso() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

}  // namespace

std::filesystem::path Engine::profile_dir() const {
    return opt_.state_file.empty() ? std::filesystem::path() : opt_.state_file.parent_path() / "profiles";
}

nlohmann::json Engine::profiles(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("list"));
    const auto dir = profile_dir();
    if (dir.empty()) return {{"ok", false}, {"error", "profiles need a state folder"}};
    if (action == "list") {
        nlohmann::json list = nlohmann::json::array();
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (e.path().extension() != ".json") continue;
            const auto doc = read_json(e.path());
            if (!doc || doc->value("format", 0) != 1) continue;
            list.push_back({{"name", doc->value("name", e.path().stem().string())}, {"saved", doc->value("saved", std::string())},
                            {"values", doc->contains("values") ? (*doc)["values"].size() : 0}});
        }
        return {{"ok", true}, {"profiles", list}};
    }
    const std::string name = safe_name(req.value("name", std::string()));
    if (name.empty()) return {{"ok", false}, {"error", "a profile needs a name"}};
    const auto file = dir / (name + ".json");
    if (action == "save") {
        nlohmann::json values = nlohmann::json::object();
        for (const auto& [k, v] : store_->values())
            if (!excluded(k)) values[k] = v;
        if (!write_json(file, {{"format", 1}, {"product", "SoundBar"}, {"name", name}, {"saved", now_iso()}, {"values", values}}))
            return {{"ok", false}, {"error", "cannot write " + file.string()}};
        return {{"ok", true}, {"name", name}, {"values", values.size()}};
    }
    if (action == "delete") {
        std::error_code ec;
        if (!std::filesystem::remove(file, ec)) return {{"ok", false}, {"error", "no profile " + name}};
        return {{"ok", true}};
    }
    if (action == "load") {
        // Scenes: "fade_ms" lets every level change glide (crossfade) instead of jumping.
        const double fade_ms = std::clamp(req.value("fade_ms", 0.0), 0.0, 120000.0);
        scene_cancel_.store(true);  // a running fade ends at once (the thread checks every 100 ms)
        if (scene_fade_.joinable()) scene_fade_.join();
        scene_cancel_.store(false);
        if (fade_ms > 0) {
            mixer_.set_ramp_override(mixer_.ramp_frames_for_ms(fade_ms));
            scene_fade_ = std::thread([this, fade_ms] {
                for (long long left = static_cast<long long>(fade_ms) + 300; left > 0 && running_.load() && !scene_cancel_.load(); left -= 100)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                mixer_.set_ramp_override(-1);
            });
        }
        const auto doc = read_json(file);
        if (!doc || doc->value("format", 0) != 1 || !doc->contains("values") || !(*doc)["values"].is_object())
            return {{"ok", false}, {"error", "no profile " + name}};
        const auto& values = (*doc)["values"];
        int applied = 0;
        nlohmann::json errors = nlohmann::json::array();
        // Values set now but not in the profile go back to their defaults.
        std::vector<std::string> reset;
        for (const auto& [k, v] : store_->values())
            if (!excluded(k) && !values.contains(k)) reset.push_back(k);
        for (const auto& k : reset) {
            const auto r = registry_->resolve(k);
            if (!r || r->param == nullptr) continue;
            control_->set(k, store_->default_value(*r->param, r->index), "profile");
        }
        for (auto it = values.begin(); it != values.end(); ++it) {
            if (excluded(it.key())) continue;
            const auto r = control_->set(it.key(), it.value(), "profile");
            if (r.ok) ++applied;
            else errors.push_back(it.key() + ": " + r.error);
        }
        return {{"ok", true}, {"applied", applied}, {"errors", errors}};
    }
    return {{"ok", false}, {"error", "unknown profiles action: " + action}};
}

// ─── Macro buttons ───────────────────────────────────────────────────────────

std::filesystem::path Engine::macro_file() const {
    return opt_.state_file.empty() ? std::filesystem::path() : opt_.state_file.parent_path() / "macros.json";
}

void Engine::load_macros() {
    macros_ = nlohmann::json::array();
    if (const auto doc = read_json(macro_file()); doc && doc->value("format", 0) == 1 && doc->contains("buttons") && (*doc)["buttons"].is_array())
        macros_ = (*doc)["buttons"];
    refresh_hotkeys();
}

void Engine::refresh_hotkeys() {
    std::vector<std::string> keys;
    for (const auto& b : macros_) {
        if (keys.size() == kSoundboardHotkeyBase) break;
        keys.push_back(b.value("hotkey", std::string()));
    }
    soundboard_keys_active_ = apps_ && apps_->running("sb.soundboard");
    invalid_pad_keys_.fill(false);
    if (soundboard_keys_active_) {
        keys.resize(kSoundboardHotkeyBase + Soundboard::kPads);
        for (int pad = 0; pad < Soundboard::kPads; ++pad) {
            const auto v = store_->get("soundboard.page[0].pad[" + std::to_string(pad) + "].hotkey");
            if (!v || !v->is_string() || v->get_ref<const std::string&>().empty()) continue;
            const auto& text = v->get_ref<const std::string&>();
            const auto key = Hotkeys::parse(text);
            if (key && (key->mods != 0 || (key->vk >= 0x70 && key->vk <= 0x87)))
                keys[static_cast<std::size_t>(kSoundboardHotkeyBase + pad)] = text;
            else
                invalid_pad_keys_[static_cast<std::size_t>(pad)] = true;
        }
    }
    hotkeys_.set(keys);
}

nlohmann::json Engine::macro(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("list"));
    if (action == "list") return {{"ok", true}, {"buttons", macros_}, {"hotkeys", hotkeys_.supported()}};
    if (action == "set") {
        const auto& in = req.contains("buttons") ? req["buttons"] : nlohmann::json();
        if (!in.is_array() || in.size() > 1024) return {{"ok", false}, {"error", "buttons must be a list (≤ 1024)"}};
        nlohmann::json out = nlohmann::json::array();
        nlohmann::json bad = nlohmann::json::array();
        for (const auto& b : in) {
            if (!b.is_object()) continue;
            const std::string hk = b.value("hotkey", std::string());
            if (!hk.empty() && !Hotkeys::parse(hk)) bad.push_back(hk);
            const std::string mode = b.value("mode", std::string("push"));
            out.push_back({{"label", b.value("label", std::string())},
                           {"mode", mode == "toggle" ? "toggle" : "push"},
                           {"hotkey", hk},
                           {"color", b.value("color", std::string())},
                           {"on", b.value("on", std::string())},
                           {"off", b.value("off", std::string())},
                           {"state", b.value("state", false)}});
        }
        macros_ = out;
        write_json(macro_file(), {{"format", 1}, {"buttons", macros_}});
        refresh_hotkeys();
        nlohmann::json r = {{"ok", bad.empty()}, {"buttons", macros_.size()}};
        if (!bad.empty()) r["error"] = "unknown hotkeys: " + bad.dump();
        return r;
    }
    if (action == "press" || action == "release") {
        const int i = req.value("index", -1);
        return macro_trigger(i, action == "press");
    }
    return {{"ok", false}, {"error", "unknown macro action: " + action}};
}

nlohmann::json Engine::macro_trigger(int i, bool press) {
    if (i < 0 || i >= static_cast<int>(macros_.size())) return {{"ok", false}, {"error", "no macro button " + std::to_string(i)}};
    auto& b = macros_[static_cast<std::size_t>(i)];
    std::string script;
    if (b.value("mode", std::string()) == "toggle") {
        if (!press) return {{"ok", true}};
        const bool state = !b.value("state", false);
        b["state"] = state;
        script = b.value(state ? "on" : "off", std::string());
    } else {
        script = b.value(press ? "on" : "off", std::string());
    }
    if (script.empty()) return {{"ok", true}, {"applied", 0}};
    const auto r = control_->run_script(script, "macro");
    nlohmann::json out = {{"ok", r.errors.empty()}, {"applied", r.applied}};
    if (!r.errors.empty()) out["errors"] = r.errors;
    return out;
}

}  // namespace sb::engine
