// AutoEQ / Equalizer APO text files ("Preamp: -6.2 dB", "Filter 1: ON PK Fc 31 Hz Gain -3.2 dB Q 1.41") → EQ cells of a bus.
#include "sb/engine/autoeq.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace sb::engine {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Value after a word like "Fc", "Gain" or "Q" in the list of tokens.
bool value_after(const std::vector<std::string>& tok, const char* word, double& out) {
    for (std::size_t i = 0; i + 1 < tok.size(); ++i) {
        if (lower(tok[i]) != word) continue;
        char* end = nullptr;
        const double v = std::strtod(tok[i + 1].c_str(), &end);
        if (end != tok[i + 1].c_str()) {
            out = v;
            return true;
        }
    }
    return false;
}

const char* type_of(const std::string& code) {
    const std::string c = lower(code);
    if (c == "pk" || c == "peq" || c == "peaking") return "peak";
    if (c == "lsc" || c == "ls" || c == "lowshelf") return "lshelf";
    if (c == "hsc" || c == "hs" || c == "highshelf") return "hshelf";
    if (c == "lp" || c == "lpq") return "lp";
    if (c == "hp" || c == "hpq") return "hp";
    if (c == "no" || c == "notch") return "notch";
    if (c == "bp") return "bp";
    return nullptr;
}

}  // namespace

AutoEq parse_autoeq(const std::string& text) {
    AutoEq r;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::vector<std::string> tok;
        for (std::string w; words >> w;) {
            while (!w.empty() && (w.back() == ':' || w.back() == ',')) w.pop_back();
            tok.push_back(w);
        }
        if (tok.empty()) continue;
        const std::string head = lower(tok[0]);
        if (head == "preamp") {
            double db = 0;
            if (tok.size() > 1) db = std::atof(tok[1].c_str());
            r.preamp_db = db;
        } else if (head == "filter") {
            // Filter 1: ON PK Fc 31 Hz Gain -3.2 dB Q 1.41
            bool on = true;
            const char* type = nullptr;
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const std::string t = lower(tok[i]);
                if (t == "off") on = false;
                if (!type) type = type_of(tok[i]);
            }
            double fc = 0, gain = 0, q = 0;
            if (!type || !value_after(tok, "fc", fc)) continue;
            value_after(tok, "gain", gain);
            if (!value_after(tok, "q", q)) q = std::string(type) == "peak" ? 1.41 : 0.707;
            r.filters.push_back({on, type, std::clamp(fc, 10.0, 24000.0), std::clamp(gain, -36.0, 18.0), std::clamp(q, 0.1, 100.0)});
        }
    }
    return r;
}

}  // namespace sb::engine
