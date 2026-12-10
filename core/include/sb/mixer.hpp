#pragma once
// Mixer core (architecture.md 5.3/5.4): input strips → matrix (route + gain layer per bus) → buses.
// The control thread sets parameters (atomics) and swaps whole programs for structural changes;
// the mix thread calls process() and never allocates, locks or blocks.

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "sb/dsp.hpp"

namespace sb {

struct MixerLayout {
    double sample_rate = 48000;
    int max_block = 1024;                // largest frames count per process() call
    std::vector<int> strip_channels;     // channels per input strip (1 … 64)
    std::vector<int> bus_channels;       // channels per bus (1 … 64)
    double smooth_ms = 10;               // ramp time for gains (architecture.md 5.5)
};

enum class BusMono : int { off = 0, mono = 1, swap = 2 };

struct StripInsert {
    void* context;
    void (*process)(void*, std::size_t strip, bool after_effects, float*, int frames, int channels);
};

class Mixer {
public:
    Mixer();
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    // Control thread: builds a new program; parameter values of existing strips/buses are kept.
    void configure(const MixerLayout& layout);
    const MixerLayout& layout() const { return layout_; }
    int strips() const { return static_cast<int>(layout_.strip_channels.size()); }
    int buses() const { return static_cast<int>(layout_.bus_channels.size()); }

    // Mix thread. strip_in[s]: interleaved input of strip s (frames × channels) or nullptr = silence;
    // bus_out[b]: interleaved output of bus b or nullptr = not needed. Frames may exceed max_block.
    void process(const float* const* strip_in, float* const* bus_out, int frames, const StripInsert* insert = nullptr);

    // External effects FX1/FX2 (mix thread, around process()): the return (stereo, interleaved) is mixed
    // into the buses by bus[].ret.fx1/fx2; the send is the sum of the strips' send.fx1/fx2 of the last call.
    void set_ext_return(int slot, const float* stereo, int frames);
    const float* ext_send(int slot) const { return slot >= 0 && slot < 2 ? ext_send_[static_cast<std::size_t>(slot)].data() : nullptr; }

    // Control thread setters (out-of-range indices are ignored).
    void set_strip_removed(int s, bool removed);
    void set_bus_removed(int b, bool removed);
    void set_strip_gain(int s, float db);
    void set_strip_mute(int s, bool on);
    void set_strip_solo(int s, bool on);
    void set_strip_mono(int s, bool on);
    void set_route(int s, int b, bool on);
    void set_layer(int s, int b, float db);
    void set_layer_post(int s, int b, bool post);
    void set_bus_gain(int b, float db);
    void set_bus_mute(int b, bool on);
    void set_bus_mono(int b, BusMono mode);
    void set_composite_source(int channel, int source);
    void set_composite_post(bool post);
    // Mix thread, after process() for one block. Fills mapped channels and leaves the rest untouched.
    void patch_composite(float* interleaved, int frames, int channels) const;

    // Channel DSP parameters of the current program (nullptr for an invalid index). Control thread only.
    dsp::StripDspParams* strip_dsp(int s);
    dsp::BusDspParams* bus_dsp(int b);
    // Scene crossfade: all fader, mute and send changes glide over this many frames (−1 = the layout's smoothing).
    void set_ramp_override(int frames) { ramp_override_.store(frames, std::memory_order_relaxed); }
    int ramp_frames_for_ms(double ms) const { return static_cast<int>(ms * layout_.sample_rate / 1000.0); }
    float strip_gain_reduction_db(int s);
    // Loudness in LUFS (momentary 400 ms or short-term 3 s); −144 = silence.
    float strip_lufs(int s, bool short_term);
    float bus_lufs(int b, bool short_term);
    dsp::FxParams* fx();

    // Peak (linear) since the last call, per channel.
    float take_strip_peak(int s, int ch);
    float take_strip_input_peak(int s);
    float take_strip_pre_fader_peak(int s);
    float take_bus_peak(int b, int ch);

    // Frees programs the mix thread no longer uses. Call from the control thread now and then.
    void collect_garbage();
    std::uint64_t generation() const { return generation_; }

    struct Program;

private:
    Program* current() const { return current_.load(std::memory_order_acquire); }

    MixerLayout layout_;
    std::atomic<Program*> current_{nullptr};
    std::atomic<int> ramp_override_{-1};
    std::atomic<std::uint64_t> rt_active_{0};  // generation in use by process(); UINT64_MAX while loading
    std::vector<std::unique_ptr<Program>> retired_;
    std::unique_ptr<Program> owned_;           // the current program (owned here, published through current_)
    std::uint64_t generation_ = 0;
    std::mutex control_mutex_;                 // serializes control-thread calls only
    std::array<std::vector<float>, 2> ext_send_, ext_ret_;  // stereo × max_block (mix thread)
    std::array<int, 2> ext_ret_frames_{{0, 0}};
};

}  // namespace sb
