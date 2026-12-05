#include <doctest/doctest.h>

#include <chrono>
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
