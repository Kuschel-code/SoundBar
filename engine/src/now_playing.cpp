#include "sb/engine/now_playing.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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

struct NowPlaying::Impl {
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> run{false};
    bool available = false;
    bool active = false;
    bool playing = false;
    std::string title, artist, app, track, thumb;
    double position = 0, duration = 0;
    std::chrono::steady_clock::time_point stamp = std::chrono::steady_clock::now();

#ifdef _WIN32
    std::string thumb_track;  // track the cached cover belongs to
    int thumb_tries = 0;

    static std::string base64(const std::vector<std::uint8_t>& in) {
        static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((in.size() + 2) / 3 * 4);
        for (std::size_t i = 0; i < in.size(); i += 3) {
            const std::uint32_t v = (static_cast<std::uint32_t>(in[i]) << 16) | (i + 1 < in.size() ? static_cast<std::uint32_t>(in[i + 1]) << 8 : 0) |
                                    (i + 2 < in.size() ? in[i + 2] : 0);
            out += t[(v >> 18) & 63];
            out += t[(v >> 12) & 63];
            out += i + 1 < in.size() ? t[(v >> 6) & 63] : '=';
            out += i + 2 < in.size() ? t[v & 63] : '=';
        }
        return out;
    }

    void loop() {
        using namespace winrt::Windows::Media::Control;
        using namespace winrt::Windows::Storage::Streams;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
        }
        GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        while (run.load()) {
            try {
                if (!manager) manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                using Playback = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
                auto playback = [](GlobalSystemMediaTransportControlsSession const& s) {
                    return s ? s.GetPlaybackInfo().PlaybackStatus() : Playback::Closed;
                };
                GlobalSystemMediaTransportControlsSession chosen{nullptr};
                const auto current = manager.GetCurrentSession();
                if (playback(current) == Playback::Playing) {
                    chosen = current;
                } else {
                    for (auto const& s : manager.GetSessions()) {
                        if (playback(s) == Playback::Playing) {
                            chosen = s;
                            break;
                        }
                    }
                }
                if (!chosen && playback(current) == Playback::Paused) chosen = current;
                if (!chosen) {
                    std::lock_guard<std::mutex> lock(mutex);
                    available = true;
                    active = false;
                    playing = false;
                } else {
                    const bool running = playback(chosen) == Playback::Playing;
                    const auto props = chosen.TryGetMediaPropertiesAsync().get();
                    const std::string t = winrt::to_string(props.Title());
                    const std::string a = winrt::to_string(props.Artist());
                    const std::string src = winrt::to_string(chosen.SourceAppUserModelId());
                    const std::string id = std::to_string(std::hash<std::string>{}(t + "\n" + a + "\n" + src));
                    std::string cover;
                    bool fetch = false;
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        if (id != thumb_track) {
                            thumb_track = id;
                            thumb_tries = 0;
                            thumb.clear();
                        }
                        fetch = thumb.empty() && thumb_tries < 6;  // the cover often arrives a moment after the title
                        if (fetch) ++thumb_tries;
                    }
                    if (fetch) {
                        try {
                            if (const auto ref = props.Thumbnail()) {
                                const auto stream = ref.OpenReadAsync().get();
                                const std::uint64_t size = stream.Size();
                                if (size > 0 && size < 3'000'000) {
                                    DataReader reader(stream);
                                    reader.LoadAsync(static_cast<std::uint32_t>(size)).get();
                                    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
                                    reader.ReadBytes(bytes);
                                    std::string mime = winrt::to_string(stream.ContentType());
                                    if (mime.empty()) mime = "image/jpeg";
                                    cover = "data:" + mime + ";base64," + base64(bytes);
                                }
                            }
                        } catch (...) {
                        }
                    }
                    double pos = 0, dur = 0;
                    try {
                        const auto tl = chosen.GetTimelineProperties();
                        pos = std::chrono::duration<double>(tl.Position() - tl.StartTime()).count();
                        dur = std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count();
                        const double age = std::chrono::duration<double>(winrt::clock::now() - tl.LastUpdatedTime()).count();
                        if (running && age > 0 && age < 3600) pos += age;
                        if (dur > 0 && pos > dur) pos = dur;
                    } catch (...) {
                    }
                    std::lock_guard<std::mutex> lock(mutex);
                    available = true;
                    active = true;
                    playing = running;
                    title = t;
                    artist = a;
                    app = src;
                    track = id;
                    if (!cover.empty()) thumb = cover;
                    position = pos < 0 ? 0 : pos;
                    duration = dur < 0 ? 0 : dur;
                    stamp = std::chrono::steady_clock::now();
                }
            } catch (...) {
                manager = nullptr;
                std::lock_guard<std::mutex> lock(mutex);
                available = false;
                active = false;
                playing = false;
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

nlohmann::json NowPlaying::json(bool with_thumb) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    double pos = impl_->position;
    if (impl_->playing) {
        pos += std::chrono::duration<double>(std::chrono::steady_clock::now() - impl_->stamp).count();
        if (impl_->duration > 0 && pos > impl_->duration) pos = impl_->duration;
    }
    nlohmann::json r = {{"ok", true}, {"available", impl_->available}, {"active", impl_->active}, {"playing", impl_->playing}, {"title", impl_->title},
                        {"artist", impl_->artist}, {"app", impl_->app}, {"track", impl_->track}, {"position", pos},
                        {"duration", impl_->duration}, {"has_thumb", !impl_->thumb.empty()}};
    if (with_thumb && !impl_->thumb.empty()) r["thumb"] = impl_->thumb;
    return r;
}

}  // namespace sb::engine
