#include <doctest/doctest.h>

#include <array>
#include <cstdint>

#include "sb/base64.hpp"
#include "sb/engine/dj.hpp"

TEST_CASE("DJ decks accept complete local PCM uploads and mix to a stereo input") {
    sb::engine::DjDecks dj;
    constexpr int frames = 8000;
    std::array<std::uint8_t, frames * 4> pcm{};
    for (int deck = 0; deck < 2; ++deck) {
        const auto upload = dj.command({{"action", "begin"}, {"deck", deck}, {"frames", frames}, {"sample_rate", frames},
                                        {"title", deck == 0 ? "A" : "B"}, {"bpm", 120}, {"waveform", {0.5}}});
        REQUIRE(upload.at("ok") == true);
        const auto ticket = upload.at("ticket");
        CHECK(dj.command({{"action", "commit"}, {"deck", deck}, {"ticket", ticket}}).at("error") == "file_error");
        for (std::size_t sample = 1; sample < pcm.size(); sample += 2)
            pcm[sample] = static_cast<std::uint8_t>(deck == 0 ? 32 : 64);
        const auto encoded = sb::base64_encode(pcm.data(), pcm.size());
        CHECK(dj.command({{"action", "chunk"}, {"deck", deck}, {"ticket", ticket}, {"offset", 2}, {"pcm", encoded}}).at("ok") == false);
        REQUIRE(dj.command({{"action", "chunk"}, {"deck", deck}, {"ticket", ticket}, {"offset", 0}, {"pcm", encoded}}).at("ok") == true);
        REQUIRE(dj.command({{"action", "commit"}, {"deck", deck}, {"ticket", ticket}}).at("ok") == true);
        CHECK(dj.command({{"action", "commit"}, {"deck", deck}, {"ticket", ticket}}).at("error") == "upload_expired");
        REQUIRE(dj.command({{"action", "play"}, {"deck", deck}}).at("ok") == true);
    }
    REQUIRE(dj.playing());
    std::array<float, 1024> output{};
    dj.command({{"action", "crossfader"}, {"value", -1}});
    dj.render(output.data(), 512, 2, 8000);
    CHECK(output.back() == doctest::Approx(0.25f));
    output.fill(0);
    dj.command({{"action", "crossfader"}, {"value", 1}});
    dj.render(output.data(), 512, 2, 8000);
    CHECK(output.back() == doctest::Approx(0.5f));
    dj.command({{"action", "seek"}, {"deck", 0}, {"seconds", 0.25}});
    dj.command({{"action", "set_cue"}, {"deck", 0}});
    dj.command({{"action", "seek"}, {"deck", 0}, {"seconds", 0.5}});
    const auto cue = dj.command({{"action", "cue"}, {"deck", 0}});
    CHECK(cue.at("decks").at(0).at("seconds").get<double>() == doctest::Approx(0.25));
    CHECK(cue.at("decks").at(0).at("playing") == false);
    dj.clear();
    CHECK_FALSE(dj.playing());
    output.fill(0);
    dj.render(output.data(), 512, 2, 8000);
    CHECK(output.back() == 0);
}
