#pragma once
// Connects parameter values (ParamStore keys) with the real-time mixer.

#include <string>

#include <nlohmann/json.hpp>

#include "sb/mixer.hpp"
#include "sb/param_store.hpp"

namespace sb {

// Applies one changed value; returns true if the key is one the mixer uses.
bool apply_to_mixer(Mixer& mixer, const std::string& key, const nlohmann::json& value);
// Pushes every mixer-relevant value of the store into the mixer (after configure()).
void sync_mixer(Mixer& mixer, const ParamStore& store);
// Mixer layout from the store: strip/bus counts and channels (strip[].in.channels, bus[].out.channels).
MixerLayout layout_from_store(const ParamStore& store, double sample_rate, int max_block);

}  // namespace sb
