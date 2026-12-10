#include "sb/engine/soundboard.hpp"

#include <algorithm>
#include <cmath>
#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>

#include "sb/base64.hpp"
#include "sb/dsp.hpp"
#include "sb/platform.hpp"
#include "sb/sha256.hpp"

namespace sb::engine {
namespace {

std::uint32_t rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }
std::uint16_t rd16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

}  // namespace

bool PadUpload::open(const std::filesystem::path& directory, int pad, std::string title, int rate, std::size_t frames) {
    if (rate < 8000 || rate > 96000 || frames == 0 || frames > static_cast<std::size_t>(rate) * 180 ||
        title.empty() || title.size() > 512 || pad < 0 || pad >= Soundboard::kPads) return false;
    reset();
    std::array<std::uint8_t, 16> random{};
    if (!secure_random(random.data(), random.size())) return false;
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) return false;
    file_ = directory / ("pad-" + std::to_string(pad) + "-" + to_hex(random.data(), random.size()) + ".partial");
    writer_ = std::make_unique<WavWriter>();
    std::string error;
    if (!writer_->open(file_, rate, 2, SampleFormat::pcm16, error)) { reset(); return false; }
    ++number_;
    title_ = std::move(title);
    frames_ = frames;
    pad_ = pad;
    return true;
}

bool PadUpload::write(std::size_t offset, std::string_view pcm) {
    if (!writer_ || offset != writer_->frames() || pcm.empty() || pcm.size() > 524288) return false;
    const auto bytes = base64_decode(pcm);
    if (!bytes || bytes->empty() || bytes->size() % 4 != 0 || bytes->size() / 4 > frames_ - offset) return false;
    std::vector<float> samples(bytes->size() / 2);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto value = rd16(bytes->data() + i * 2);
        samples[i] = static_cast<float>(std::bit_cast<std::int16_t>(value)) / 32768.0f;
    }
    const auto written = samples.size() / 2;
    writer_->write(samples.data(), written);
    return writer_->frames() == offset + written;
}

std::optional<std::filesystem::path> PadUpload::finish() {
    if (!writer_ || writer_->frames() != frames_) return std::nullopt;
    writer_.reset();
    std::error_code ec;
    const auto size = std::filesystem::file_size(file_, ec);
    if (ec || size < 44 + frames_ * 4) { reset(); return std::nullopt; }
    auto destination = file_;
    destination.replace_extension(".wav");
    std::filesystem::rename(file_, destination, ec);
    if (ec) { reset(); return std::nullopt; }
    file_.clear();
    return destination;
}

void PadUpload::reset() {
    writer_.reset();
    if (!file_.empty()) {
        std::error_code ec;
        std::filesystem::remove(file_, ec);
        file_.clear();
    }
}

std::shared_ptr<const PadSound> Soundboard::load(const std::filesystem::path& file, bool peak_match, double target_peak_db) {
    auto out = std::make_shared<PadSound>();
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        out->error = "cannot read the file";
        return out;
    }
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
        out->error = "soundboard_file_error";
        return out;
    }
    int format = 0, channels = 0, bits = 0, rate = 0;
    const unsigned char* data = nullptr;
    std::size_t data_size = 0;
    for (std::size_t p = 12; p + 8 <= d.size();) {
        const std::uint32_t size = rd32(&d[p + 4]);
        const std::size_t body = p + 8;
        if (std::memcmp(&d[p], "fmt ", 4) == 0 && body + 16 <= d.size()) {
            format = rd16(&d[body]);
            channels = rd16(&d[body + 2]);
            rate = static_cast<int>(rd32(&d[body + 4]));
            bits = rd16(&d[body + 14]);
            if (format == 0xFFFE && size >= 26 && body + 26 <= d.size()) format = rd16(&d[body + 24]);  // extensible: sub-format
        } else if (std::memcmp(&d[p], "data", 4) == 0) {
            data = &d[body];
            data_size = std::min<std::size_t>(size, d.size() - body);
            break;
        }
        p = body + size + (size & 1);
    }
    if (data == nullptr || channels < 1 || channels > 8 || rate < 8000 || (format != 1 && format != 3)) {
        out->error = "unsupported WAV (PCM or float, up to 8 channels)";
        return out;
    }
    const int bytes = bits / 8;
    if (bytes < 1 || bytes > 4 || (format == 3 && bytes != 4)) {
        out->error = "unsupported sample format";
        return out;
    }
    const std::size_t frames = data_size / static_cast<std::size_t>(bytes * channels);
    std::vector<float> stereo(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        float l = 0, r = 0;
        for (int c = 0; c < channels; ++c) {
            const unsigned char* s = data + (i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)) * static_cast<std::size_t>(bytes);
            float v;
            if (format == 3) { float f; std::memcpy(&f, s, 4); v = f; }
            else if (bytes == 1) v = (static_cast<int>(s[0]) - 128) / 128.0f;
            else if (bytes == 2) v = static_cast<std::int16_t>(rd16(s)) / 32768.0f;
            else if (bytes == 3) { std::int32_t x = (s[0] << 8) | (s[1] << 16) | (static_cast<std::int32_t>(s[2]) << 24); v = static_cast<float>(x / 2147483648.0); }
            else v = static_cast<float>(static_cast<std::int32_t>(rd32(s)) / 2147483648.0);
            if (channels == 1) { l = r = v; }
            else if (c == 0) l = v;
            else if (c == 1) r = v;
            else { l += 0.5f * v; r += 0.5f * v; }  // more than two channels: the rest is mixed into both sides
        }
        stereo[2 * i] = l;
        stereo[2 * i + 1] = r;
    }
    if (rate == rate_) {
        out->frames = std::move(stereo);
    } else {  // linear resampling to the engine rate
        const double step = static_cast<double>(rate) / rate_;
        const std::size_t n = static_cast<std::size_t>(static_cast<double>(frames) / step);
        out->frames.resize(n * 2);
        for (std::size_t i = 0; i < n; ++i) {
            const double pos = static_cast<double>(i) * step;
            const std::size_t k = static_cast<std::size_t>(pos);
            const float f = static_cast<float>(pos - static_cast<double>(k));
            const std::size_t k2 = std::min(k + 1, frames - 1);
            for (int c = 0; c < 2; ++c) out->frames[2 * i + static_cast<std::size_t>(c)] = stereo[2 * k + static_cast<std::size_t>(c)] * (1 - f) + stereo[2 * k2 + static_cast<std::size_t>(c)] * f;
        }
    }
    if (peak_match && !out->frames.empty()) {  // level matching: the loudest sample lands on the target peak
        float peak = 0;
        for (float v : out->frames) peak = std::max(peak, std::fabs(v));
        if (peak > 1e-6f) out->gain = static_cast<float>(std::min(8.0, std::pow(10.0, target_peak_db / 20.0) / peak));
    }
    return out;
}

void Soundboard::set_pad(int pad, std::shared_ptr<const PadSound> sound, const PadSettings& settings, bool replace) {
    if (pad < 0 || pad >= kPads) return;
    std::lock_guard<std::mutex> lk(mutex_);
    if (replace) sounds_[static_cast<std::size_t>(pad)] = std::move(sound);
    settings_[static_cast<std::size_t>(pad)] = settings;
}

void Soundboard::play(int pad) {
    std::lock_guard<std::mutex> lk(mutex_);
    queue_.push_back({Command::play, pad});
    any_.store(true);
}
void Soundboard::stop(int pad) {
    std::lock_guard<std::mutex> lk(mutex_);
    queue_.push_back({Command::stop, pad});
}
void Soundboard::stop_all() {
    std::lock_guard<std::mutex> lk(mutex_);
    queue_.push_back({Command::stop_all, -1});
}

void Soundboard::forget_pads() {
    // Drop cached clips on the control thread. Any active voice keeps its own
    // reference until it completes the existing stop fade.
    std::array<std::shared_ptr<const PadSound>, kPads> clips;
    std::lock_guard<std::mutex> lk(mutex_);
    clips.swap(sounds_);
    queue_.clear();
    queue_.push_back({Command::stop_all, -1});
}

nlohmann::json Soundboard::status() {
    nlohmann::json playing = nlohmann::json::array();
    for (int i = 0; i < kPads; ++i)
        if (playing_[static_cast<std::size_t>(i)].load()) playing.push_back(i);
    nlohmann::json errors = nlohmann::json::object();
    std::lock_guard<std::mutex> lk(mutex_);
    for (int i = 0; i < kPads; ++i)
        if (sounds_[static_cast<std::size_t>(i)] && !sounds_[static_cast<std::size_t>(i)]->error.empty()) errors[std::to_string(i)] = sounds_[static_cast<std::size_t>(i)]->error;
    return {{"ok", true}, {"playing", playing}, {"errors", errors}};
}

void Soundboard::apply(const Command& c) {  // mix thread, mutex held
    auto fade_out = [&](Voice& v, int ms) {
        if (v.sound && v.fade_out_left < 0) {
            v.fade_out_total = v.fade_out_left = std::max(1, static_cast<int>(ms * 0.001 * rate_));
        }
    };
    if (c.kind == Command::stop_all) {
        for (auto& v : voices_) fade_out(v, 30);
        return;
    }
    if (c.pad < 0 || c.pad >= kPads) return;
    const PadSettings& st = settings_[static_cast<std::size_t>(c.pad)];
    if (c.kind == Command::stop) {
        for (auto& v : voices_)
            if (v.sound && v.pad == c.pad) fade_out(v, st.fade_out_ms);
        return;
    }
    const auto& snd = sounds_[static_cast<std::size_t>(c.pad)];
    if (!snd || !snd->error.empty() || snd->frames.empty()) return;
    bool running = false;
    for (auto& v : voices_) running = running || (v.sound && v.pad == c.pad && v.fade_out_left < 0);
    if (st.mode == "toggle" && running) {
        for (auto& v : voices_)
            if (v.sound && v.pad == c.pad) fade_out(v, st.fade_out_ms);
        return;
    }
    if (st.mode == "restart")
        for (auto& v : voices_)
            if (v.sound && v.pad == c.pad) fade_out(v, st.fade_out_ms);
    if (st.choke > 0)
        for (auto& v : voices_)
            if (v.sound && v.pad != c.pad && settings_[static_cast<std::size_t>(v.pad)].choke == st.choke) fade_out(v, st.fade_out_ms);
    // a free voice, or the oldest one
    const int limit = max_voices_.load();
    Voice* slot = nullptr;
    int used = 0;
    for (int i = 0; i < kMaxVoices; ++i) {
        if (voices_[static_cast<std::size_t>(i)].sound) ++used;
        else if (slot == nullptr) slot = &voices_[static_cast<std::size_t>(i)];
    }
    if (slot == nullptr || used >= limit) {
        Voice* oldest = nullptr;
        for (auto& v : voices_)
            if (v.sound && (oldest == nullptr || v.pos > oldest->pos)) oldest = &v;
        if (oldest == nullptr) return;
        slot = oldest;
    }
    *slot = Voice{};
    slot->sound = snd;
    slot->pad = c.pad;
    slot->gain = snd->gain * std::pow(10.0f, st.gain_db / 20.0f);
    slot->loop = st.mode == "loop";
    slot->fade_in_total = slot->fade_in_left = static_cast<int>(st.fade_in_ms * 0.001 * rate_);
}

void Soundboard::mix_add(float* dst, int frames, int channels) {
    {
        std::unique_lock<std::mutex> lk(mutex_, std::try_to_lock);
        if (lk.owns_lock() && !queue_.empty()) {
            for (const auto& c : queue_) apply(c);
            queue_.clear();
        }
    }
    const float master = master_.load(std::memory_order_relaxed);
    bool any = false;
    std::array<bool, kPads> on{};
    for (auto& v : voices_) {
        if (!v.sound) continue;
        const auto& f = v.sound->frames;
        const std::size_t total = f.size() / 2;
        for (int i = 0; i < frames; ++i) {
            if (v.pos >= total) {
                if (v.loop && v.fade_out_left < 0) v.pos = 0;
                else { v.sound.reset(); break; }
            }
            float g = v.gain * master;
            if (v.fade_in_left > 0) { g *= 1.0f - static_cast<float>(v.fade_in_left) / static_cast<float>(v.fade_in_total); --v.fade_in_left; }
            if (v.fade_out_left >= 0) {
                g *= static_cast<float>(v.fade_out_left) / static_cast<float>(v.fade_out_total);
                if (--v.fade_out_left < 0) { v.sound.reset(); break; }
            }
            const float l = f[2 * v.pos] * g, r = f[2 * v.pos + 1] * g;
            float* o = dst + i * channels;
            if (channels == 1) o[0] += 0.5f * (l + r);
            else { o[0] += l; o[1] += r; }
            ++v.pos;
        }
        if (v.sound) { any = true; on[static_cast<std::size_t>(v.pad)] = true; }
    }
    for (int i = 0; i < kPads; ++i) playing_[static_cast<std::size_t>(i)].store(on[static_cast<std::size_t>(i)], std::memory_order_relaxed);
    any_.store(any, std::memory_order_relaxed);
}

}  // namespace sb::engine
