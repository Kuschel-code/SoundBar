#include "sb/engine/now_playing.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "sb/base64.hpp"

#ifdef _WIN32
#pragma warning(push, 0)
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#pragma warning(pop)
#endif

namespace sb::engine {
namespace {
using Clock = std::chrono::steady_clock;

struct MediaState {
    bool playing = false;
    std::string title, artist, app, track;
    double position = 0, duration = 0;
    Clock::time_point stamp = Clock::now();
    std::shared_ptr<const std::string> cover;

    nlohmann::json json(Clock::time_point now, bool with_thumb) const {
        double pos = position;
        if (playing) pos += std::chrono::duration<double>(now - stamp).count();
        if (duration > 0) pos = std::min(pos, duration);
        nlohmann::json r = {{"active", !track.empty()}, {"playing", playing}, {"title", title}, {"artist", artist},
                            {"app", app}, {"track", track}, {"position", pos}, {"duration", duration}, {"has_thumb", cover != nullptr}};
        if (with_thumb && cover) r["thumb"] = *cover;
        return r;
    }
};

#ifdef _WIN32
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;

struct Artwork {
    std::shared_ptr<const std::string> cover;
    int tries = 0;
};

void read_cover(const GlobalSystemMediaTransportControlsSessionMediaProperties& props, Artwork& artwork) {
    if (artwork.cover || artwork.tries >= 6) return;
    ++artwork.tries;
    try {
        const auto ref = props.Thumbnail();
        if (!ref) return;
        const auto stream = ref.OpenReadAsync().get();
        const std::uint64_t size = stream.Size();
        if (size == 0 || size >= 3'000'000) return;
        DataReader reader(stream);
        if (reader.LoadAsync(static_cast<std::uint32_t>(size)).get() != size) return;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        reader.ReadBytes(bytes);
        std::string mime = winrt::to_string(stream.ContentType());
        if (mime.empty()) mime = "image/jpeg";
        if (!mime.starts_with("image/")) return;
        artwork.cover = std::make_shared<const std::string>("data:" + mime + ";base64," + base64_encode(bytes.data(), bytes.size()));
    } catch (...) {
    }
}

void read_position(const GlobalSystemMediaTransportControlsSession& session, MediaState& state) {
    try {
        const auto tl = session.GetTimelineProperties();
        double pos = std::chrono::duration<double>(tl.Position() - tl.StartTime()).count();
        const double age = std::chrono::duration<double>(winrt::clock::now() - tl.LastUpdatedTime()).count();
        if (state.playing && age > 0 && age < 3600) pos += age;
        state.position = std::max(0.0, pos);
        state.duration = std::max(0.0, std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count());
        state.stamp = Clock::now();
    } catch (...) {
    }
}
#endif
}  // namespace

struct NowPlaying::Impl {
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> run{false};
    bool available = false;
    std::vector<MediaState> states;
    MediaState last_primary;

#ifdef _WIN32
    void loop() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
            return;
        }
        struct Apartment {
            ~Apartment() { winrt::uninit_apartment(); }
        } apartment;
        GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        std::unordered_map<std::string, Artwork> last_art;
        while (run.load()) {
            try {
                if (!manager) manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                using Playback = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
                using Session = GlobalSystemMediaTransportControlsSession;
                struct PlayingSession { Session session; bool playing; };
                std::vector<PlayingSession> candidates;
                const auto current = manager.GetCurrentSession();
                const auto add = [&](const Session& session) {
                    if (!session) return;
                    try {
                        const auto info = session.GetPlaybackInfo();
                        if (!info) return;
                        const auto status = info.PlaybackStatus();
                        if (status == Playback::Playing || status == Playback::Paused)
                            candidates.push_back({session, status == Playback::Playing});
                    } catch (...) {
                        // The source can close its session while Windows is enumerating it.
                    }
                };
                add(current);
                for (const auto& session : manager.GetSessions()) {
                    if (session != current) add(session);
                }
                std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
                    return a.playing > b.playing;
                });

                std::vector<MediaState> next;
                std::unordered_set<std::string> sources;
                std::unordered_map<std::string, Artwork> next_art;
                for (const auto& candidate : candidates) {
                    if (!run.load() || next.size() >= 24) break;
                    try {
                        const auto& session = candidate.session;
                        MediaState state;
                        state.app = winrt::to_string(session.SourceAppUserModelId());
                        if (state.app.empty() || sources.contains(state.app)) continue;
                        const auto props = session.TryGetMediaPropertiesAsync().get();
                        if (!props) continue;
                        state.title = winrt::to_string(props.Title());
                        state.artist = winrt::to_string(props.Artist());
                        if (state.title.empty() && state.artist.empty()) continue;
                        state.playing = candidate.playing;
                        state.track = std::to_string(std::hash<std::string>{}(state.app + "\n" + state.title + "\n" + state.artist));
                        read_position(session, state);
                        Artwork artwork;
                        if (const auto it = last_art.find(state.track); it != last_art.end()) artwork = it->second;
                        read_cover(props, artwork);
                        state.cover = artwork.cover;
                        next_art.emplace(state.track, std::move(artwork));
                        sources.insert(state.app);
                        next.push_back(std::move(state));
                    } catch (...) {
                        // A failed media query does not hide the other playing apps.
                    }
                }
                last_art = std::move(next_art);
                std::lock_guard<std::mutex> lock(mutex);
                available = true;
                if (!next.empty()) {
                    last_primary = next.front();
                    last_primary.playing = false;
                }
                states = std::move(next);
            } catch (...) {
                manager = nullptr;
                last_art.clear();
                std::lock_guard<std::mutex> lock(mutex);
                available = false;
                states.clear();
            }
            for (int i = 0; i < 10 && run.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
#endif
};

NowPlaying::NowPlaying() : impl_(std::make_unique<Impl>()) {}
NowPlaying::~NowPlaying() { stop(); }

void NowPlaying::start() {
#ifdef _WIN32
    if (impl_->run.exchange(true)) return;
    impl_->thread = std::thread([this] { impl_->loop(); });
#endif
}

void NowPlaying::stop() {
    impl_->run.store(false);
    if (impl_->thread.joinable()) impl_->thread.join();
}

nlohmann::json NowPlaying::json(bool with_thumb, std::string_view track, bool include_sessions) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!track.empty()) {
        const auto it = std::find_if(impl_->states.begin(), impl_->states.end(), [&](const MediaState& state) {
            return state.track == track;
        });
        nlohmann::json r = {{"ok", true}, {"track", std::string(track)}};
        if (with_thumb && it != impl_->states.end() && it->cover) r["thumb"] = *it->cover;
        return r;
    }
    const auto now = Clock::now();
    const bool active = !impl_->states.empty();
    auto r = (active ? impl_->states.front() : impl_->last_primary).json(now, with_thumb);
    r["ok"] = true;
    r["available"] = impl_->available;
    r["active"] = active;
    if (include_sessions) {
        auto sessions = nlohmann::json::array();
        for (const auto& state : impl_->states) sessions.push_back(state.json(now, false));
        r["sessions"] = std::move(sessions);
    }
    return r;
}

}  // namespace sb::engine
