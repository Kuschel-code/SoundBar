#include "kw/features.hpp"

#include <fstream>
#include <iterator>

#include <nlohmann/json.hpp>

#include "kw/error.hpp"

namespace kw {
namespace {

std::string str_of(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

}  // namespace

FeatureSet FeatureSet::from_json(std::string_view features_json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(features_json.begin(), features_json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("features.json ist kein gültiges JSON: ") + e.what());
    }
    if (!doc.is_object() || !doc.contains("features") || !doc["features"].is_array())
        throw Error("features.json: Liste \"features\" fehlt");
    FeatureSet fs;
    for (const auto& j : doc["features"]) {
        FeatureInfo f;
        f.id = str_of(j, "id");
        if (f.id.empty()) throw Error("features.json: Funktion ohne ID");
        f.name = str_of(j, "name");
        f.group = str_of(j, "group");
        f.origin = str_of(j, "origin");
        f.profiles = str_of(j, "p");
        f.levels = str_of(j, "lv");
        f.restart = str_of(j, "restart");
        f.app = str_of(j, "app");
        f.desc = str_of(j, "desc");
        if (j.contains("deps") && j["deps"].is_array())
            for (const auto& d : j["deps"])
                if (d.is_string()) f.deps.push_back(d.get<std::string>());
        if (fs.by_id_.count(f.id) != 0) throw Error("features.json: doppelte ID " + f.id);
        fs.by_id_[f.id] = fs.items_.size();
        fs.items_.push_back(std::move(f));
    }
    for (const auto& f : fs.items_)
        for (const auto& d : f.deps)
            if (fs.by_id_.count(d) == 0) throw Error("features.json: " + f.id + " braucht unbekannte Funktion " + d);
    return fs;
}

FeatureSet FeatureSet::from_file(const std::filesystem::path& features_json) {
    std::ifstream in(features_json, std::ios::binary);
    if (!in) throw Error("Datei nicht lesbar: " + features_json.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return from_json(text);
}

const FeatureInfo* FeatureSet::find(std::string_view id) const {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : &items_[it->second];
}

std::set<std::string> FeatureSet::profile(char profile) const {
    std::set<std::string> on;
    for (const auto& f : items_)
        if (profile == 'A' || f.profiles.find(profile) != std::string::npos) on.insert(f.id);
    return on;
}

std::vector<std::string> FeatureSet::enable(std::set<std::string>& on, const std::string& id) const {
    const FeatureInfo* root = find(id);
    if (root == nullptr) throw Error("unbekannte Funktion " + id);
    std::vector<std::string> added;
    std::vector<const FeatureInfo*> stack{root};
    std::set<std::string> visiting;
    while (!stack.empty()) {
        const FeatureInfo* f = stack.back();
        stack.pop_back();
        if (!visiting.insert(f->id).second) continue;
        if (on.insert(f->id).second && f->id != id) added.push_back(f->id);
        for (const auto& d : f->deps) stack.push_back(find(d));
    }
    return added;
}

bool FeatureSet::depends_on(const FeatureInfo& f, const std::string& id, std::set<std::string>& seen) const {
    for (const auto& d : f.deps) {
        if (d == id) return true;
        if (!seen.insert(d).second) continue;
        const FeatureInfo* dep = find(d);
        if (dep != nullptr && depends_on(*dep, id, seen)) return true;
    }
    return false;
}

std::vector<std::string> FeatureSet::dependents(const std::set<std::string>& on, const std::string& id) const {
    std::vector<std::string> out;
    for (const auto& f : items_) {
        if (f.id == id || on.count(f.id) == 0) continue;
        std::set<std::string> seen;
        if (depends_on(f, id, seen)) out.push_back(f.id);
    }
    return out;
}

std::vector<std::string> FeatureSet::disable(std::set<std::string>& on, const std::string& id, bool cascade) const {
    if (find(id) == nullptr) throw Error("unbekannte Funktion " + id);
    auto deps = dependents(on, id);
    if (!deps.empty() && !cascade) {
        std::string list;
        for (const auto& d : deps) list += (list.empty() ? "" : ", ") + d;
        throw Error(id + " wird noch gebraucht von: " + list);
    }
    on.erase(id);
    for (const auto& d : deps) on.erase(d);
    return deps;
}

std::set<std::string> FeatureSet::required_apps(const std::set<std::string>& on) const {
    std::set<std::string> apps;
    for (const auto& id : on) {
        const FeatureInfo* f = find(id);
        if (f != nullptr && !f->app.empty()) apps.insert(f->app);
    }
    return apps;
}

}  // namespace kw
