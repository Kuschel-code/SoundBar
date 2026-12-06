#pragma once
// Reads AutoEQ / Equalizer APO parametric EQ files (headphone correction curves).

#include <string>
#include <vector>

namespace sb::engine {

struct AutoEqFilter {
    bool on = true;
    std::string type;  // peak, lshelf, hshelf, lp, hp, notch, bp
    double freq = 1000, gain = 0, q = 1.41;
};

struct AutoEq {
    double preamp_db = 0;
    std::vector<AutoEqFilter> filters;
};

AutoEq parse_autoeq(const std::string& text);

}  // namespace sb::engine
