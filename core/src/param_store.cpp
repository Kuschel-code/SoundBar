#include "sb/param_store.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>

namespace sb {
namespace {

constexpr int kUnknownBoundLimit = 1024;  // indices accepted when the model gives no bound
constexpr std::size_t kMaxExpand = 200000;

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool is_color(const std::string& s) {
    if (s.empty()) return true;
    if (s.size() != 7 || s[0] != '#') return false;
    return std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

nlohmann::json parse_def_more(const ParamInfo& p, const nlohmann::json& v) {
    if (!v.is_string()) return v;
    const std::string s = v.get<std::string>();
    if (p.type == "bool") return s == "true";
    if (p.type == "float" || p.type == "int") {
        try {
            return std::stod(s);
        } catch (...) {
            return 0.0;
        }
    }
    return s;
}

bool truthy(const nlohmann::json& v) {
    if (v.is_boolean()) return v.get<bool>();
    if (v.is_number()) return v.get<double>() != 0.0;
    if (v.is_string()) return !v.get<std::string>().empty() && v.get<std::string>() != "0" && v.get<std::string>() != "false";
    return false;
}

// Pattern with indices → template ("strip[]") plus one entry per index (nullopt = wildcard).
bool parse_pattern(std::string_view pattern, std::string& tmpl, std::vector<std::optional<int>>& idx) {
    tmpl.clear();
    idx.clear();
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if (c == '[' || c == '(') {
            const char close = c == '[' ? ']' : ')';
            const std::size_t end = pattern.find(close, i + 1);
            if (end == std::string_view::npos) return false;
            const std::string_view inner = pattern.substr(i + 1, end - i - 1);
            if (inner == "*") {
                idx.emplace_back(std::nullopt);
            } else {
                if (inner.empty() || !std::all_of(inner.begin(), inner.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; }))
                    return false;
                idx.emplace_back(std::stoi(std::string(inner)));
            }
            tmpl += "[]";
            i = end;
        } else {
            tmpl += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return true;
}

}  // namespace

ParamStore::ParamStore(const Registry& registry, ParamCounts counts) : registry_(registry), counts_(counts) {}

void ParamStore::set_counts(ParamCounts counts) {
    counts_ = counts;
    for (auto it = values_.begin(); it != values_.end();) {
        std::string err;
        if (!locate(it->first, err)) {
            it = values_.erase(it);
        } else {
            ++it;
        }
    }
}

std::string ParamStore::make_key(const std::string& pattern, const std::vector<int>& index) {
    std::string out;
    std::size_t k = 0;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '[' && i + 1 < pattern.size() && pattern[i + 1] == ']') {
            out += '[';
            out += k < index.size() ? std::to_string(index[k]) : std::string("*");
            out += ']';
            ++k;
            ++i;
        } else {
            out += pattern[i];
        }
    }
    return out;
}

namespace {
// Count of a bounds entry: number, "strip", "bus" or "channels" (of the strip/bus in index[0]).
int resolve_count(const nlohmann::json& c, const ParamInfo& p, const std::vector<int>& index, const ParamCounts& counts,
                  const ParamStore& store) {
    if (c.is_number_integer()) return c.get<int>();
    if (!c.is_string()) return -1;
    const std::string s = c.get<std::string>();
    if (s == "strip") return counts.strips;
    if (s == "bus") return counts.buses;
    if (s == "channels" && !index.empty()) {
        const bool strip = p.path.rfind("strip[]", 0) == 0;
        const std::string key = (strip ? "strip[" : "bus[") + std::to_string(index[0]) + (strip ? "].in.channels" : "].out.channels");
        if (const auto v = store.get(key); v && v->is_number()) return v->get<int>();
        return strip ? 2 : 8;
    }
    return -1;
}
}  // namespace

int ParamStore::count(const ParamInfo& p, int dim, const std::vector<int>& index) const {
    if (dim < 0 || dim >= p.dims) return -1;
    if (p.spec.contains("bounds") && p.spec["bounds"].is_array() && static_cast<std::size_t>(dim) < p.spec["bounds"].size()) {
        const auto& b = p.spec["bounds"][static_cast<std::size_t>(dim)];
        if (b.is_object() && b.contains("count")) return resolve_count(b["count"], p, index, counts_, *this);
    }
    // Older params.json without bounds.
    if (dim == 0) {
        if (p.path.rfind("strip[]", 0) == 0) return counts_.strips;
        if (p.path.rfind("bus[]", 0) == 0) return counts_.buses;
    }
    if (dim == p.dims - 1 && p.spec.contains("array") && p.path.size() >= 2 && p.path.compare(p.path.size() - 2, 2, "[]") == 0) {
        const auto& a = p.spec["array"];
        if (a.is_number_integer()) return a.get<int>();
        if (a.is_string() && a.get<std::string>() == "bus") return counts_.buses;
        if (a.is_string() && a.get<std::string>() == "strip") return counts_.strips;
    }
    return -1;
}

int ParamStore::bound(const ParamInfo& p, int dim, const std::vector<int>& index) const {
    if (dim < 0 || dim >= p.dims) return -1;
    if (p.spec.contains("bounds") && p.spec["bounds"].is_array() && static_cast<std::size_t>(dim) < p.spec["bounds"].size()) {
        const auto& b = p.spec["bounds"][static_cast<std::size_t>(dim)];
        if (b.is_object() && b.contains("max") && b["max"].is_number_integer()) return b["max"].get<int>();
    }
    return count(p, dim, index);
}

nlohmann::json ParamStore::default_value(const ParamInfo& p, const std::vector<int>& index) const {
    if (p.spec.contains("def_type") && p.spec["def_type"].is_object() && !index.empty()) {
        const std::size_t root_end = p.path.find("[]");
        if (root_end != std::string::npos) {
            const std::string type_key = p.path.substr(0, root_end) + "[" + std::to_string(index[0]) + "].type";
            if (const auto t = get(type_key); t && t->is_string() && p.spec["def_type"].contains(t->get<std::string>()))
                return p.spec["def_type"][t->get<std::string>()];
        }
    }
    if (p.def.is_array()) {
        const int i = index.empty() ? 0 : index.back();
        if (i >= 0 && static_cast<std::size_t>(i) < p.def.size()) return p.def[static_cast<std::size_t>(i)];
        if (p.spec.contains("def_more")) return parse_def_more(p, p.spec["def_more"]);
        return p.def.empty() ? nlohmann::json() : p.def.back();
    }
    return p.def;
}

std::optional<ParamStore::Target> ParamStore::locate(std::string_view name, std::string& error) const {
    const auto r = registry_.resolve(name);
    if (!r) {
        error = "unknown parameter: " + std::string(name);
        return std::nullopt;
    }
    for (int d = 0; d < r->param->dims; ++d) {
        const int i = r->index[static_cast<std::size_t>(d)];
        const int b = bound(*r->param, d, r->index);
        const int limit = b >= 0 ? b : kUnknownBoundLimit;
        if (i < 0 || i >= limit) {
            error = "index " + std::to_string(i) + " out of range for " + r->param->path;
            return std::nullopt;
        }
    }
    Target t;
    t.param = r->param;
    t.index = r->index;
    t.enum_value = r->enum_value;
    t.key = make_key(r->param->path, r->index);
    return t;
}

std::optional<nlohmann::json> ParamStore::validate(const ParamInfo& p, const nlohmann::json& v, bool expert, std::string& error) const {
    if (p.type == "float" || p.type == "int") {
        double d = 0;
        if (v.is_number()) {
            d = v.get<double>();
        } else if (v.is_boolean()) {
            d = v.get<bool>() ? 1.0 : 0.0;
        } else {
            error = p.path + " expects a number";
            return std::nullopt;
        }
        const auto c = registry_.clamp(p, d, expert);
        if (!c) {
            error = "value not allowed for " + p.path;
            return std::nullopt;
        }
        if (p.type == "int") return static_cast<long long>(std::llround(*c));
        return *c;
    }
    if (p.type == "bool") {
        if (v.is_boolean() || v.is_number()) return truthy(v);
        error = p.path + " expects true/false";
        return std::nullopt;
    }
    if (p.type == "enum") {
        if (v.is_string()) {
            const std::string s = lower(v.get<std::string>());
            for (const auto& k : p.values)
                if (lower(k) == s) return k;
        } else if (v.is_number_integer()) {
            const auto i = v.get<long long>();
            if (i >= 0 && static_cast<std::size_t>(i) < p.values.size()) return p.values[static_cast<std::size_t>(i)];
        }
        error = "unknown value for " + p.path;
        return std::nullopt;
    }
    if (!v.is_string()) {
        error = p.path + " expects text";
        return std::nullopt;
    }
    if (p.type == "color" && !is_color(v.get<std::string>())) {
        error = p.path + " expects a color like #RRGGBB";
        return std::nullopt;
    }
    return v;
}

SetResult ParamStore::set(std::string_view name, const nlohmann::json& value, bool expert) {
    SetResult res;
    auto t = locate(name, res.error);
    if (!t) return res;
    nlohmann::json v = value;
    if (t->enum_value) {
        const auto i = static_cast<std::size_t>(*t->enum_value);
        if (i >= t->param->values.size()) {
            res.error = "unknown value for " + t->param->path;
            return res;
        }
        // "Bus[0].Mode.Amix = 1" selects the mode; "= 0" falls back to the first value.
        v = truthy(value) ? t->param->values[i] : t->param->values.front();
    }
    auto checked = validate(*t->param, v, expert, res.error);
    if (!checked) return res;
    const nlohmann::json before = get(t->key).value_or(nlohmann::json());
    values_[t->key] = *checked;
    res.ok = true;
    res.key = t->key;
    res.value = *checked;
    res.changed = before != *checked;
    return res;
}

SetResult ParamStore::add(std::string_view name, double delta, bool expert) {
    SetResult res;
    auto t = locate(name, res.error);
    if (!t) return res;
    if (t->param->type != "float" && t->param->type != "int") {
        res.error = t->param->path + " is not a number";
        return res;
    }
    const auto cur = get(t->key);
    const double base = cur && cur->is_number() ? cur->get<double>() : 0.0;
    return set(t->key, base + delta, expert);
}

std::optional<nlohmann::json> ParamStore::get(std::string_view name) const {
    std::string err;
    const auto t = locate(name, err);
    if (!t) return std::nullopt;
    if (const auto it = values_.find(t->key); it != values_.end()) return it->second;
    return default_value(*t->param, t->index);
}

std::vector<std::string> ParamStore::expand(std::string_view pattern) const {
    std::vector<std::string> out;
    std::string tmpl;
    std::vector<std::optional<int>> idx;
    if (!parse_pattern(pattern, tmpl, idx)) return out;
    for (const auto& p : registry_.params()) {
        const std::string path = lower(p.path);
        if (path != tmpl && path.rfind(tmpl + ".", 0) != 0) continue;
        if (static_cast<int>(idx.size()) > p.dims) continue;
        std::vector<int> cur(static_cast<std::size_t>(p.dims));
        std::function<void(std::size_t)> rec = [&](std::size_t d) {
            if (out.size() >= kMaxExpand) return;
            if (d == cur.size()) {
                std::string err;
                const std::string key = make_key(p.path, cur);
                if (locate(key, err)) out.push_back(key);
                return;
            }
            if (d < idx.size() && idx[d]) {
                cur[d] = *idx[d];
                rec(d + 1);
                return;
            }
            const int n = count(p, static_cast<int>(d), cur);
            for (int v = 0; v < n; ++v) {
                cur[d] = v;
                rec(d + 1);
            }
        };
        rec(0);
    }
    return out;
}

}  // namespace sb
