#pragma once
// Fehler der Kern-Funktionen (Datei, Format, Signatur, Plan). Nie im Echtzeitpfad.

#include <stdexcept>
#include <string>

namespace kw {

class Error : public std::runtime_error {
public:
    explicit Error(const std::string& what) : std::runtime_error(what) {}
};

}  // namespace kw
