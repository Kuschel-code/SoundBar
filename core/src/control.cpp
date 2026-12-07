#include "sb/control.hpp"

#include <cctype>
#include <cstdlib>

namespace sb {
namespace {

std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Splits on ';' and newlines outside of quotes; keeps the line number of each statement.
std::vector<std::pair<int, std::string>> split_statements(std::string_view text) {
    std::vector<std::pair<int, std::string>> out;
    std::string cur;
    int line = 1, start_line = 1;
    bool quoted = false;
    for (char c : text) {
        if (c == '"') quoted = !quoted;
        if (!quoted && (c == ';' || c == '\n')) {
            const std::string t = trim(cur);
            if (!t.empty()) out.emplace_back(start_line, t);
            cur.clear();
            if (c == '\n') ++line;
            start_line = line;
            continue;
        }
        if (c == '\n') ++line;
        cur += c;
    }
    const std::string t = trim(cur);
    if (!t.empty()) out.emplace_back(start_line, t);
    return out;
}

bool parse_value(const std::string& raw, nlohmann::json& out) {
    if (raw.empty()) return false;
    if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
        out = raw.substr(1, raw.size() - 2);
        return true;
    }
    const std::string l = lower(raw);
    if (l == "true" || l == "on") {
        out = true;
        return true;
    }
    if (l == "false" || l == "off") {
        out = false;
        return true;
    }
    char* end = nullptr;
    const double d = std::strtod(raw.c_str(), &end);
    if (end != nullptr && *end == '\0') {
        if (d == static_cast<double>(static_cast<long long>(d)) && raw.find('.') == std::string::npos)
            out = static_cast<long long>(d);
        else
            out = d;
        return true;
    }
    // Bare words are enum keys ("Bus[0].Mode = amix").
    for (char c : raw)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    out = raw;
    return true;
}

}  // namespace

std::vector<ScriptStatement> parse_script(std::string_view text, std::vector<std::string>& errors) {
    std::vector<ScriptStatement> out;
    for (const auto& [line, stmt] : split_statements(text)) {
        if (stmt.rfind("//", 0) == 0 || stmt.rfind("#", 0) == 0) continue;
        std::size_t eq = std::string::npos;
        bool quoted = false;
        for (std::size_t i = 0; i < stmt.size(); ++i) {
            if (stmt[i] == '"') quoted = !quoted;
            if (!quoted && stmt[i] == '=') {
                eq = i;
                break;
            }
        }
        if (eq == std::string::npos || eq == 0) {
            errors.push_back("line " + std::to_string(line) + ": expected NAME = VALUE");
            continue;
        }
        ScriptStatement s;
        std::string lhs = stmt.substr(0, eq);
        if (!lhs.empty() && (lhs.back() == '+' || lhs.back() == '-')) {
            s.op = lhs.back();
            lhs.pop_back();
        }
        s.target = trim(lhs);
        const std::string rhs = trim(std::string_view(stmt).substr(eq + 1));
        if (s.target.empty() || !parse_value(rhs, s.value)) {
            errors.push_back("line " + std::to_string(line) + ": invalid statement \"" + stmt + "\"");
            continue;
        }
        if (s.op != '=' && !s.value.is_number()) {
            errors.push_back("line " + std::to_string(line) + ": += and -= need a number");
            continue;
        }
        out.push_back(std::move(s));
    }
    return out;
}

bool pattern_matches(std::string_view pattern, std::string_view key) {
    // Compare segment by segment; "[*]" matches any index; a pattern that ends early matches the subtree.
    std::size_t p = 0, k = 0;
    while (p < pattern.size() && k < key.size()) {
        if (pattern[p] == '[' && p + 2 < pattern.size() && pattern[p + 1] == '*' && pattern[p + 2] == ']') {
            if (key[k] != '[') return false;
            const std::size_t close = key.find(']', k);
            if (close == std::string_view::npos) return false;
            p += 3;
            k = close + 1;
            continue;
        }
        if (std::tolower(static_cast<unsigned char>(pattern[p])) != std::tolower(static_cast<unsigned char>(key[k]))) return false;
        ++p;
        ++k;
    }
    if (p < pattern.size()) return false;
    return k == key.size() || key[k] == '.' || key[k] == '[';
}

Control::ListenerId Control::on_change(ChangeListener listener) {
    const auto id = next_listener_++;
    listeners_.emplace(id, std::move(listener));
    return id;
}

void Control::off_change(ListenerId id) {
    listeners_.erase(id);
}

void Control::notify(const std::string& key, const nlohmann::json& value, const std::string& source) {
    for (const auto& [id, listener] : listeners_) listener(key, value, source);
}

SetResult Control::set(std::string_view name, const nlohmann::json& value, const std::string& source) {
    SetResult r = store_.set(name, value);
    if (r.ok && r.changed) notify(r.key, r.value, source);
    return r;
}

ScriptResult Control::run_script(std::string_view text, const std::string& source) {
    ScriptResult res;
    const auto statements = parse_script(text, res.errors);
    for (const auto& s : statements) {
        if (lower(s.target).rfind("command.", 0) == 0) {
            const std::string cmd = lower(s.target.substr(8));
            const std::string err = command_ ? command_(cmd, s.value) : std::string("commands are not available");
            if (err.empty()) {
                ++res.applied;
            } else {
                res.errors.push_back(s.target + ": " + err);
            }
            continue;
        }
        SetResult r;
        if (s.op == '=') {
            r = store_.set(s.target, s.value);
        } else {
            const double d = s.value.get<double>();
            r = store_.add(s.target, s.op == '+' ? d : -d);
        }
        if (!r.ok) {
            res.errors.push_back(r.error);
            continue;
        }
        ++res.applied;
        if (r.changed) notify(r.key, r.value, source);
    }
    return res;
}

nlohmann::json Control::event_for(const ControlClient& client, const std::string& key, const nlohmann::json& value, const std::string& source) {
    for (const auto& pat : client.subscriptions)
        if (pattern_matches(pat, key)) return {{"ev", "changed"}, {"path", key}, {"value", value}, {"source", source}};
    return nullptr;
}

nlohmann::json Control::handle_text(std::string_view text, ControlClient& client) {
    nlohmann::json req;
    try {
        req = nlohmann::json::parse(text.begin(), text.end());
    } catch (const nlohmann::json::exception&) {
        return {{"ok", false}, {"error", "invalid JSON"}};
    }
    return handle(req, client);
}

nlohmann::json Control::handle(const nlohmann::json& req, ControlClient& client) {
    nlohmann::json reply = {{"ok", false}};
    if (!req.is_object()) {
        reply["error"] = "request must be an object";
        return reply;
    }
    if (req.contains("id")) reply["id"] = req["id"];
    const std::string op = req.value("op", std::string());
    reply["op"] = op;
    try {
        if (op == "hello") {
            client.name = req.value("client", client.name);
            client.hello = true;
            reply["ok"] = true;
            reply["protocol"] = kControlProtocol;
            reply["server"] = server_info_;
            return reply;
        }
        if (op == "set") {
            if (!req.contains("path") || !req.contains("value")) {
                reply["error"] = "set needs path and value";
                return reply;
            }
            const SetResult r = set(req["path"].get<std::string>(), req["value"], client.name);
            reply["ok"] = r.ok;
            if (r.ok) {
                reply["path"] = r.key;
                reply["value"] = r.value;
            } else {
                reply["error"] = r.error;
            }
            return reply;
        }
        if (op == "get") {
            nlohmann::json values = nlohmann::json::object();
            nlohmann::json missing = nlohmann::json::array();
            for (const auto& p : req.value("paths", nlohmann::json::array())) {
                if (!p.is_string()) continue;
                const std::string pat = p.get<std::string>();
                if (pat.find('*') != std::string::npos) {
                    for (const auto& key : store_.expand(pat)) values[key] = *store_.get(key);
                } else if (auto v = store_.get(pat)) {
                    values[pat] = *v;
                } else {
                    const auto keys = store_.expand(pat);
                    if (keys.empty()) missing.push_back(pat);
                    for (const auto& key : keys) values[key] = *store_.get(key);
                }
            }
            reply["ok"] = missing.empty();
            reply["values"] = values;
            if (!missing.empty()) reply["unknown"] = missing;
            return reply;
        }
        if (op == "script") {
            const ScriptResult r = run_script(req.value("text", std::string()), client.name);
            reply["ok"] = r.errors.empty();
            reply["applied"] = r.applied;
            if (!r.errors.empty()) reply["errors"] = r.errors;
            return reply;
        }
        if (op == "subscribe") {
            client.subscriptions.clear();
            for (const auto& p : req.value("paths", nlohmann::json::array()))
                if (p.is_string()) client.subscriptions.push_back(p.get<std::string>());
            client.max_rate_hz = req.value("maxRateHz", 60.0);
            reply["ok"] = true;
            reply["paths"] = client.subscriptions;
            return reply;
        }
        if (op == "command") {
            const std::string cmd = lower(req.value("name", std::string()));
            const std::string err = command_ ? command_(cmd, req.value("args", nlohmann::json())) : std::string("commands are not available");
            reply["ok"] = err.empty();
            if (!err.empty()) reply["error"] = err;
            return reply;
        }
        for (const auto& h : ops_)
            if (h(req, reply, client)) return reply;
        reply["error"] = op.empty() ? "op is missing" : "unknown op: " + op;
    } catch (const nlohmann::json::exception& e) {
        reply["ok"] = false;
        reply["error"] = std::string("invalid request: ") + e.what();
    }
    return reply;
}

}  // namespace sb
