#pragma once
// Soundboard app: pads that play WAV files into a channel of the mixer. The control thread loads sounds and queues
// commands; the mix thread only reads them (try-lock, never blocks).

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/audio_file.hpp"

namespace sb::engine {

struct PadSound {
    std::vector<float> frames;  // interleaved stereo at the engine rate
    float gain = 1.0f;          // level matching measured on load
    std::string error;
};

struct PadSettings {
    std::string file, mode = "restart";
    float gain_db = 0;
    int fade_out_ms = 30, fade_in_ms = 0;
    int choke = 0;
};

// Receives PCM from a browser decoder and writes one managed WAV off the audio thread.
class PadUpload {
public:
    ~PadUpload() { reset(); }
    bool open(const std::filesystem::path& directory, int pad, std::string title, int rate, std::size_t frames);
    bool write(std::size_t offset, std::string_view pcm);
    std::optional<std::filesystem::path> finish();
    void reset();
    std::uint64_t ticket() const { return writer_ ? number_ : 0; }
    int pad() const { return pad_; }
    const std::string& title() const { return title_; }

private:
    std::unique_ptr<WavWriter> writer_;
    std::filesystem::path file_;
    std::uint64_t number_ = 0;
    std::size_t frames_ = 0;
    int pad_ = -1;
    std::string title_;
};

class Soundboard {
public:
    static constexpr int kPads = 64;
    static constexpr int kMaxVoices = 32;

    void set_rate(int rate) { rate_ = rate; }
    // Control thread: decode a file (WAV PCM 8/16/24/32, float; any rate/channels) to stereo at the engine rate.
    std::shared_ptr<const PadSound> load(const std::filesystem::path& file, bool peak_match, double target_peak_db);
    // replace = false keeps the sound that is loaded and only updates the settings.
    void set_pad(int pad, std::shared_ptr<const PadSound> sound, const PadSettings& settings, bool replace);
    void play(int pad);
    void stop(int pad);
    void stop_all();
    void forget_pads();
    void set_master_db(float db) { master_.store(std::pow(10.0f, db / 20.0f)); }
    void set_max_voices(int n) { max_voices_.store(std::clamp(n, 1, kMaxVoices)); }
    nlohmann::json status();

    // Mix thread: adds the sound of all voices to interleaved `dst`.
    bool active() const { return any_.load(std::memory_order_relaxed); }
    void mix_add(float* dst, int frames, int channels);

private:
    struct Voice {
        std::shared_ptr<const PadSound> sound;
        std::size_t pos = 0;
        int pad = -1;
        float gain = 1.0f;
        int fade_in_left = 0, fade_in_total = 0, fade_out_left = -1, fade_out_total = 0;
        bool loop = false;
    };
    struct Command {
        enum Kind { play, stop, stop_all } kind = play;
        int pad = -1;
    };
    void apply(const Command& c);

    int rate_ = 48000;
    std::mutex mutex_;                              // guards pads_ and queue_ (mix thread uses try_lock)
    std::array<std::shared_ptr<const PadSound>, kPads> sounds_;
    std::array<PadSettings, kPads> settings_;
    std::vector<Command> queue_;
    std::array<Voice, kMaxVoices> voices_{};        // mix thread only
    std::array<std::atomic<bool>, kPads> playing_{};
    std::atomic<bool> any_{false};
    std::atomic<float> master_{1.0f};
    std::atomic<int> max_voices_{8};
};

}  // namespace sb::engine
