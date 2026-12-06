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

enum class Protocol : std::uint8_t { audio = 0x00, serial = 0x20, text = 0x40, service = 0x60, frame = 0x80 };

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

// Serial sub-protocol (raw bytes: MIDI or a COM port). The baud rate is sent as an index of the VBAN
// baud table (31250 for MIDI); format_bit 0x10 marks MIDI data.
int baud_index(int baud);
int baud_from_index(int index);
std::string serial_packet(const std::string& stream, std::uint32_t frame, std::string_view bytes, int baud, bool midi);

// FRAME sub-protocol (VBAN revision 13): a large buffer – e.g. a JPG/PNG image of the "VIDEO1" stream –
// split into packets numbered in format_nbs/format_nbc, format_bit = 0x01 first, 0x02 next, 0x04 last
// (one-packet frames carry 0x05). format_SR holds a bit-rate index (9 = 12 Mbps, the VB-Audio default).
std::vector<std::string> frame_packets(const std::string& stream, std::uint32_t frame, std::string_view data, int mbps_index = 9);

// Rebuilds frames per stream; a frame with a missing packet is dropped.
class FrameAssembler {
public:
    // Feeds one packet (the whole UDP datagram). Returns true when `out` holds a complete frame.
    bool feed(const void* packet, std::size_t size, std::string& stream, std::string& out);
private:
    struct Partial {
        std::string data;
        std::uint32_t frame = 0;
        int next = 0;
        bool active = false;
    };
    std::vector<std::pair<std::string, Partial>> streams_;
};

// Parses a packet. Audio samples are converted to float and appended to `audio` (interleaved);
// text payloads go to `text`. nullopt for anything that is not a valid VBAN packet.
// Serial payloads go to `serial` (Header::sample_rate then holds the baud rate).
std::optional<Header> parse(const void* data, std::size_t size, std::vector<float>* audio, std::string* text, std::string* serial = nullptr);

}  // namespace sb::vban
