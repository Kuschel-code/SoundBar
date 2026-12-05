#include "sb/model.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

#include "sb/error.hpp"

namespace sb {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::optional<std::pair<double, double>> pair_of(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_array() || it->size() != 2) return std::nullopt;
    if (!(*it)[0].is_number() || !(*it)[1].is_number()) return std::nullopt;
    return std::make_pair((*it)[0].get<double>(), (*it)[1].get<double>());
}

std::string str_of(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

}  // namespace

bool split_indices(std::string_view name, std::string& pattern, std::vector<int>& index) {
    pattern.clear();
    index.clear();
    while (!name.empty() && name.front() == ' ') name.remove_prefix(1);
    while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
    if (name.empty()) return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (c == '[' || c == '(') {
            const char close = c == '[' ? ']' : ')';
            std::size_t j = i + 1;
            long long value = 0;
            if (j >= name.size() || name[j] < '0' || name[j] > '9') return false;
            while (j < name.size() && name[j] >= '0' && name[j] <= '9') {
                value = value * 10 + (name[j] - '0');
                if (value > 1000000) return false;
                ++j;
            }
            if (j >= name.size() || name[j] != close) return false;
            index.push_back(static_cast<int>(value));
            pattern += "[]";
            i = j;
        } else if (c == ']' || c == ')' || c == ' ') {
            return false;
        } else {
            pattern += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
    }
    return true;
}

Registry Registry::from_json(std::string_view params_json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(params_json.begin(), params_json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("params.json is not valid JSON: ") + e.what());
    }
    if (!doc.is_object() || !doc.contains("params") || !doc["params"].is_array())
        throw Error("params.json: list \"params\" is missing");
    Registry r;
    for (const auto& j : doc["params"]) {
        ParamInfo p;
        p.path = str_of(j, "path");
        if (p.path.empty()) throw Error("params.json: parameter without path");
        p.name = str_of(j, "name");
        p.type = str_of(j, "type");
        p.unit = str_of(j, "unit");
        if (j.contains("feature") && j["feature"].is_string()) p.feature = j["feature"].get<std::string>();
        if (j.contains("app") && j["app"].is_string()) p.app = j["app"].get<std::string>();
        p.dims = j.value("dims", 0);
        if (j.contains("def")) p.def = j["def"];
        p.range = pair_of(j, "range");
        p.hard = pair_of(j, "hard");
        if (!p.hard) p.hard = p.range;
        if (j.contains("step") && j["step"].is_number()) p.step = j["step"].get<double>();
        if (j.contains("values") && j["values"].is_array())
            for (const auto& v : j["values"]) p.values.push_back(str_of(v, "key"));
        if (j.contains("special") && j["special"].is_object())
            for (auto it = j["special"].begin(); it != j["special"].end(); ++it)
                p.special[std::stod(it.key())] = it.value().is_string() ? it.value().get<std::string>() : "";
        if (j.contains("allowed") && j["allowed"].is_array())
            for (const auto& v : j["allowed"])
                if (v.is_number()) p.allowed.push_back(v.get<double>());
        p.spec = j;
        const std::size_t idx = r.params_.size();
        r.by_path_[lower(p.path)] = idx;
        r.params_.push_back(std::move(p));
        if (j.contains("aliases") && j["aliases"].is_array()) {
            for (const auto& a : j["aliases"]) {
                Alias al;
                al.param = idx;
                if (a.contains("fixed_index") && a["fixed_index"].is_number_integer())
                    al.fixed_index = a["fixed_index"].get<int>();
                if (a.contains("enum_value") && a["enum_value"].is_number_integer())
                    al.enum_value = a["enum_value"].get<int>();
                r.by_alias_[lower(str_of(a, "alias"))] = al;
            }
        }
    }
    return r;
}

Registry Registry::from_file(const std::filesystem::path& params_json) {
    std::ifstream in(params_json, std::ios::binary);
    if (!in) throw Error("file not readable: " + params_json.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return from_json(text);
}

const ParamInfo* Registry::find(std::string_view canonical_path) const {
    const auto it = by_path_.find(lower(canonical_path));
    return it == by_path_.end() ? nullptr : &params_[it->second];
}

std::optional<Resolved> Registry::resolve(std::string_view name) const {
    std::string pattern;
    std::vector<int> index;
    if (!split_indices(name, pattern, index)) return std::nullopt;
    if (const auto it = by_path_.find(pattern); it != by_path_.end()) {
        const ParamInfo& p = params_[it->second];
        if (static_cast<int>(index.size()) != p.dims) return std::nullopt;
        return Resolved{&p, index, std::nullopt};
    }
    if (const auto it = by_alias_.find(pattern); it != by_alias_.end()) {
        const Alias& a = it->second;
        const ParamInfo& p = params_[a.param];
        if (a.fixed_index) index.push_back(*a.fixed_index);
        if (static_cast<int>(index.size()) != p.dims) return std::nullopt;
        return Resolved{&p, index, a.enum_value};
    }
    return std::nullopt;
}

std::optional<double> Registry::clamp(const ParamInfo& p, double value, bool expert) const {
    if (p.type != "float" && p.type != "int") return std::nullopt;
    if (!std::isfinite(value)) return std::nullopt;
    if (p.special.count(value) != 0) return value;
    if (!p.allowed.empty()) {
        if (std::find(p.allowed.begin(), p.allowed.end(), value) == p.allowed.end()) return std::nullopt;
        return value;
    }
    const auto& bounds = expert ? p.hard : p.range;
    if (bounds) value = std::clamp(value, bounds->first, bounds->second);
    if (p.type == "int") value = std::round(value);
    return value;
}

}  // namespace sb
