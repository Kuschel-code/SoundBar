#pragma once
// Parameter registry from the generated data model (params.json from model/generate.py).
// Resolves canonical paths and Voicemeeter names: "strip[0].gain", "Strip(0).Gain", "Strip[1].A1".

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace sb {

struct ParamInfo {
    std::string path;     // canonical, e.g. "strip[].gain"
    std::string name;     // English display name (translations: Translations, key "param.<path>")
    std::string type;     // float, int, bool, enum, string, color, path, device
    std::string unit;
    std::string feature;  // effective feature switch, empty = always present
    std::string app;      // app that provides the parameter, empty = built in
    int dims = 0;         // number of indices in the path
    nlohmann::json def;
    std::optional<std::pair<double, double>> range;  // standard range
    std::optional<std::pair<double, double>> hard;   // expert range (technical limit)
    double step = 0;
    std::vector<std::string> values;      // enum keys in order
    std::map<double, std::string> special;  // special values outside the range
    std::vector<double> allowed;          // only these values (empty = all in range)
    nlohmann::json spec;                  // the full entry from params.json (array, def_more, def_type, …)
};

struct Resolved {
    const ParamInfo* param = nullptr;
    std::vector<int> index;         // one index per dimension, outer → inner
    std::optional<int> enum_value;  // for names like "Bus[0].Mode.Amix"
};

class Registry {
public:
    static Registry from_json(std::string_view params_json);
    static Registry from_file(const std::filesystem::path& params_json);

    std::size_t size() const { return params_.size(); }
    const std::vector<ParamInfo>& params() const { return params_; }
    const ParamInfo* find(std::string_view canonical_path) const;
    std::optional<Resolved> resolve(std::string_view name) const;

    // Clamps a number to the standard or expert range; special values stay.
    // nullopt: not a number parameter or value not allowed (allowed).
    std::optional<double> clamp(const ParamInfo& p, double value, bool expert) const;

private:
    struct Alias {
        std::size_t param = 0;
        std::optional<int> fixed_index;
        std::optional<int> enum_value;
    };
    std::vector<ParamInfo> params_;
    std::map<std::string, std::size_t, std::less<>> by_path_;  // lower case
    std::map<std::string, Alias, std::less<>> by_alias_;        // lower case
};

// "Strip(0).EQ.channel[1]" → pattern "strip[].eq.channel[]" and indices {0, 1}. false on a syntax error.
bool split_indices(std::string_view name, std::string& pattern, std::vector<int>& index);

}  // namespace sb
