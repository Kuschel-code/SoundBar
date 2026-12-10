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
    if (rest == "send.reverb") d.send_reverb.store(num(v));
    else if (rest == "send.delay") d.send_delay.store(num(v));
    else if (rest == "send.reverb_post") d.post_reverb.store(flag(v));
    else if (rest == "send.delay_post") d.post_delay.store(flag(v));
    else if (rest == "send.fx1") d.send_ext[0].store(num(v));
    else if (rest == "send.fx2") d.send_ext[1].store(num(v));
    else if (rest == "send.fx1_post") d.post_ext[0].store(flag(v));
    else if (rest == "send.fx2_post") d.post_ext[1].store(flag(v));
    else if (rest == "in.trim") d.trim.store(num(v));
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
    else if (rest == "ip_color.x") d.tone.color_x.store(num(v));
    else if (rest == "ip_color.y") d.tone.color_y.store(num(v));
    else if (rest == "ip_mod.x") d.tone.mod_x.store(num(v));
    else if (rest == "ip_mod.y") d.tone.mod_y.store(num(v));
    else if (rest == "voice.on") d.tone.voice_on.store(flag(v));
    else if (rest == "voice.pitch") d.tone.voice_pitch.store(num(v));
    else if (rest == "voice.formant") d.tone.voice_formant.store(num(v));
    else if (rest == "voice.drywet") d.tone.voice_drywet.store(num(v));
    else if (rest == "eq3.bass") d.tone.eq3_bass.store(num(v));
    else if (rest == "eq3.mid") d.tone.eq3_mid.store(num(v));
    else if (rest == "eq3.treble") d.tone.eq3_treble.store(num(v));
    else if (rest == "eq3.bass_freq") d.tone.eq3_bass_f.store(num(v));
    else if (rest == "eq3.mid_freq") d.tone.eq3_mid_f.store(num(v));
    else if (rest == "eq3.treble_freq") d.tone.eq3_treble_f.store(num(v));
    else if (rest == "karaoke.mode") {
        const std::string m = v.is_string() ? v.get<std::string>() : "off";
        d.tone.karaoke.store(m == "k_m" ? 1 : m == "k_1" ? 2 : m == "k_2" ? 3 : m == "k_v" ? 4 : 0);
    } else if (rest == "karaoke.low_hz") d.tone.kar_low.store(num(v));
    else if (rest == "karaoke.high_hz") d.tone.kar_high.store(num(v));
    else if (rest == "deesser.on") d.tools.deess_on.store(flag(v));
    else if (rest == "deesser.freq") d.tools.deess_freq.store(num(v));
    else if (rest == "deesser.threshold") d.tools.deess_threshold.store(num(v));
    else if (rest == "deesser.reduction") d.tools.deess_reduction.store(num(v));
    else if (rest == "expander.on") d.tools.exp_on.store(flag(v));
    else if (rest == "expander.threshold") d.tools.exp_threshold.store(num(v));
    else if (rest == "expander.ratio") d.tools.exp_ratio.store(num(v));
    else if (rest == "expander.attack") d.tools.exp_attack.store(num(v));
    else if (rest == "expander.release") d.tools.exp_release.store(num(v));
    else if (rest == "exciter.amount") d.tools.exc_amount.store(num(v));
    else if (rest == "exciter.freq") d.tools.exc_freq.store(num(v));
    else if (rest == "exciter.harmonics") {
        const std::string m = v.is_string() ? v.get<std::string>() : "even";
        d.tools.exc_harmonics.store(m == "odd" ? 0 : m == "both" ? 2 : 1);
    } else if (rest == "saturation.drive") d.tools.sat_drive.store(num(v));
    else if (rest == "saturation.mix") d.tools.sat_mix.store(num(v));
    else if (rest == "saturation.kind") {
        const std::string m = v.is_string() ? v.get<std::string>() : "tape";
        d.tools.sat_kind.store(m == "tube" ? 1 : m == "soft" ? 2 : 0);
    } else if (rest == "duck.on") d.tools.duck_on.store(flag(v));
    else if (rest == "duck.source") {
        // "1" … "n" = number of the trigger strip (counted over all strips); empty = none
        const int n = v.is_string() ? std::atoi(v.get<std::string>().c_str()) : (v.is_number() ? v.get<int>() : 0);
        d.tools.duck_source.store(n >= 1 ? n - 1 : -1);
    } else if (rest == "duck.depth") d.tools.duck_depth.store(num(v));
    else if (rest == "duck.threshold") d.tools.duck_threshold.store(num(v));
    else if (rest == "duck.attack") d.tools.duck_attack.store(num(v));
    else if (rest == "duck.hold") d.tools.duck_hold.store(num(v));
    else if (rest == "duck.release") d.tools.duck_release.store(num(v));
    else if (rest == "ai_denoise.on") d.tools.denoise_on.store(flag(v));
    else if (rest == "ai_denoise.mode") d.tools.denoise_voice.store(v == "voice");
    else if (rest == "ai_denoise.amount") d.tools.denoise_amount.store(num(v));
    else if (rest == "loudnorm.on") d.tools.loud_on.store(flag(v));
    else if (rest == "loudnorm.target") d.tools.loud_target.store(num(v));
    else if (rest == "loudnorm.max_gain") d.tools.loud_max_gain.store(num(v));
    else if (rest == "loudnorm.speed") {
        const std::string m = v.is_string() ? v.get<std::string>() : "slow";
        d.tools.loud_speed.store(m == "fast" ? 2 : m == "medium" ? 1 : 0);
    } else return false;
    return true;
}

bool apply_bus_dsp(dsp::BusDspParams& d, const std::string& pattern, const std::vector<int>& idx, const nlohmann::json& v) {
    const std::string rest = pattern.substr(std::string("bus[].").size());
    if (rest == "limit") d.limit.store(num(v));
    else if (rest == "ret.reverb") d.ret_reverb.store(num(v));
    else if (rest == "ret.delay") d.ret_delay.store(num(v));
    else if (rest == "ret.fx1") d.ret_ext[0].store(num(v));
    else if (rest == "ret.fx2") d.ret_ext[1].store(num(v));
    else if (rest == "delay") d.delay_ms.store(num(v));
    else if (rest == "mode") d.mode.store(static_cast<int>(dsp::bus_mode_from(v.is_string() ? v.get<std::string>().c_str() : "normal")));
    else if (rest == "eq.on") d.eq.on.store(flag(v));
    else if (rest.rfind("eq.ch[].cell[].", 0) == 0) return apply_eq(d.eq, rest.substr(15), idx, 1, v);
    else if (rest == "hrtf.on") d.tools.hrtf_on.store(flag(v));
    else if (rest == "hrtf.room") d.tools.hrtf_room.store(num(v));
    else if (rest == "crossfeed.on") d.tools.crossfeed_on.store(flag(v));
    else if (rest == "crossfeed.level") d.tools.crossfeed_level.store(num(v));
    else if (rest == "crossfeed.cutoff") d.tools.crossfeed_cutoff.store(num(v));
    else if (rest == "type") d.tools.shaker.store(v.is_string() && v.get<std::string>() == "shaker");
    else if (rest == "shaker.lowpass") d.tools.shaker_lowpass.store(num(v));
    else if (rest == "shaker.slope") d.tools.shaker_stages.store(stages_of(v));
    else if (rest == "shaker.comp") d.tools.shaker_comp.store(num(v));
    else if (rest == "shaker.delay") d.tools.shaker_delay.store(num(v));
    else if (rest == "autoeq.preamp") d.tools.preamp.store(num(v));
    else return false;
    return true;
}

const char* const kStripKeys[] = {"removed", "gain", "mute", "solo", "mono", "in.trim", "in.phase", "pan.x", "limit",
                                  "comp.amount", "comp.ratio", "comp.threshold", "comp.attack", "comp.release", "comp.knee",
                                  "comp.gain_in", "comp.gain_out", "comp.makeup", "gate.amount", "gate.threshold",
                                  "gate.damping", "gate.attack", "gate.hold", "gate.release", "eq.on", "eq.link",
                                  "send.reverb", "send.delay", "send.reverb_post", "send.delay_post", "send.fx1", "send.fx2",
                                  "send.fx1_post", "send.fx2_post",
                                  "ip_color.x", "ip_color.y", "ip_mod.x", "ip_mod.y", "voice.on", "voice.pitch", "voice.formant",
                                  "voice.drywet", "eq3.bass", "eq3.mid", "eq3.treble", "eq3.bass_freq", "eq3.mid_freq",
                                  "eq3.treble_freq", "karaoke.mode", "karaoke.low_hz", "karaoke.high_hz",
                                  "deesser.on", "deesser.freq", "deesser.threshold", "deesser.reduction", "expander.on",
                                  "expander.threshold", "expander.ratio", "expander.attack", "expander.release", "exciter.amount",
                                  "exciter.freq", "exciter.harmonics", "saturation.drive", "saturation.mix", "saturation.kind",
                                  "duck.on", "duck.source", "duck.depth", "duck.threshold", "duck.attack", "duck.hold", "duck.release",
                                  "loudnorm.on", "loudnorm.target", "loudnorm.max_gain", "loudnorm.speed", "ai_denoise.on", "ai_denoise.mode", "ai_denoise.amount"};
const char* const kEqCellKeys[] = {"on", "type", "slope", "freq", "gain", "q"};
const char* const kStripBusKeys[] = {"route", "layer", "layer_post"};
const char* const kBusKeys[] = {"removed", "gain", "mute", "mono", "limit", "delay", "eq.on", "ret.reverb", "ret.delay", "mode", "ret.fx1", "ret.fx2",
                                "crossfeed.on", "crossfeed.level", "crossfeed.cutoff", "hrtf.on", "hrtf.room", "type", "shaker.lowpass", "shaker.slope",
                                "shaker.comp", "shaker.delay", "autoeq.preamp"};

bool apply_fx(dsp::FxParams& f, const std::string& pattern, const std::vector<int>& idx, const nlohmann::json& v) {
    if (pattern == "fx.reverb.on") f.rev_on.store(flag(v));
    else if (pattern == "fx.reverb.bypass") f.rev_on.store(!flag(v));
    else if (pattern == "fx.reverb.predelay") f.rev_predelay.store(num(v));
    else if (pattern == "fx.reverb.decay") f.rev_decay.store(num(v));
    else if (pattern == "fx.reverb.drywet") f.rev_drywet.store(num(v));
    else if (pattern == "fx.reverb.eq_low") f.rev_low.store(num(v));
    else if (pattern == "fx.reverb.eq_high") f.rev_high.store(num(v));
    else if (pattern == "fx.delay.on") f.dly_on.store(flag(v));
    else if (pattern == "fx.delay.feedback") f.dly_feedback.store(num(v));
    else if (pattern == "fx.delay.lpf") f.dly_lpf.store(num(v));
    else if (pattern == "fx.delay.hpf") f.dly_hpf.store(num(v));
    else if (pattern == "fx.delay.mode") f.dly_mode.store(v.is_string() && v.get<std::string>() == "mbcomp" ? 1 : 0);
    else if (pattern == "fx.mbcomp.link") {
        const std::string m = v.is_string() ? v.get<std::string>() : "none";
        f.mb_link.store(m == "all" ? 2 : m == "adjacent" ? 1 : 0);
    } else if (pattern == "fx.mbcomp.xover[].freq" && !idx.empty() && idx[0] >= 0 && idx[0] < 4) {
        f.mb_xover[static_cast<std::size_t>(idx[0])].store(num(v));
    } else if (pattern.rfind("fx.mbcomp.band[].", 0) == 0 && !idx.empty() && idx[0] >= 0 && idx[0] < 5) {
        auto& b = f.bands[static_cast<std::size_t>(idx[0])];
        const std::string field = pattern.substr(17);
        if (field == "gain_in") b.gain_in.store(num(v));
        else if (field == "threshold") b.threshold.store(num(v));
        else if (field == "ratio") b.ratio.store(num(v));
        else if (field == "attack") b.attack.store(num(v));
        else if (field == "release") b.release.store(num(v));
        else if (field == "knee") b.knee.store(num(v));
        else if (field == "gain_out") b.gain_out.store(num(v));
        else if (field == "limit") b.limit.store(num(v));
        else if (field == "distortion") b.distortion.store(num(v));
        else return false;
    }
    else if (pattern.rfind("fx.delay.tap[].", 0) == 0 && !idx.empty() && idx[0] >= 0 && idx[0] < dsp::kMaxTaps) {
        auto& tp = f.taps[static_cast<std::size_t>(idx[0])];
        const std::string field = pattern.substr(15);
        if (field == "on") tp.on.store(flag(v));
        else if (field == "time") tp.time.store(num(v));
        else if (field == "gain") tp.gain.store(num(v));
        else if (field == "pan") tp.pan.store(num(v));
        else return false;
    } else return false;
    return true;
}

const char* const kFxKeys[] = {"fx.reverb.on", "fx.reverb.predelay", "fx.reverb.decay", "fx.reverb.drywet", "fx.reverb.eq_low",
                               "fx.reverb.eq_high", "fx.delay.on", "fx.delay.feedback", "fx.delay.lpf", "fx.delay.hpf", "fx.delay.mode",
                               "fx.mbcomp.link"};

}  // namespace

bool apply_to_mixer(Mixer& m, const std::string& key, const nlohmann::json& v) {
    std::string pattern;
    std::vector<int> idx;
    if (!split_indices(key, pattern, idx)) return false;
    if (pattern.rfind("fx.", 0) == 0) {
        dsp::FxParams* f = m.fx();
        return f != nullptr && apply_fx(*f, pattern, idx, v);
    }
    if (pattern == "engine.composite.post") {
        m.set_composite_post(flag(v));
        return true;
    }
    if (idx.empty()) return false;
    const int a = idx[0];
    if (pattern == "engine.composite.ch[].source") m.set_composite_source(a, static_cast<int>(num(v)));
    else if (pattern == "strip[].removed") m.set_strip_removed(a, flag(v));
    else if (pattern == "bus[].removed") m.set_bus_removed(a, flag(v));
    else if (pattern == "strip[].gain") m.set_strip_gain(a, num(v));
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
    for (const auto& key : store.expand("engine.composite"))
        if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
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
    for (const char* k : kFxKeys)
        if (auto v = store.get(k)) apply_to_mixer(m, k, *v);
    for (int i = 0; i < dsp::kMaxTaps; ++i)
        for (const char* f : {"on", "time", "gain", "pan"}) {
            const std::string key = "fx.delay.tap[" + std::to_string(i) + "]." + f;
            if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
        }
    for (int i = 0; i < 4; ++i) {
        const std::string key = "fx.mbcomp.xover[" + std::to_string(i) + "].freq";
        if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
    }
    for (int i = 0; i < 5; ++i)
        for (const char* f : {"gain_in", "threshold", "ratio", "attack", "release", "knee", "gain_out", "limit", "distortion"}) {
            const std::string key = "fx.mbcomp.band[" + std::to_string(i) + "]." + f;
            if (auto v = store.get(key)) apply_to_mixer(m, key, *v);
        }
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
