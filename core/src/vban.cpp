#include "sb/vban.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sb::vban {
namespace {

constexpr int kRates[] = {6000,  12000,  24000,  48000, 96000, 192000, 384000, 8000,   16000,  32000, 64000,
                          128000, 256000, 512000, 11025, 22050, 44100,  88200,  176400, 352800, 705600};
constexpr std::uint8_t kDataInt16 = 0x01, kDataInt24 = 0x02, kDataFloat32 = 0x04;

int bytes_of(SampleFormat f) { return f == SampleFormat::pcm16 ? 2 : f == SampleFormat::pcm24 ? 3 : 4; }
std::uint8_t datatype_of(SampleFormat f) { return f == SampleFormat::pcm16 ? kDataInt16 : f == SampleFormat::pcm24 ? kDataInt24 : kDataFloat32; }

std::string header(Protocol p, int sr_index, int nbs, int nbc, std::uint8_t bit, const std::string& stream, std::uint32_t frame) {
    std::string h(kHeaderSize, '\0');
    h[0] = 'V'; h[1] = 'B'; h[2] = 'A'; h[3] = 'N';
    h[4] = static_cast<char>((sr_index & 0x1F) | static_cast<int>(p));
    h[5] = static_cast<char>(nbs & 0xFF);
    h[6] = static_cast<char>(nbc & 0xFF);
    h[7] = static_cast<char>(bit);
    std::memcpy(&h[8], stream.data(), std::min<std::size_t>(stream.size(), 16));
    for (int i = 0; i < 4; ++i) h[static_cast<std::size_t>(24 + i)] = static_cast<char>((frame >> (8 * i)) & 0xFF);
    return h;
}

}  // namespace

int rate_index(int sample_rate) {
    for (int i = 0; i < 21; ++i)
        if (kRates[i] == sample_rate) return i;
    return -1;
}

int rate_from_index(int index) { return index >= 0 && index < 21 ? kRates[index] : 0; }

int max_frames_per_packet(int channels, SampleFormat fmt) {
    const int per = std::max(1, channels) * bytes_of(fmt);
    return std::clamp(static_cast<int>(kMaxPayload) / per, 1, kMaxSamples);
}

std::string audio_packet(const std::string& stream, int sample_rate, int channels, SampleFormat fmt, std::uint32_t frame,
                         const float* x, int frames) {
    frames = std::clamp(frames, 1, max_frames_per_packet(channels, fmt));
    std::string p = header(Protocol::audio, std::max(0, rate_index(sample_rate)), frames - 1, channels - 1, datatype_of(fmt), stream, frame);
    const std::size_t n = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels);
    for (std::size_t i = 0; i < n; ++i) {
        const float v = std::clamp(x[i], -1.0f, 1.0f);
        if (fmt == SampleFormat::float32) {
            char b[4];
            std::memcpy(b, &x[i], 4);
            p.append(b, 4);
        } else if (fmt == SampleFormat::pcm16) {
            const auto s = static_cast<std::int16_t>(std::lrint(v * 32767.0f));
            p += static_cast<char>(s & 0xFF);
            p += static_cast<char>((s >> 8) & 0xFF);
        } else {
            const auto s = static_cast<std::int32_t>(std::lrint(static_cast<double>(v) * 8388607.0));
            p += static_cast<char>(s & 0xFF);
            p += static_cast<char>((s >> 8) & 0xFF);
            p += static_cast<char>((s >> 16) & 0xFF);
        }
    }
    return p;
}

std::string text_packet(const std::string& stream, std::uint32_t frame, std::string_view text) {
    // Text sub-protocol: format_bit 0x10 = UTF-8; nbs/nbc carry no meaning here.
    std::string p = header(Protocol::text, 0, 0, 0, 0x10, stream, frame);
    p.append(text.substr(0, kMaxPayload));
    return p;
}

namespace {
constexpr int kBauds[] = {0,      110,    150,    300,    600,    1200,   2400,    4800,    9600,    14400,   19200,   31250,  38400,
                          57600,  115200, 128000, 230400, 250000, 256000, 460800, 921600, 1000000, 1500000, 2000000, 3000000};
}

int baud_index(int baud) {
    for (int i = 0; i < static_cast<int>(sizeof kBauds / sizeof kBauds[0]); ++i)
        if (kBauds[i] == baud) return i;
    return -1;
}
int baud_from_index(int index) { return index >= 0 && index < static_cast<int>(sizeof kBauds / sizeof kBauds[0]) ? kBauds[index] : 0; }

std::string serial_packet(const std::string& stream, std::uint32_t frame, std::string_view bytes, int baud, bool midi) {
    const int bi = baud_index(midi ? 31250 : baud);
    std::string p = header(Protocol::serial, bi < 0 ? 0 : bi, 0, 0, midi ? 0x10 : 0x00, stream, frame);
    p.append(bytes.substr(0, kMaxPayload));
    return p;
}

std::vector<std::string> frame_packets(const std::string& stream, std::uint32_t frame, std::string_view data, int mbps_index) {
    std::vector<std::string> out;
    const std::size_t n = data.empty() ? 1 : (data.size() + kMaxPayload - 1) / kMaxPayload;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint8_t type = 0;
        if (i == 0) type |= 0x01;
        if (i + 1 == n) type |= 0x04;
        if (type == 0) type = 0x02;
        const auto idx = static_cast<int>(i & 0xFFFF);
        std::string p = header(Protocol::frame, mbps_index, idx & 0xFF, (idx >> 8) & 0xFF, type, stream, frame);
        p.append(data.substr(i * kMaxPayload, kMaxPayload));
        out.push_back(std::move(p));
    }
    return out;
}

bool FrameAssembler::feed(const void* packet, std::size_t size, std::string& stream, std::string& out) {
    const auto* b = static_cast<const unsigned char*>(packet);
    if (size < kHeaderSize || std::memcmp(b, "VBAN", 4) != 0 || (b[4] & 0xE0) != static_cast<int>(Protocol::frame)) return false;
    const char* name = reinterpret_cast<const char*>(b + 8);
    stream.assign(name, strnlen(name, 16));
    const int idx = b[5] | (b[6] << 8);
    const int type = b[7] & 0x07;
    const std::uint32_t frame = std::uint32_t(b[24]) | (std::uint32_t(b[25]) << 8) | (std::uint32_t(b[26]) << 16) | (std::uint32_t(b[27]) << 24);
    Partial* p = nullptr;
    for (auto& [s, part] : streams_)
        if (s == stream) p = &part;
    if (p == nullptr) {
        if (streams_.size() >= 16) streams_.erase(streams_.begin());
        streams_.emplace_back(stream, Partial{});
        p = &streams_.back().second;
    }
    if (type & 0x01) {  // first packet: a new frame starts
        p->data.clear();
        p->frame = frame;
        p->next = 0;
        p->active = true;
    }
    if (!p->active || frame != p->frame || idx != (p->next & 0xFFFF)) {
        p->active = false;  // missing or foreign packet: drop the frame
        return false;
    }
    p->data.append(reinterpret_cast<const char*>(b + kHeaderSize), size - kHeaderSize);
    ++p->next;
    if (p->data.size() > 64u * 1024 * 1024) {
        p->active = false;
        return false;
    }
    if (type & 0x04) {
        p->active = false;
        out = std::move(p->data);
        p->data.clear();
        return true;
    }
    return false;
}

std::optional<Header> parse(const void* data, std::size_t size, std::vector<float>* audio, std::string* text, std::string* serial) {
    const auto* b = static_cast<const unsigned char*>(data);
    if (size < kHeaderSize || std::memcmp(b, "VBAN", 4) != 0 || size > kHeaderSize + kMaxPayload) return std::nullopt;
    Header h;
    h.protocol = static_cast<Protocol>(b[4] & 0xE0);
    const char* name = reinterpret_cast<const char*>(b + 8);
    h.stream.assign(name, strnlen(name, 16));
    h.frame = std::uint32_t(b[24]) | (std::uint32_t(b[25]) << 8) | (std::uint32_t(b[26]) << 16) | (std::uint32_t(b[27]) << 24);
    const unsigned char* payload = b + kHeaderSize;
    const std::size_t len = size - kHeaderSize;
    if (h.protocol == Protocol::text) {
        if (text != nullptr) text->assign(reinterpret_cast<const char*>(payload), len);
        return h;
    }
    if (h.protocol == Protocol::serial) {
        h.sample_rate = baud_from_index(b[4] & 0x1F);
        if (serial != nullptr) serial->assign(reinterpret_cast<const char*>(payload), len);
        return h;
    }
    if (h.protocol != Protocol::audio) return h;
    h.sample_rate = rate_from_index(b[4] & 0x1F);
    h.samples = b[5] + 1;
    h.channels = b[6] + 1;
    const std::uint8_t dt = b[7] & 0x07;
    if ((b[7] & 0xF0) != 0) return std::nullopt;  // codecs other than PCM are not supported
    if (dt == kDataInt16) h.format = SampleFormat::pcm16;
    else if (dt == kDataInt24) h.format = SampleFormat::pcm24;
    else if (dt == kDataFloat32) h.format = SampleFormat::float32;
    else return std::nullopt;
    const std::size_t n = static_cast<std::size_t>(h.samples) * static_cast<std::size_t>(h.channels);
    if (h.sample_rate == 0 || len != n * static_cast<std::size_t>(bytes_of(h.format))) return std::nullopt;
    if (audio != nullptr) {
        const std::size_t start = audio->size();
        audio->resize(start + n);
        float* o = audio->data() + start;
        for (std::size_t i = 0; i < n; ++i) {
            if (h.format == SampleFormat::pcm16) {
                const auto s = static_cast<std::int16_t>(payload[2 * i] | (payload[2 * i + 1] << 8));
                o[i] = static_cast<float>(s) / 32768.0f;
            } else if (h.format == SampleFormat::pcm24) {
                std::int32_t s = payload[3 * i] | (payload[3 * i + 1] << 8) | (payload[3 * i + 2] << 16);
                if (s & 0x800000) s |= ~0xFFFFFF;
                o[i] = static_cast<float>(s) / 8388608.0f;
            } else {
                std::memcpy(&o[i], payload + 4 * i, 4);
            }
        }
    }
    return h;
}

}  // namespace sb::vban
