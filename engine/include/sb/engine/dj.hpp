#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace sb::engine {

// The control thread builds uploads off the audio path. The mixer only reads completed tracks.
class DjDecks {
public:
    nlohmann::json command(const nlohmann::json& request);
    nlohmann::json status(bool include_waveform = false);
    void clear();
    bool playing() const { return playing_.load(std::memory_order_relaxed); }
    void render(float* samples, int frames, int channels, int rate);

private:
    struct Track {
        std::vector<std::int16_t> pcm;
        std::vector<float> waveform;
        std::string title;
        double bpm = 0;
        int rate = 44100;
    };
    struct Upload {
        Track track;
        std::size_t sample_count = 0;
        std::uint64_t ticket = 0;
    };
    struct Deck {
        Track track;
        double position = 0, speed = 1, cue = 0;
        float volume = 1, gain = 0;
        bool playing = false;
    };
    nlohmann::json upload(const nlohmann::json& request, std::size_t deck, const std::string& action);
    nlohmann::json status_locked(bool include_waveform) const;
    void update_playing();

    std::mutex mutex_;
    std::array<Upload, 2> uploads_;
    std::array<Deck, 2> decks_;
    std::atomic<bool> playing_{false};
    std::uint64_t next_ticket_ = 0;
    double crossfader_ = 0;
};

}  // namespace sb::engine
