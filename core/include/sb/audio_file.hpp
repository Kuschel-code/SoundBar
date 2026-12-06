#pragma once
// Audio file writers for the recorder (architecture.md 5.3): WAV, BWF (WAV + bext chunk), AIFF and FLAC
// (own encoder: fixed predictors, Rice coding, MD5 signature). MP3 is written by the engine through
// Windows Media Foundation (engine/src/mp3_writer.cpp) behind the same interface.

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace sb {

enum class SampleFormat { pcm16, pcm24, float32 };
SampleFormat sample_format_from(const std::string& bits);  // "16", "24", "32f"

class AudioFileWriter {
public:
    virtual ~AudioFileWriter() = default;
    virtual bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) = 0;
    virtual void write(const float* interleaved, std::size_t frames) = 0;
    virtual void close() = 0;
    virtual bool is_open() const = 0;
    virtual std::uint64_t frames() const = 0;
    virtual const char* extension() const = 0;  // ".wav", ".flac" …
};

// Streaming WAV writer (RIFF; sizes patched on close). bwf = with a "bext" chunk (Broadcast Wave).
class WavWriter : public AudioFileWriter {
public:
    explicit WavWriter(bool bwf = false) : bwf_(bwf) {}
    ~WavWriter() override { close(); }
    bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) override;
    void write(const float* interleaved, std::size_t frames) override;
    void close() override;
    bool is_open() const override { return f_ != nullptr; }
    std::uint64_t frames() const override { return frames_; }
    const char* extension() const override { return ".wav"; }

private:
    bool bwf_;
    std::FILE* f_ = nullptr;
    int channels_ = 2;
    SampleFormat fmt_ = SampleFormat::pcm24;
    std::uint64_t frames_ = 0;
    long data_size_pos_ = 40;
    std::vector<unsigned char> buf_;
};

// AIFF (big-endian PCM 16/24; float is written as 24 bit).
class AiffWriter : public AudioFileWriter {
public:
    ~AiffWriter() override { close(); }
    bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) override;
    void write(const float* interleaved, std::size_t frames) override;
    void close() override;
    bool is_open() const override { return f_ != nullptr; }
    std::uint64_t frames() const override { return frames_; }
    const char* extension() const override { return ".aiff"; }

private:
    std::FILE* f_ = nullptr;
    int channels_ = 2, bytes_ = 3;
    std::uint64_t frames_ = 0;
    std::vector<unsigned char> buf_;
};

// MD5 (RFC 1321) – FLAC's audio signature.
class Md5 {
public:
    Md5();
    void update(const unsigned char* data, std::size_t size);
    std::array<unsigned char, 16> finish();

private:
    void block(const unsigned char* p);
    std::uint32_t h_[4];
    std::uint64_t len_ = 0;
    unsigned char buf_[64];
    std::size_t fill_ = 0;
};

// FLAC (16 or 24 bit; float input is written as 24 bit). Block size 4096, independent channels.
class FlacWriter : public AudioFileWriter {
public:
    ~FlacWriter() override { close(); }
    bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) override;
    void write(const float* interleaved, std::size_t frames) override;
    void close() override;
    bool is_open() const override { return f_ != nullptr; }
    std::uint64_t frames() const override { return frames_; }
    const char* extension() const override { return ".flac"; }

    static constexpr int kBlock = 4096;

private:
    void encode_frame(int n);
    std::FILE* f_ = nullptr;
    int channels_ = 2, bps_ = 24, rate_ = 48000;
    std::uint64_t frames_ = 0, frame_no_ = 0;
    std::uint32_t min_frame_ = 0xFFFFFF, max_frame_ = 0;
    std::vector<std::int32_t> pending_;  // interleaved, < kBlock frames
    Md5 md5_;
};

// "wav", "bwf", "aiff", "flac"; nullptr for other formats (mp3 comes from the engine).
std::unique_ptr<AudioFileWriter> make_audio_writer(const std::string& format);

}  // namespace sb
