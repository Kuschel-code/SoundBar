#pragma once
// What is playing on this PC right now (Windows "System Media Transport Controls": Spotify, browsers, players):
// cover, title, artist and position. A background thread polls once a second; json() returns the latest state.
// Without Windows the state is always "not available".

#include <memory>
#include <string_view>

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
    // The primary session keeps its top-level fields. The sessions array lists each active source without artwork.
    // A track ID selects just that track's thumbnail (data URI).
    nlohmann::json json(bool with_thumb, std::string_view track = {}, bool include_sessions = false);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace sb::engine
