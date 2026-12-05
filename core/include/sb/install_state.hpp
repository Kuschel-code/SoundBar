#pragma once
// Install state with automatic rollback (docs/architecture.md 11.3).
//
// Flow: the updater installs a new version into app-<v>/ and records it as "pending".
// The launcher calls begin_start() before every start: pending is started until max_attempts starts
// have passed without a "healthy" report – then it goes back to the last healthy version.
// The application calls mark_healthy() after health_s seconds without errors.

#include <string>
#include <string_view>
#include <vector>

namespace sb {

struct InstallState {
    std::string current;   // last healthy version
    std::string previous;  // healthy version before that (for "back to the previous version")
    std::string pending;   // newly installed, not yet healthy
    int attempts = 0;      // starts of pending without a healthy report
    std::vector<std::string> failed;  // rolled-back versions (not offered again)

    static InstallState parse(std::string_view json);  // throws sb::Error
    std::string to_json() const;
};

struct StartDecision {
    std::string version;       // start this version
    bool rolled_back = false;  // pending was just discarded
    std::string failed_version;
};

void install_pending(InstallState& s, const std::string& version);
StartDecision begin_start(InstallState& s, int max_attempts);
void mark_healthy(InstallState& s, const std::string& version);
// Version folders that may be deleted (everything except current, previous and pending).
std::vector<std::string> removable_versions(const InstallState& s, const std::vector<std::string>& installed);

}  // namespace sb
