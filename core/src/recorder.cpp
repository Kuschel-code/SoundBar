#include "sb/recorder.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>

#include "sb/utf8.hpp"

namespace sb {
namespace {

void put16(std::vector<unsigned char>& b, std::uint32_t v) {
    b.push_back(static_cast<unsigned char>(v & 0xff));
    b.push_back(static_cast<unsigned char>((v >> 8) & 0xff));
}
void put32(std::vector<unsigned char>& b, std::uint32_t v) {
    put16(b, v & 0xffff);
    put16(b, v >> 16);
}
void put_tag(std::vector<unsigned char>& b, const char* t) { b.insert(b.end(), t, t + 4); }

int bytes_per_sample(SampleFormat f) { return f == SampleFormat::pcm16 ? 2 : f == SampleFormat::pcm24 ? 3 : 4; }

std::FILE* open_file(const std::filesystem::path& p) {
#ifdef _WIN32
    return _wfopen(p.c_str(), L"wb+");
#else
    return std::fopen(p.c_str(), "wb+");
#endif
}

}  // namespace

SampleFormat sample_format_from(const std::string& bits) {
    if (bits == "16") return SampleFormat::pcm16;
    if (bits == "32f" || bits == "32") return SampleFormat::float32;
    return SampleFormat::pcm24;
}

bool WavWriter::open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    close();
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    f_ = open_file(file);
    if (f_ == nullptr) {
        error = "cannot create " + path_to_utf8(file);
        return false;
    }
    channels_ = std::max(1, channels);
    fmt_ = fmt;
    frames_ = 0;
    const int bps = bytes_per_sample(fmt);
    std::vector<unsigned char> h;
    put_tag(h, "RIFF");
    put32(h, 0);  // patched on close
    put_tag(h, "WAVE");
    put_tag(h, "fmt ");
    put32(h, 16);
    put16(h, fmt == SampleFormat::float32 ? 3 : 1);
    put16(h, static_cast<std::uint32_t>(channels_));
    put32(h, static_cast<std::uint32_t>(sample_rate));
    put32(h, static_cast<std::uint32_t>(sample_rate * channels_ * bps));
    put16(h, static_cast<std::uint32_t>(channels_ * bps));
    put16(h, static_cast<std::uint32_t>(bps * 8));
    put_tag(h, "data");
    put32(h, 0);  // patched on close
    std::fwrite(h.data(), 1, h.size(), f_);
    return true;
}

void WavWriter::write(const float* x, std::size_t frames) {
    if (f_ == nullptr || frames == 0) return;
    const std::size_t n = frames * static_cast<std::size_t>(channels_);
    const int bps = bytes_per_sample(fmt_);
    buf_.resize(n * static_cast<std::size_t>(bps));
    unsigned char* o = buf_.data();
    for (std::size_t i = 0; i < n; ++i) {
        const float v = std::clamp(x[i], -1.0f, 1.0f);
        if (fmt_ == SampleFormat::float32) {
            std::memcpy(o, &x[i], 4);
            o += 4;
        } else if (fmt_ == SampleFormat::pcm16) {
            const auto s = static_cast<std::int16_t>(std::lrint(v * 32767.0f));
            o[0] = static_cast<unsigned char>(s & 0xff);
            o[1] = static_cast<unsigned char>((s >> 8) & 0xff);
            o += 2;
        } else {
            const auto s = static_cast<std::int32_t>(std::lrint(static_cast<double>(v) * 8388607.0));
            o[0] = static_cast<unsigned char>(s & 0xff);
            o[1] = static_cast<unsigned char>((s >> 8) & 0xff);
            o[2] = static_cast<unsigned char>((s >> 16) & 0xff);
            o += 3;
        }
    }
    std::fwrite(buf_.data(), 1, buf_.size(), f_);
    frames_ += frames;
}

void WavWriter::close() {
    if (f_ == nullptr) return;
    const std::uint64_t data = frames_ * static_cast<std::uint64_t>(channels_) * static_cast<std::uint64_t>(bytes_per_sample(fmt_));
    const auto data32 = static_cast<std::uint32_t>(std::min<std::uint64_t>(data, 0xFFFFFFFFull - 36));
    std::vector<unsigned char> v;
    put32(v, data32 + 36);
    std::fseek(f_, 4, SEEK_SET);
    std::fwrite(v.data(), 1, 4, f_);
    v.clear();
    put32(v, data32);
    std::fseek(f_, 40, SEEK_SET);
    std::fwrite(v.data(), 1, 4, f_);
    std::fclose(f_);
    f_ = nullptr;
}

bool Recorder::start(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    stop();
    // The mix thread may still be inside push() from before the stop: wait before touching the ring.
    while (in_push_.load(std::memory_order_acquire) != 0) std::this_thread::yield();
    std::lock_guard<std::mutex> lk(mutex_);
    channels_ = std::clamp(channels, 1, 64);
    sample_rate_ = sample_rate;
    if (!wav_.open(file, sample_rate, channels_, fmt, error)) return false;
    ring_.prepare(channels_, next_pow2(static_cast<std::size_t>(sample_rate) * 4));  // 4 s of headroom
    map_.assign(ring_.capacity() * static_cast<std::size_t>(channels_), 0.0f);
    drain_.assign(map_.size(), 0.0f);
    overruns_.store(0);
    file_ = file;
    active_.store(true);
    writer_ = std::thread([this] { writer_loop(); });
    return true;
}

void Recorder::stop() {
    if (!active_.exchange(false)) return;
    if (writer_.joinable()) writer_.join();
    std::lock_guard<std::mutex> lk(mutex_);
    // Drain what is left, then close.
    const std::size_t n = ring_.read(drain_.data(), ring_.fill());
    wav_.write(drain_.data(), n);
    wav_.close();
}

double Recorder::seconds() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return sample_rate_ > 0 ? static_cast<double>(wav_.frames()) / sample_rate_ : 0.0;
}

std::filesystem::path Recorder::file() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return file_;
}

void Recorder::push(const float* x, int frames, int src_channels) {
    in_push_.fetch_add(1, std::memory_order_acq_rel);
    struct Leave {
        std::atomic<int>& c;
        ~Leave() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } leave{in_push_};
    if (!active_.load(std::memory_order_acquire)) return;
    const int n = std::min<int>(frames, static_cast<int>(map_.size() / static_cast<std::size_t>(channels_)));
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < channels_; ++c)
            map_[static_cast<std::size_t>(i * channels_ + c)] =
                c < src_channels ? x[i * src_channels + c] : (src_channels == 1 && c == 1 ? x[i * src_channels] : 0.0f);
    if (ring_.write(map_.data(), static_cast<std::size_t>(n)) < static_cast<std::size_t>(n)) overruns_.fetch_add(1);
}

void Recorder::writer_loop() {
    while (active_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::lock_guard<std::mutex> lk(mutex_);
        const std::size_t n = ring_.read(drain_.data(), ring_.fill());
        wav_.write(drain_.data(), n);
    }
}

std::string expand_file_pattern(const std::string& pattern) {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char date[16], time[16];
    std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
    std::strftime(time, sizeof time, "%H-%M-%S", &tm);
    std::string out = pattern.empty() ? std::string("SoundBar_{date}_{time}") : pattern;
    const std::pair<std::string, std::string> fields[] = {{"{date}", date}, {"{time}", time}};
    for (const auto& [k, v] : fields) {
        std::size_t p;
        while ((p = out.find(k)) != std::string::npos) out.replace(p, k.size(), v);
    }
    // Characters Windows does not allow in file names.
    for (char& c : out)
        if (std::strchr("<>:\"/\\|?*", c) != nullptr) c = '_';
    return out;
}

}  // namespace sb
