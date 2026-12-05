#include "sb/mixer_binding.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "sb/model.hpp"

namespace sb {
namespace {

float num(const nlohmann::json& v) { return v.is_number() ? v.get<float>() : (v.is_boolean() && v.get<bool>() ? 1.0f : 0.0f); }
bool flag(const nlohmann::json& v) { return v.is_boolean() ? v.get<bool>() : (v.is_number() && v.get<double>() != 0.0); }

BusMono mono_mode(const nlohmann::json& v) {
    if (v.is_string()) {
        const std::string s = v.get<std::string>();
        if (s == "mono") return BusMono::mono;
        if (s == "swap") return BusMono::swap;
    }
    return BusMono::off;
}

int stages_of(const nlohmann::json& v) {
    const int dbo = v.is_string() ? std::atoi(v.get<std::string>().c_str()) : (v.is_number() ? v.get<int>() : 12);
    return std::clamp(dbo / 12, 1, 4);
}

bool apply_eq(dsp::EqParams& eq, const std::string& field, const std::vector<int>& idx, std::size_t at, const nlohmann::json& v) {
    // idx[at] = channel, idx[at + 1] = cell
    if (idx.size() < at + 2) return false;
    const int ch = idx[at], cell = idx[at + 1];
    if (ch < 0 || ch >= dsp::kMaxDspChannels || cell < 0 || cell >= dsp::kMaxEqCells) return true;  // known key, out of DSP range
    auto& c = eq.ch[static_cast<std::size_t>(ch)][static_cast<std::size_t>(cell)];
    if (field == "on") c.on.store(flag(v));
    else if (field == "type") c.type.store(static_cast<int>(dsp::filter_type_from(v.is_string() ? v.get<std::string>().c_str() : "peak")));
    else if (field == "slope") c.stages.store(stages_of(v));
    else if (field == "freq") c.freq.store(num(v));
    else if (field == "gain") c.gain.store(num(v));
    else if (field == "q") c.q.store(num(v));
    else return false;
    if (cell + 1 > eq.cells.load()) eq.cells.store(cell + 1);
    return true;
}

bool apply_strip_dsp(dsp::StripDspParams& d, const std::string& pattern, const std::vector<int>& idx, const nlohmann::json& v) {
    const std::string rest = pattern.substr(std::string("strip[].").size());
    auto& dy = d.dyn;
    if (rest == "in.trim") d.trim.store(num(v));
    else if (rest == "in.phase") d.phase.store(flag(v));
    else if (rest == "pan.x") d.pan_x.store(num(v));
    else if (rest == "limit") d.limit.store(num(v));
    else if (rest == "comp.amount") dy.comp_amount.store(num(v));
    else if (rest == "comp.ratio") dy.comp_ratio.store(num(v));
    else if (rest == "comp.threshold") dy.comp_threshold.store(num(v));
    else if (rest == "comp.attack") dy.comp_attack.store(num(v));
    else if (rest == "comp.release") dy.comp_release.store(num(v));
    else if (rest == "comp.knee") dy.comp_knee.store(num(v));
    else if (rest == "comp.gain_in") dy.comp_gain_in.store(num(v));
    else if (rest == "comp.gain_out") dy.comp_gain_out.store(num(v));
    else if (rest == "comp.makeup") dy.comp_makeup.store(flag(v));
    else if (rest == "gate.amount") dy.gate_amount.store(num(v));
    else if (rest == "gate.threshold") dy.gate_threshold.store(num(v));
    else if (rest == "gate.damping") dy.gate_damping.store(num(v));
    else if (rest == "gate.attack") dy.gate_attack.store(num(v));
    else if (rest == "gate.hold") dy.gate_hold.store(num(v));
    else if (rest == "gate.release") dy.gate_release.store(num(v));
    else if (rest == "eq.on") d.eq.on.store(flag(v));
    else if (rest == "eq.link") d.eq.link.store(flag(v));
    else if (rest.rfind("eq.ch[].cell[].", 0) == 0) return apply_eq(d.eq, rest.substr(15), idx, 1, v);
    else return false;
    return true;
}

bool apply_bus_dsp(dsp::BusDspParams& d, const std::string& pattern, const std::vector<int>& idx, const nlohmann::json& v) {
    const std::string rest = pattern.substr(std::string("bus[].").size());
    if (rest == "limit") d.limit.store(num(v));
    else if (rest == "delay") d.delay_ms.store(num(v));
    else if (rest == "eq.on") d.eq.on.store(flag(v));
    else if (rest.rfind("eq.ch[].cell[].", 0) == 0) return apply_eq(d.eq, rest.substr(15), idx, 1, v);
    else return false;
    return true;
}

const char* const kStripKeys[] = {"gain", "mute", "solo", "mono", "in.trim", "in.phase", "pan.x", "limit",
                                  "comp.amount", "comp.ratio", "comp.threshold", "comp.attack", "comp.release", "comp.knee",
                                  "comp.gain_in", "comp.gain_out", "comp.makeup", "gate.amount", "gate.threshold",
                                  "gate.damping", "gate.attack", "gate.hold", "gate.release", "eq.on", "eq.link"};
const char* const kEqCellKeys[] = {"on", "type", "slope", "freq", "gain", "q"};
const char* const kStripBusKeys[] = {"route", "layer", "layer_post"};
const char* const kBusKeys[] = {"gain", "mute", "mono", "limit", "delay", "eq.on"};

}  // namespace

bool apply_to_mixer(Mixer& m, const std::string& key, const nlohmann::json& v) {
    std::string pattern;
    std::vector<int> idx;
    if (!split_indices(key, pattern, idx) || idx.empty()) return false;
    const int a = idx[0];
    if (pattern == "strip[].gain") m.set_strip_gain(a, num(v));
    else if (pattern == "strip[].mute") m.set_strip_mute(a, flag(v));
    else if (pattern == "strip[].solo") m.set_strip_solo(a, flag(v));
    else if (pattern == "strip[].mono") m.set_strip_mono(a, flag(v));
    else if (pattern == "strip[].route[]" && idx.size() == 2) m.set_route(a, idx[1], flag(v));
    else if (pattern == "strip[].layer[]" && idx.size() == 2) m.set_layer(a, idx[1], num(v));
    else if (pattern == "strip[].layer_post[]" && idx.size() == 2) m.set_layer_post(a, idx[1], flag(v));
    else if (pattern == "bus[].gain") m.set_bus_gain(a, num(v));
    else if (pattern == "bus[].mute") m.set_bus_mute(a, flag(v));
    else if (pattern == "bus[].mono") m.set_bus_mono(a, mono_mode(v));
    else if (pattern.rfind("strip[].", 0) == 0) {
        dsp::StripDspParams* d = m.strip_dsp(a);
        return d != nullptr && apply_strip_dsp(*d, pattern, idx, v);
    } else if (pattern.rfind("bus[].", 0) == 0) {
        dsp::BusDspParams* d = m.bus_dsp(a);
        return d != nullptr && apply_bus_dsp(*d, pattern, idx, v);
    } else return false;
    return true;
}

void sync_mixer(Mixer& m, const ParamStore& store) {
    for (int s = 0; s < m.strips(); ++s) {
        const std::string base = "strip[" + std::to_string(s) + "].";
        for (const char* k : kStripKeys)
            if (auto v = store.get(base + k)) apply_to_mixer(m, base + k, *v);
        for (int b = 0; b < m.buses(); ++b)
            for (const char* k : kStripBusKeys) {
                const std::string key = base + k + "[" + std::to_string(b) + "]";
                if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
            }
    }
    for (int b = 0; b < m.buses(); ++b) {
        const std::string base = "bus[" + std::to_string(b) + "].";
        for (const char* k : kBusKeys)
            if (auto v = store.get(base + k)) apply_to_mixer(m, base + k, *v);
    }
    // EQ cells: 6 cells per channel by default (model _array count), up to the DSP channel limit.
    auto sync_eq = [&](const std::string& prefix, int channels) {
        for (int ch = 0; ch < std::min(channels, dsp::kMaxDspChannels); ++ch)
            for (int cell = 0; cell < 6; ++cell)
                for (const char* k : kEqCellKeys) {
                    const std::string key = prefix + "eq.ch[" + std::to_string(ch) + "].cell[" + std::to_string(cell) + "]." + k;
                    if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
                }
    };
    for (int s = 0; s < m.strips(); ++s) sync_eq("strip[" + std::to_string(s) + "].", m.layout().strip_channels[static_cast<std::size_t>(s)]);
    for (int b = 0; b < m.buses(); ++b) sync_eq("bus[" + std::to_string(b) + "].", m.layout().bus_channels[static_cast<std::size_t>(b)]);
}

MixerLayout layout_from_store(const ParamStore& store, double sample_rate, int max_block) {
    MixerLayout l;
    l.sample_rate = sample_rate;
    l.max_block = max_block;
    for (int s = 0; s < store.counts().strips; ++s) {
        const auto v = store.get("strip[" + std::to_string(s) + "].in.channels");
        l.strip_channels.push_back(v && v->is_number() ? v->get<int>() : 2);
    }
    for (int b = 0; b < store.counts().buses; ++b) {
        const auto v = store.get("bus[" + std::to_string(b) + "].out.channels");
        l.bus_channels.push_back(v && v->is_number() ? v->get<int>() : 8);
    }
    return l;
}

}  // namespace sb
