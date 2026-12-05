#pragma once
// Funktionsschalter aus features.json (model/generate.py): Profile, Abhängigkeiten, wirksamer Zustand.

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace kw {

struct FeatureInfo {
    std::string id, name, group, origin, profiles, levels, restart, app, desc;
    std::vector<std::string> deps;
};

class FeatureSet {
public:
    static FeatureSet from_json(std::string_view features_json);
    static FeatureSet from_file(const std::filesystem::path& features_json);

    const FeatureInfo* find(std::string_view id) const;
    const std::vector<FeatureInfo>& all() const { return items_; }

    // Eingeschaltete Funktionen eines Profils: 'M', 'P', 'S' oder 'A' (alles an).
    std::set<std::string> profile(char profile) const;
    // Schaltet id samt Abhängigkeiten ein; liefert die zusätzlich eingeschalteten.
    std::vector<std::string> enable(std::set<std::string>& on, const std::string& id) const;
    // Eingeschaltete Funktionen, die direkt oder indirekt von id abhängen.
    std::vector<std::string> dependents(const std::set<std::string>& on, const std::string& id) const;
    // Schaltet id aus; mit cascade auch alle abhängigen, sonst Fehler, wenn welche an sind.
    std::vector<std::string> disable(std::set<std::string>& on, const std::string& id, bool cascade) const;
    // Apps, die für die eingeschalteten Funktionen installiert sein müssen.
    std::set<std::string> required_apps(const std::set<std::string>& on) const;

private:
    bool depends_on(const FeatureInfo& f, const std::string& id, std::set<std::string>& seen) const;
    std::vector<FeatureInfo> items_;
    std::map<std::string, std::size_t, std::less<>> by_id_;
};

// Wirksam = installiert UND global an UND Szene (falls gesetzt) UND Kanal/Bus (falls gesetzt).
inline bool feature_effective(bool installed, bool global_on, std::optional<bool> scene, std::optional<bool> channel) {
    return installed && global_on && scene.value_or(true) && channel.value_or(true);
}

}  // namespace kw
