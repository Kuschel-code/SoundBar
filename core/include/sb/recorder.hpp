#pragma once
// Built-in recorder (architecture.md 5.3, phase 5): the mix thread pushes a bus into a lock-free ring,
// a writer thread streams it to a file (WAV, BWF, AIFF, FLAC; MP3 from the engine) and finishes it on stop.

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sb/audio_file.hpp"
#include "sb/rt.hpp"

namespace sb {

class Recorder {
public:
    ~Recorder() { stop(); }
    // Control thread.
    bool start(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error);  // WAV
    bool start(std::unique_ptr<AudioFileWriter> writer, const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt,
               std::string& error);
    void stop();
    bool recording() const { return active_.load(); }
    double seconds() const;
    std::uint64_t overruns() const { return overruns_.load(); }
    std::filesystem::path file() const;

    // Mix thread: maps the source channels onto the recorder's channels.
    void push(const float* interleaved, int frames, int src_channels);

private:
    void writer_loop();

    AudioRing ring_;
    std::unique_ptr<AudioFileWriter> out_;
    std::vector<float> map_, drain_;
    std::atomic<bool> active_{false};
    std::atomic<int> in_push_{0};
    std::atomic<std::uint64_t> overruns_{0};
    std::thread writer_;
    mutable std::mutex mutex_;
    std::filesystem::path file_;
    int sample_rate_ = 48000, channels_ = 2;
    std::atomic<double> elapsed_{0.0};
};

// "SoundBar_{date}_{time}" → "SoundBar_2026-12-05_20-14-03" (local time).
std::string expand_file_pattern(const std::string& pattern);

}  // namespace sb
