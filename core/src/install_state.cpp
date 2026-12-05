#include "kw/install_state.hpp"

#include <algorithm>

#include <nlohmann/json.hpp>

#include "kw/error.hpp"

namespace kw {

InstallState InstallState::parse(std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("install-state.json ist kein gültiges JSON: ") + e.what());
    }
    if (!doc.is_object()) throw Error("install-state.json: Objekt erwartet");
    InstallState s;
    s.current = doc.value("current", std::string());
    s.previous = doc.value("previous", std::string());
    s.pending = doc.value("pending", std::string());
    s.attempts = doc.value("attempts", 0);
    if (doc.contains("failed") && doc["failed"].is_array())
        for (const auto& v : doc["failed"])
            if (v.is_string()) s.failed.push_back(v.get<std::string>());
    return s;
}

std::string InstallState::to_json() const {
    nlohmann::json doc = {{"format", 1},         {"current", current}, {"previous", previous},
                          {"pending", pending},  {"attempts", attempts}, {"failed", failed}};
    return doc.dump(2) + "\n";
}

void install_pending(InstallState& s, const std::string& version) {
    if (version == s.current) return;
    s.pending = version;
    s.attempts = 0;
}

StartDecision begin_start(InstallState& s, int max_attempts) {
    StartDecision d;
    if (!s.pending.empty()) {
        if (s.attempts >= max_attempts && !s.current.empty()) {
            d.rolled_back = true;
            d.failed_version = s.pending;
            if (std::find(s.failed.begin(), s.failed.end(), s.pending) == s.failed.end()) s.failed.push_back(s.pending);
            s.pending.clear();
            s.attempts = 0;
            d.version = s.current;
            return d;
        }
        ++s.attempts;
        d.version = s.pending;
        return d;
    }
    d.version = s.current;
    return d;
}

void mark_healthy(InstallState& s, const std::string& version) {
    if (s.pending.empty() || version != s.pending) return;
    if (!s.current.empty()) s.previous = s.current;
    s.current = s.pending;
    s.pending.clear();
    s.attempts = 0;
}

std::vector<std::string> removable_versions(const InstallState& s, const std::vector<std::string>& installed) {
    std::vector<std::string> out;
    for (const auto& v : installed)
        if (v != s.current && v != s.previous && v != s.pending) out.push_back(v);
    return out;
}

}  // namespace kw
