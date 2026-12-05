#pragma once
// Parameter-Register aus dem erzeugten Datenmodell (params.json von model/generate.py).
// Löst kanonische Pfade und Voicemeeter-Namen auf: "strip[0].gain", "Strip(0).Gain", "Strip[1].A1".

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace kw {

struct ParamInfo {
    std::string path;     // kanonisch, z. B. "strip[].gain"
    std::string name;     // deutscher Anzeigename
    std::string type;     // float, int, bool, enum, string, color, path, device
    std::string unit;
    std::string feature;  // wirksamer Funktionsschalter, leer = immer da
    std::string app;      // App, die den Parameter liefert, leer = eingebaut
    int dims = 0;         // Anzahl der Indizes im Pfad
    nlohmann::json def;
    std::optional<std::pair<double, double>> range;  // Standardbereich
    std::optional<std::pair<double, double>> hard;   // Expertenbereich (technische Grenze)
    double step = 0;
    std::vector<std::string> values;      // Enum-Schlüssel in Reihenfolge
    std::map<double, std::string> special;  // Sonderwerte außerhalb des Bereichs
    std::vector<double> allowed;          // nur diese Werte (leer = alle im Bereich)
};

struct Resolved {
    const ParamInfo* param = nullptr;
    std::vector<int> index;         // ein Index je Dimension, außen → innen
    std::optional<int> enum_value;  // bei Namen wie "Bus[0].Mode.Amix"
};

class Registry {
public:
    static Registry from_json(std::string_view params_json);
    static Registry from_file(const std::filesystem::path& params_json);

    std::size_t size() const { return params_.size(); }
    const std::vector<ParamInfo>& params() const { return params_; }
    const ParamInfo* find(std::string_view canonical_path) const;
    std::optional<Resolved> resolve(std::string_view name) const;

    // Begrenzt einen Zahlenwert auf den Standard- oder Expertenbereich; Sonderwerte bleiben.
    // nullopt: kein Zahlenparameter oder Wert nicht erlaubt (allowed).
    std::optional<double> clamp(const ParamInfo& p, double value, bool expert) const;

private:
    struct Alias {
        std::size_t param = 0;
        std::optional<int> fixed_index;
        std::optional<int> enum_value;
    };
    std::vector<ParamInfo> params_;
    std::map<std::string, std::size_t, std::less<>> by_path_;  // klein geschrieben
    std::map<std::string, Alias, std::less<>> by_alias_;        // klein geschrieben
};

// "Strip(0).EQ.channel[1]" → Muster "strip[].eq.channel[]" und Indizes {0, 1}. false bei Syntaxfehler.
bool split_indices(std::string_view name, std::string& pattern, std::vector<int>& index);

}  // namespace kw
