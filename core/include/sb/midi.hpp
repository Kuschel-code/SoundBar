#pragma once
// MIDI mapping (architecture.md 7.6): controller messages → parameter values, learn mode, feedback to the
// controller (LEDs, motor faders). Transport-free; the engine feeds messages from WinMM.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace sb {

struct MidiMessage {
    std::uint8_t status = 0, data1 = 0, data2 = 0;
    int type() const { return status & 0xF0; }     // 0x90 note on, 0x80 note off, 0xB0 CC, 0xE0 pitch bend
    int channel() const { return status & 0x0F; }
};

enum class MidiMode { absolute, toggle, momentary, push_to_talk };

struct MidiBinding {
    int type = 0xB0;     // 0xB0 CC, 0x90 note, 0xE0 pitch bend
    int channel = 0;     // 0 … 15
    int number = 0;      // CC or note number (ignored for pitch bend)
    std::string target;  // parameter key, e.g. "strip[0].gain"
    MidiMode mode = MidiMode::absolute;
    double min = 0, max = 1;  // value range the controller covers (absolute mode)

    nlohmann::json to_json() const;
    static std::optional<MidiBinding> from_json(const nlohmann::json& j);
};

struct MidiAction {
    std::string key;
    nlohmann::json value;
};

class MidiMap {
public:
    void set_bindings(std::vector<MidiBinding> b) { bindings_ = std::move(b); }
    const std::vector<MidiBinding>& bindings() const { return bindings_; }
    nlohmann::json to_json() const;
    static MidiMap from_json(const nlohmann::json& j);

    // Learn: the next CC/note/pitch message is bound to `target` (range and mode as given).
    void learn(const std::string& target, MidiMode mode, double min, double max);
    bool learning() const { return learn_.has_value(); }
    void cancel_learn() { learn_.reset(); }

    // Translates a message into parameter changes. `current` returns the current value of a key (for toggle).
    std::vector<MidiAction> handle(const MidiMessage& m, const std::function<nlohmann::json(const std::string&)>& current);

    // Feedback for a changed parameter: messages to send back to the controller.
    std::vector<MidiMessage> feedback(const std::string& key, const nlohmann::json& value, int on_value = 127, int off_value = 0) const;

private:
    std::vector<MidiBinding> bindings_;
    std::optional<MidiBinding> learn_;
};

const char* midi_mode_name(MidiMode m);
std::optional<MidiMode> midi_mode_from(const std::string& s);

}  // namespace sb
