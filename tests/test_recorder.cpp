#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "sb/recorder.hpp"

namespace fs = std::filesystem;

namespace {
std::vector<unsigned char> read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
std::uint32_t u32(const std::vector<unsigned char>& b, std::size_t o) {
    return std::uint32_t(b[o]) | (std::uint32_t(b[o + 1]) << 8) | (std::uint32_t(b[o + 2]) << 16) | (std::uint32_t(b[o + 3]) << 24);
}
std::uint16_t u16(const std::vector<unsigned char>& b, std::size_t o) { return static_cast<std::uint16_t>(b[o] | (b[o + 1] << 8)); }
}  // namespace

TEST_CASE("WAV writer: header and samples") {
    const fs::path f = fs::temp_directory_path() / "sb-test-16.wav";
    sb::WavWriter w;
    std::string err;
    REQUIRE(w.open(f, 48000, 2, sb::SampleFormat::pcm16, err));
    std::vector<float> x = {0.5f, -0.5f, 1.5f, -1.5f};  // clipped to ±1
    w.write(x.data(), 2);
    w.close();
    const auto b = read_all(f);
    REQUIRE(b.size() == 44 + 8);
    CHECK(std::string(b.begin(), b.begin() + 4) == "RIFF");
    CHECK(u32(b, 4) == 36 + 8);
    CHECK(u16(b, 20) == 1);       // PCM
    CHECK(u16(b, 22) == 2);       // channels
    CHECK(u32(b, 24) == 48000);
    CHECK(u16(b, 34) == 16);
    CHECK(u32(b, 40) == 8);       // data bytes
    CHECK(static_cast<std::int16_t>(u16(b, 44)) == 16384);
    CHECK(static_cast<std::int16_t>(u16(b, 48)) == 32767);
    fs::remove(f);

    const fs::path g = fs::temp_directory_path() / "sb-test-f32.wav";
    REQUIRE(w.open(g, 44100, 1, sb::SampleFormat::float32, err));
    const float one = 0.25f;
    w.write(&one, 1);
    w.close();
    const auto c = read_all(g);
    REQUIRE(c.size() == 48);
    CHECK(u16(c, 20) == 3);  // IEEE float
    float back = 0;
    std::memcpy(&back, c.data() + 44, 4);
    CHECK(back == 0.25f);
    fs::remove(g);
}

TEST_CASE("Recorder streams from the mix thread to a file") {
    const fs::path f = fs::temp_directory_path() / "sb-test-rec" / "take.wav";
    fs::remove_all(f.parent_path());
    sb::Recorder r;
    std::string err;
    REQUIRE(r.start(f, 48000, 2, sb::SampleFormat::pcm24, err));
    std::vector<float> block(480 * 8, 0.1f);  // 8-channel bus, first 2 channels recorded
    for (int i = 0; i < 100; ++i) r.push(block.data(), 480, 8);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    CHECK(r.recording());
    r.stop();
    CHECK_FALSE(r.recording());
    const auto b = read_all(f);
    CHECK(b.size() == 44 + 48000 * 2 * 3);
    CHECK(u32(b, 40) == 48000 * 2 * 3);
    CHECK(r.overruns() == 0);
    // Pushing after stop does nothing.
    r.push(block.data(), 480, 8);
    fs::remove_all(f.parent_path());

    const std::string name = sb::expand_file_pattern("Take_{date}_{time}");
    CHECK(name.size() == std::string("Take_2026-12-05_20-14-03").size());
    CHECK(name.find(':') == std::string::npos);
}

TEST_CASE("MD5 test vectors") {
    auto hex = [](const std::string& s) {
        sb::Md5 m;
        m.update(reinterpret_cast<const unsigned char*>(s.data()), s.size());
        std::string out;
        for (unsigned char b : m.finish()) {
            const char* d = "0123456789abcdef";
            out += d[b >> 4];
            out += d[b & 15];
        }
        return out;
    };
    CHECK(hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(hex(std::string(1000, 'a')) == "cabe45dcc9ae5b66ba86600cca6b8ba8");
}

// Writes test files that CI checks with the reference decoder (flac -t verifies CRCs and the MD5 of the audio).
TEST_CASE("FLAC, AIFF and BWF writers") {
    const fs::path dir = fs::temp_directory_path();
    std::string err;
    auto signal = [](int frames, int ch, int seed) {
        std::vector<float> x(static_cast<std::size_t>(frames * ch));
        std::uint32_t r = static_cast<std::uint32_t>(seed);
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < ch; ++c) {
                r = r * 1664525u + 1013904223u;
                const float noise = (static_cast<float>(r >> 8) / 16777216.0f - 0.5f) * 0.02f;
                float v = 0.5f * std::sin(0.03f * static_cast<float>(i) * static_cast<float>(c + 1)) + noise;
                if (i > 9000 && i < 12000) v = 0.0f;           // silence: constant subframes
                if (i > 15000 && i < 15100) v = (i % 2) ? 1.5f : -1.5f;  // clipping, square
                x[static_cast<std::size_t>(i * ch + c)] = v;
            }
        return x;
    };
    {
        sb::FlacWriter w;
        REQUIRE(w.open(dir / "sb-test-16.flac", 44100, 2, sb::SampleFormat::pcm16, err));
        const auto x = signal(20000, 2, 1);
        w.write(x.data(), 7000);
        w.write(x.data() + 14000, 13000);  // 20000 frames, last frame 3616 (not a full block)
        CHECK(w.frames() == 20000);
        w.close();
        const auto b = read_all(dir / "sb-test-16.flac");
        REQUIRE(b.size() > 42);
        CHECK(std::string(b.begin(), b.begin() + 4) == "fLaC");
        CHECK(b.size() < 20000u * 2u * 2u);  // smaller than raw PCM
    }
    {
        sb::FlacWriter w;
        REQUIRE(w.open(dir / "sb-test-24.flac", 96000, 1, sb::SampleFormat::float32, err));  // float → 24 bit
        const auto x = signal(10000, 1, 7);
        w.write(x.data(), x.size());
        w.close();
        const auto b = read_all(dir / "sb-test-24.flac");
        REQUIRE(b.size() > 42);
        CHECK(b[4] == 0x80);  // last metadata block, STREAMINFO
    }
    {
        sb::AiffWriter w;
        REQUIRE(w.open(dir / "sb-test.aiff", 48000, 2, sb::SampleFormat::pcm16, err));
        const auto x = signal(100, 2, 3);
        w.write(x.data(), 100);
        w.close();
        const auto b = read_all(dir / "sb-test.aiff");
        REQUIRE(b.size() == 54u + 100u * 4u);
        CHECK(std::string(b.begin(), b.begin() + 4) == "FORM");
        CHECK(std::string(b.begin() + 8, b.begin() + 12) == "AIFF");
        CHECK(b[22] == 0);
        CHECK(b[25] == 100);                    // frames (big endian)
        CHECK(b[28] == 0x40);                   // 48000 Hz as 80-bit extended: 0x400E BB80…
        CHECK(b[29] == 0x0E);
        CHECK(b[30] == 0xBB);
        CHECK(b[31] == 0x80);
    }
    {
        sb::WavWriter w(true);
        REQUIRE(w.open(dir / "sb-test-bwf.wav", 48000, 2, sb::SampleFormat::pcm24, err));
        const auto x = signal(10, 2, 3);
        w.write(x.data(), 10);
        w.close();
        const auto b = read_all(dir / "sb-test-bwf.wav");
        CHECK(std::string(b.begin() + 12, b.begin() + 16) == "bext");
        CHECK(u32(b, 16) == 602u);
        CHECK(u32(b, 4) == b.size() - 8);
        CHECK(u32(b, 12 + 8 + 602 + 24 + 4) == 60u);  // data size: 10 frames × 2 ch × 3 bytes
    }
    CHECK(sb::make_audio_writer("flac") != nullptr);
    CHECK(sb::make_audio_writer("mp3") == nullptr);
}
