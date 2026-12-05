#include "sb/mixer_binding.hpp"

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

const char* const kStripKeys[] = {"gain", "mute", "solo", "mono"};
const char* const kStripBusKeys[] = {"route", "layer", "layer_post"};
const char* const kBusKeys[] = {"gain", "mute", "mono"};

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
    else return false;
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
