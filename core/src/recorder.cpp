#include "sb/recorder.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>

#include "sb/utf8.hpp"

namespace sb {
bool Recorder::start(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat fmt, std::string& error) {
    return start(std::make_unique<WavWriter>(), file, sample_rate, channels, fmt, error);
}

bool Recorder::start(std::unique_ptr<AudioFileWriter> writer, const std::filesystem::path& file, int sample_rate, int channels,
                     SampleFormat fmt, std::string& error) {
    stop();
    if (!writer) {
        error = "no writer for this format";
        return false;
    }
    // The mix thread may still be inside push() from before the stop: wait before touching the ring.
    while (in_push_.load(std::memory_order_acquire) != 0) std::this_thread::yield();
    std::lock_guard<std::mutex> lk(mutex_);
    channels_ = std::clamp(channels, 1, 64);
    sample_rate_ = sample_rate;
    if (!writer->open(file, sample_rate, channels_, fmt, error)) return false;
    out_ = std::move(writer);
    ring_.prepare(channels_, next_pow2(static_cast<std::size_t>(sample_rate) * 4));  // 4 s of headroom
    map_.assign(ring_.capacity() * static_cast<std::size_t>(channels_), 0.0f);
    drain_.assign(map_.size(), 0.0f);
    overruns_.store(0);
    elapsed_.store(0.0);
    file_ = file;
    active_.store(true);
    writer_ = std::thread([this] { writer_loop(); });
    return true;
}

void Recorder::stop() {
    if (!active_.exchange(false)) return;
    if (writer_.joinable()) writer_.join();
    while (in_push_.load(std::memory_order_acquire) != 0) std::this_thread::yield();
    std::lock_guard<std::mutex> lk(mutex_);
    // Drain what is left, then close.
    const std::size_t n = ring_.read(drain_.data(), ring_.fill());
    if (out_) {
        out_->write(drain_.data(), n);
        out_->close();
        elapsed_.store(static_cast<double>(out_->frames()) / sample_rate_);
    }
}

double Recorder::seconds() const { return elapsed_.load(); }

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
        if (out_) {
            out_->write(drain_.data(), n);
            elapsed_.store(static_cast<double>(out_->frames()) / sample_rate_);
        }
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
