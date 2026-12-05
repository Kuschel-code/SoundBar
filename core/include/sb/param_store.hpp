#pragma once
// Current parameter values of a running SoundBar (architecture.md 7.1/7.2). Every value is addressed by a
// concrete canonical key such as "strip[0].gain" or "strip[1].route[5]". Writes are validated against the
// data model (type, range, enum, index bounds); unset values report the model default.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/model.hpp"

namespace sb {

struct ParamCounts {
    int strips = 8;
    int buses = 8;
};

struct SetResult {
    bool ok = false;
    std::string key;        // canonical key, e.g. "strip[0].route[5]"
    nlohmann::json value;   // value after validation/clamping
    bool changed = false;
    std::string error;
};

class ParamStore {
public:
    ParamStore(const Registry& registry, ParamCounts counts);

    const Registry& registry() const { return registry_; }
    const ParamCounts& counts() const { return counts_; }
    void set_counts(ParamCounts counts);  // values beyond the new counts are dropped

    // name: canonical path or Voicemeeter name with indices ("Strip(0).Gain", "Strip[1].A1", "bus[0].mode.amix").
    SetResult set(std::string_view name, const nlohmann::json& value, bool expert = false);
    // value + delta for numbers ("Strip[0].Gain += 3").
    SetResult add(std::string_view name, double delta, bool expert = false);
    std::optional<nlohmann::json> get(std::string_view name) const;

    // Expands a pattern with [*] wildcards ("strip[*].gain", "strip[0].route[*]") or a prefix ending in
    // a group ("strip[*]", "bus[2]") into concrete keys. Indices are enumerated where their bound is known.
    std::vector<std::string> expand(std::string_view pattern) const;

    // Explicitly set values (for saving profiles).
    const std::map<std::string, nlohmann::json>& values() const { return values_; }
    void clear() { values_.clear(); }

    // Concrete key for a parameter and its indices: ("strip[].route[]", {0, 5}) → "strip[0].route[5]".
    static std::string make_key(const std::string& pattern, const std::vector<int>& index);
    // Upper bound (exclusive) of index `dim` of a parameter, or -1 if unknown. `index` gives the outer
    // indices (needed for per-channel arrays). limit = highest valid index + 1; count = instances that exist.
    int bound(const ParamInfo& p, int dim, const std::vector<int>& index = {}) const;
    int count(const ParamInfo& p, int dim, const std::vector<int>& index = {}) const;
    nlohmann::json default_value(const ParamInfo& p, const std::vector<int>& index) const;

private:
    struct Target {
        const ParamInfo* param = nullptr;
        std::vector<int> index;
        std::optional<int> enum_value;
        std::string key;
    };
    std::optional<Target> locate(std::string_view name, std::string& error) const;
    std::optional<nlohmann::json> validate(const ParamInfo& p, const nlohmann::json& v, bool expert, std::string& error) const;

    const Registry& registry_;
    ParamCounts counts_;
    std::map<std::string, nlohmann::json> values_;
};

}  // namespace sb
