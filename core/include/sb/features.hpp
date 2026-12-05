#pragma once
// Feature switches from features.json (model/generate.py): profiles, dependencies, effective state.

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace sb {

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

    // Enabled features of a profile: 'M', 'P', 'S' or 'A' (everything on).
    std::set<std::string> profile(char profile) const;
    // Enables id including its dependencies; returns the ones enabled in addition.
    std::vector<std::string> enable(std::set<std::string>& on, const std::string& id) const;
    // Enabled features that depend on id directly or indirectly.
    std::vector<std::string> dependents(const std::set<std::string>& on, const std::string& id) const;
    // Disables id; with cascade also all dependents, otherwise an error if any are on.
    std::vector<std::string> disable(std::set<std::string>& on, const std::string& id, bool cascade) const;
    // Apps that must be installed for the enabled features.
    std::set<std::string> required_apps(const std::set<std::string>& on) const;

private:
    bool depends_on(const FeatureInfo& f, const std::string& id, std::set<std::string>& seen) const;
    std::vector<FeatureInfo> items_;
    std::map<std::string, std::size_t, std::less<>> by_id_;
};

// Effective = installed AND globally on AND scene (if set) AND channel/bus (if set).
inline bool feature_effective(bool installed, bool global_on, std::optional<bool> scene, std::optional<bool> channel) {
    return installed && global_on && scene.value_or(true) && channel.value_or(true);
}

}  // namespace sb
