#include "sb/engine/dj.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "sb/base64.hpp"

namespace sb::engine {
namespace {
using Json = nlohmann::json;
constexpr std::size_t kMaxSamples = 64000000;  // 128 MB PCM per deck or upload
constexpr std::size_t kMaxChunk = 524288;      // Base64 characters, below the WebSocket frame limit

Json failure(const char* code) { return {{"ok", false}, {"error", code}}; }
double bounded(const Json& request, const char* key, double lo, double hi, double fallback) {
    const double value = request.value(key, fallback);
    return std::isfinite(value) ? std::clamp(value, lo, hi) : fallback;
}
}  // namespace

Json DjDecks::upload(const Json& req, std::size_t index, const std::string& action) {
    auto& data = uploads_[index];
    if (action == "begin") {
        const auto frames = req.value("frames", std::int64_t{0});
        const int rate = req.value("sample_rate", 0);
        auto title = req.value("title", std::string{});
        const auto peaks = req.value("waveform", Json::array());
        if (rate < 8000 || rate > 96000 || frames <= 0 || frames > rate * 720LL ||
            frames > static_cast<std::int64_t>(kMaxSamples / 2) ||
            title.size() > 512 || !peaks.is_array() || peaks.size() > 256)
            return failure("file_limit");
        Upload next;
        next.track.title = std::move(title);
        next.track.rate = rate;
        next.track.bpm = bounded(req, "bpm", 0, 300, 0);
        for (const auto& value : peaks) {
            if (!value.is_number() || !std::isfinite(value.get<float>())) return failure("file_error");
            next.track.waveform.push_back(std::clamp(value.get<float>(), 0.0f, 1.0f));
        }
        next.sample_count = static_cast<std::size_t>(frames) * 2;
        next.ticket = ++next_ticket_;
        data = {};
        next.track.pcm.reserve(next.sample_count);
        data = std::move(next);
        return {{"ok", true}, {"ticket", data.ticket}};
    }

    if (data.ticket == 0 || req.value("ticket", std::uint64_t{0}) != data.ticket) return failure("upload_expired");
    if (action == "cancel") {
        data = {};
        return {{"ok", true}};
    }
    if (action == "chunk") {
        const auto encoded = req.value("pcm", std::string{});
        if (encoded.empty() || encoded.size() > kMaxChunk ||
            req.value("offset", kMaxSamples) != data.track.pcm.size())
            return failure("file_error");
        const auto bytes = base64_decode(encoded);
        if (!bytes || bytes->empty() || bytes->size() % 4 != 0 ||
            bytes->size() / 2 > data.sample_count - data.track.pcm.size())
            return failure("file_error");
        for (std::size_t i = 0; i < bytes->size(); i += 2) {
            const auto v = static_cast<std::uint16_t>((*bytes)[i] | (static_cast<unsigned>((*bytes)[i + 1]) << 8));
            data.track.pcm.push_back(std::bit_cast<std::int16_t>(v));
        }
        return {{"ok", true}};
    }
    if (data.track.pcm.size() != data.sample_count) return failure("file_error");

    Deck next;
    next.track = std::move(data.track);
    data = {};
    {
        std::lock_guard lock(mutex_);
        std::swap(decks_[index], next);
        update_playing();
    }
    return status(true);
}

Json DjDecks::command(const Json& req) {
    const auto action = req.value("action", std::string("status"));
    if (action == "status") return status(req.value("waveform", false));
    if (action == "crossfader") {
        std::lock_guard lock(mutex_);
        crossfader_ = bounded(req, "value", -1, 1, 0);
        return status_locked(false);
    }
    const int deck_index = req.value("deck", -1);
    if (deck_index < 0 || deck_index >= static_cast<int>(decks_.size())) return failure("file_error");
    const auto index = static_cast<std::size_t>(deck_index);
    if (action == "begin" || action == "chunk" || action == "commit" || action == "cancel") return upload(req, index, action);
    Deck old;
    std::lock_guard lock(mutex_);
    auto& deck = decks_[index];
    const auto frames = static_cast<double>(deck.track.pcm.size() / 2);
    if (action == "eject") std::swap(deck, old);
    else if (action == "volume") deck.volume = static_cast<float>(bounded(req, "value", 0, 1, 1));
    else if (frames == 0) return failure("deck_empty");
    else if (action == "play") {
        if (deck.position >= frames) deck.position = 0;
        deck.playing = true;
    } else if (action == "pause") deck.playing = false;
    else if (action == "seek") deck.position = bounded(req, "seconds", 0, frames / deck.track.rate, 0) * deck.track.rate;
    else if (action == "set_cue") deck.cue = std::min(deck.position, frames - 1);
    else if (action == "cue") { deck.position = deck.cue; deck.playing = false; }
    else if (action == "speed") deck.speed = bounded(req, "value", 0.5, 1.5, 1);
    else if (action == "bpm") deck.track.bpm = bounded(req, "value", 0, 300, 0);
    else return failure("file_error");
    update_playing();
    return status_locked(action == "eject");
}

Json DjDecks::status(bool include_waveform) {
    std::lock_guard lock(mutex_);
    return status_locked(include_waveform);
}

Json DjDecks::status_locked(bool include_waveform) const {
    Json list = Json::array();
    for (const auto& deck : decks_) {
        const auto& track = deck.track;
        Json row = {{"title", track.title}, {"playing", deck.playing}, {"bpm", track.bpm}, {"speed", deck.speed},
                    {"seconds", deck.position / track.rate}, {"duration", static_cast<double>(track.pcm.size() / 2) / track.rate},
                    {"cue", deck.cue / track.rate}, {"volume", deck.volume}};
        if (include_waveform) row["waveform"] = track.waveform;
        list.push_back(std::move(row));
    }
    return {{"ok", true}, {"decks", std::move(list)}, {"crossfader", crossfader_}};
}

void DjDecks::update_playing() {
    playing_.store(decks_[0].playing || decks_[1].playing, std::memory_order_relaxed);
}

void DjDecks::clear() {
    std::array<Deck, 2> old;
    {
        std::lock_guard lock(mutex_);
        decks_.swap(old);
        crossfader_ = 0;
        update_playing();
    }
    uploads_ = {};
}

void DjDecks::render(float* samples, int frames, int channels, int rate) {
    if (!playing()) return;
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;
    constexpr double half_pi = 1.5707963267948966;
    const double angle = (crossfader_ + 1) * 0.5 * half_pi;
    const std::array weights{std::cos(angle), std::sin(angle)};
    const float smoothing = static_cast<float>(300.0 / rate);
    for (std::size_t d = 0; d < decks_.size(); ++d) {
        auto& deck = decks_[d];
        if (!deck.playing) { deck.gain = 0; continue; }
        const auto& source = deck.track.pcm;
        const auto count = source.size() / 2;
        const auto end = static_cast<double>(count);
        const double step = deck.speed * deck.track.rate / rate;
        const float target = static_cast<float>(weights[d]) * deck.volume;
        for (int i = 0; i < frames && deck.position < end; ++i) {
            const auto cursor = static_cast<std::size_t>(deck.position);
            const auto next = std::min(cursor + 1, count - 1);
            const auto blend = static_cast<float>(deck.position - static_cast<double>(cursor));
            deck.gain += (target - deck.gain) * smoothing;
            const float scale = deck.gain / 32768.0f;
            const float l = std::lerp(static_cast<float>(source[2 * cursor]), static_cast<float>(source[2 * next]), blend) * scale;
            const float r = std::lerp(static_cast<float>(source[2 * cursor + 1]), static_cast<float>(source[2 * next + 1]), blend) * scale;
            samples[i * channels] += channels == 1 ? (l + r) * 0.5f : l;
            if (channels > 1) samples[i * channels + 1] += r;
            deck.position += step;
        }
        if (deck.position >= end) {
            deck.playing = false;
            deck.position = end;
        }
    }
    update_playing();
}

}  // namespace sb::engine
