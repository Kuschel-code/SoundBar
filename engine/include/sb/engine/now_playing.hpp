#pragma once
// What is playing on this PC right now (Windows "System Media Transport Controls": Spotify, browsers, players):
// cover, title, artist and position. A background thread polls once a second; json() returns the latest state.
// Without Windows the state is always "not available".

#include <memory>

#include <nlohmann/json.hpp>

namespace sb::engine {

class NowPlaying {
public:
    NowPlaying();
    ~NowPlaying();
    NowPlaying(const NowPlaying&) = delete;
    NowPlaying& operator=(const NowPlaying&) = delete;

    void start();
    void stop();
    // {ok, available, playing, title, artist, app, track, position, duration[, thumb]}; "thumb" (data URI) only when
    // asked for. title/artist/thumb of the last track stay after it stopped, so the display can fade out with content.
    nlohmann::json json(bool with_thumb);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace sb::engine
