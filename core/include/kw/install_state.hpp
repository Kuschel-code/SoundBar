#pragma once
// Installationszustand mit automatischem Rollback (docs/architektur.md 11.3).
//
// Ablauf: Der Updater installiert eine neue Version in app-<v>/ und trägt sie als "pending" ein.
// Der Starter ruft vor jedem Start begin_start(): pending wird gestartet, bis max_attempts Starts
// ohne Meldung "gesund" vergangen sind – dann geht es zurück zur letzten gesunden Version.
// Die Anwendung ruft nach health_s Sekunden ohne Fehler mark_healthy().

#include <string>
#include <string_view>
#include <vector>

namespace kw {

struct InstallState {
    std::string current;   // letzte gesunde Version
    std::string previous;  // gesunde Version davor (für "Zurück zur Vorversion")
    std::string pending;   // neu installiert, noch nicht gesund
    int attempts = 0;      // Starts von pending ohne Gesund-Meldung
    std::vector<std::string> failed;  // zurückgerollte Versionen (werden nicht erneut angeboten)

    static InstallState parse(std::string_view json);  // wirft kw::Error
    std::string to_json() const;
};

struct StartDecision {
    std::string version;       // diese Version starten
    bool rolled_back = false;  // pending wurde gerade verworfen
    std::string failed_version;
};

void install_pending(InstallState& s, const std::string& version);
StartDecision begin_start(InstallState& s, int max_attempts);
void mark_healthy(InstallState& s, const std::string& version);
// Versionsordner, die gelöscht werden dürfen (alles außer current, previous und pending).
std::vector<std::string> removable_versions(const InstallState& s, const std::vector<std::string>& installed);

}  // namespace kw
