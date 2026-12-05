#include "sb/midi.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

namespace sb {
namespace {

bool truthy(const nlohmann::json& v) {
    if (v.is_boolean()) return v.get<bool>();
    if (v.is_number()) return v.get<double>() != 0.0;
    return false;
}

// Message value as 0 … 1 (pitch bend uses 14 bits).
double norm(const MidiMessage& m) {
    if (m.type() == 0xE0) return ((m.data2 << 7) | m.data1) / 16383.0;
    if (m.type() == 0x80) return 0.0;
    return m.data2 / 127.0;
}

bool matches(const MidiBinding& b, const MidiMessage& m) {
    int t = m.type();
    if (t == 0x80) t = 0x90;  // note off belongs to the note binding
    if (t != b.type || m.channel() != b.channel) return false;
    return t == 0xE0 || m.data1 == b.number;
}

}  // namespace

const char* midi_mode_name(MidiMode m) {
    switch (m) {
        case MidiMode::absolute: return "absolute";
        case MidiMode::toggle: return "toggle";
        case MidiMode::momentary: return "momentary";
        case MidiMode::push_to_talk: return "ptt";
    }
    return "absolute";
}

std::optional<MidiMode> midi_mode_from(const std::string& s) {
    if (s == "absolute") return MidiMode::absolute;
    if (s == "toggle") return MidiMode::toggle;
    if (s == "momentary") return MidiMode::momentary;
    if (s == "ptt") return MidiMode::push_to_talk;
    return std::nullopt;
}

nlohmann::json MidiBinding::to_json() const {
    return {{"type", type == 0xB0 ? "cc" : type == 0x90 ? "note" : "pitch"}, {"channel", channel}, {"number", number},
            {"target", target}, {"mode", midi_mode_name(mode)}, {"min", min}, {"max", max}};
}

std::optional<MidiBinding> MidiBinding::from_json(const nlohmann::json& j) {
    if (!j.is_object()) return std::nullopt;
    MidiBinding b;
    const std::string t = j.value("type", std::string("cc"));
    b.type = t == "note" ? 0x90 : t == "pitch" ? 0xE0 : t == "cc" ? 0xB0 : -1;
    b.channel = j.value("channel", 0);
    b.number = j.value("number", 0);
    b.target = j.value("target", std::string());
    const auto mode = midi_mode_from(j.value("mode", std::string("absolute")));
    b.min = j.value("min", 0.0);
    b.max = j.value("max", 1.0);
    if (b.type < 0 || !mode || b.target.empty() || b.channel < 0 || b.channel > 15 || b.number < 0 || b.number > 127) return std::nullopt;
    b.mode = *mode;
    return b;
}

nlohmann::json MidiMap::to_json() const {
    nlohmann::json a = nlohmann::json::array();
    for (const auto& b : bindings_) a.push_back(b.to_json());
    return {{"format", 1}, {"bindings", a}};
}

MidiMap MidiMap::from_json(const nlohmann::json& j) {
    MidiMap m;
    if (j.is_object() && j.contains("bindings") && j["bindings"].is_array())
        for (const auto& b : j["bindings"])
            if (auto x = MidiBinding::from_json(b)) m.bindings_.push_back(*x);
    return m;
}

void MidiMap::learn(const std::string& target, MidiMode mode, double min, double max) {
    MidiBinding b;
    b.target = target;
    b.mode = mode;
    b.min = min;
    b.max = max;
    learn_ = b;
}

std::vector<MidiAction> MidiMap::handle(const MidiMessage& m, const std::function<nlohmann::json(const std::string&)>& current) {
    std::vector<MidiAction> out;
    const int type = m.type();
    if (type != 0xB0 && type != 0x90 && type != 0x80 && type != 0xE0) return out;
    if (learn_) {
        if (type == 0x80 || (type == 0x90 && m.data2 == 0)) return out;  // learn on the press
        MidiBinding b = *learn_;
        b.type = type;
        b.channel = m.channel();
        b.number = type == 0xE0 ? 0 : m.data1;
        // One binding per control: replace an older one.
        bindings_.erase(std::remove_if(bindings_.begin(), bindings_.end(),
                                       [&](const MidiBinding& x) { return x.type == b.type && x.channel == b.channel && x.number == b.number; }),
                        bindings_.end());
        bindings_.push_back(b);
        learn_.reset();
        return out;
    }
    const bool pressed = !(type == 0x80 || (type == 0x90 && m.data2 == 0)) && norm(m) > 0;
    for (const auto& b : bindings_) {
        if (!matches(b, m)) continue;
        switch (b.mode) {
            case MidiMode::absolute: {
                const double v = b.min + (b.max - b.min) * norm(m);
                out.push_back({b.target, std::round(v * 100.0) / 100.0});
                break;
            }
            case MidiMode::toggle:
                if (pressed) out.push_back({b.target, !truthy(current(b.target))});
                break;
            case MidiMode::momentary:
                out.push_back({b.target, pressed});
                break;
            case MidiMode::push_to_talk:  // pressed = unmuted (target is a mute)
                out.push_back({b.target, !pressed});
                break;
        }
    }
    return out;
}

std::vector<MidiMessage> MidiMap::feedback(const std::string& key, const nlohmann::json& value, int on_value, int off_value) const {
    std::vector<MidiMessage> out;
    for (const auto& b : bindings_) {
        if (b.target != key) continue;
        int v7;
        if (value.is_boolean() || b.mode != MidiMode::absolute) {
            v7 = truthy(value) ? on_value : off_value;
        } else if (value.is_number()) {
            const double span = b.max - b.min;
            const double x = span != 0 ? (value.get<double>() - b.min) / span : 0;
            v7 = static_cast<int>(std::lround(std::clamp(x, 0.0, 1.0) * 127));
        } else {
            continue;
        }
        if (b.type == 0xE0) {
            const int v14 = v7 * 16383 / 127;
            out.push_back({static_cast<std::uint8_t>(0xE0 | b.channel), static_cast<std::uint8_t>(v14 & 0x7F), static_cast<std::uint8_t>(v14 >> 7)});
        } else {
            out.push_back({static_cast<std::uint8_t>(b.type | b.channel), static_cast<std::uint8_t>(b.number), static_cast<std::uint8_t>(v7)});
        }
    }
    return out;
}

}  // namespace sb
