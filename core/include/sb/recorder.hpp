#pragma once
// Built-in recorder (architecture.md 5.3, phase 5): the mix thread pushes a bus into a lock-free ring,
// a writer thread streams it to a WAV file (16/24-bit PCM or 32-bit float) and fixes the header on stop.

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sb/rt.hpp"

namespace sb {

enum class SampleFormat { pcm16, pcm24, float32 };
SampleFormat sample_format_from(const std::string& bits);  // "16", "24", "32f"

// Streaming WAV writer (RIFF; sizes patched on close).
class WavWriter {
public:
    ~WavWriter() { close(); }
    bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error);
    void write(const float* interleaved, std::size_t frames);
    void close();
    bool is_open() const { return f_ != nullptr; }
    std::uint64_t frames() const { return frames_; }

private:
    std::FILE* f_ = nullptr;
    int channels_ = 2;
    SampleFormat fmt_ = SampleFormat::pcm24;
    std::uint64_t frames_ = 0;
    std::vector<unsigned char> buf_;
};

class Recorder {
public:
    ~Recorder() { stop(); }
    // Control thread.
    bool start(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error);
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
    WavWriter wav_;
    std::vector<float> map_, drain_;
    std::atomic<bool> active_{false};
    std::atomic<int> in_push_{0};
    std::atomic<std::uint64_t> overruns_{0};
    std::thread writer_;
    mutable std::mutex mutex_;
    std::filesystem::path file_;
    int sample_rate_ = 48000, channels_ = 2;
};

// "SoundBar_{date}_{time}" → "SoundBar_2026-12-05_20-14-03" (local time).
std::string expand_file_pattern(const std::string& pattern);

}  // namespace sb
