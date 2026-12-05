#pragma once
// VBAN packets (architecture.md 7.5), compatible with the open VBAN specification:
// 28-byte header 'VBAN' | format_SR (rate index + sub-protocol) | nbs-1 | nbc-1 | format_bit | name[16] | frame,
// payload ≤ 1436 bytes. Audio, text (remote commands) and serial/MIDI sub-protocols.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sb/recorder.hpp"  // SampleFormat

namespace sb::vban {

constexpr std::size_t kHeaderSize = 28;
constexpr std::size_t kMaxPayload = 1436;
constexpr int kMaxSamples = 256;

enum class Protocol : std::uint8_t { audio = 0x00, serial = 0x20, text = 0x40, service = 0x60 };

// Index of a sample rate in the VBAN table, or -1 if the rate cannot be expressed.
int rate_index(int sample_rate);
int rate_from_index(int index);

struct Header {
    Protocol protocol = Protocol::audio;
    int sample_rate = 48000;   // audio only
    int samples = 0;           // frames in the packet (audio)
    int channels = 0;          // audio
    SampleFormat format = SampleFormat::pcm16;
    std::string stream;        // up to 16 characters
    std::uint32_t frame = 0;
};

// Builds one audio packet from interleaved floats (frames ≤ max_frames_per_packet()).
std::string audio_packet(const std::string& stream, int sample_rate, int channels, SampleFormat fmt, std::uint32_t frame,
                         const float* samples, int frames);
// Largest number of frames that fits into one packet for this layout.
int max_frames_per_packet(int channels, SampleFormat fmt);
// Text packet (UTF-8), e.g. remote commands.
std::string text_packet(const std::string& stream, std::uint32_t frame, std::string_view text);

// Parses a packet. Audio samples are converted to float and appended to `audio` (interleaved);
// text payloads go to `text`. nullopt for anything that is not a valid VBAN packet.
std::optional<Header> parse(const void* data, std::size_t size, std::vector<float>* audio, std::string* text);

}  // namespace sb::vban
