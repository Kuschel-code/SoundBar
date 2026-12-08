#include "sb/engine/recording_capture.hpp"

#include <algorithm>
#include <thread>

namespace sb::engine {
namespace {

struct Preroll {
    explicit Preroll(std::size_t frames, int channels) : samples(frames * static_cast<std::size_t>(channels)), capacity(frames), width(channels) {}

    void push(const float* data, int frames) {
        if (frozen.load(std::memory_order_relaxed)) return;
        for (int i = 0; i < frames; ++i) {
            std::copy_n(data + i * width, width, samples.data() + next * width);
            if (++next == capacity) next = 0;
        }
        count = std::min(capacity, count + static_cast<std::size_t>(frames));
    }

    bool drain(AudioFileWriter& writer) const {
        if (!frozen.load(std::memory_order_acquire)) return false;
        const auto first = (next + capacity - count) % capacity;
        const auto tail = std::min(count, capacity - first);
        const auto write = [&](std::size_t start, std::size_t frames) {
            for (std::size_t done = 0; done < frames; ) {
                const auto block = std::min<std::size_t>(4096, frames - done);
                writer.write(samples.data() + (start + done) * width, block);
                done += block;
            }
        };
        write(first, tail);
        write(0, count - tail);
        return true;
    }

    std::vector<float> samples;
    std::size_t capacity, next = 0, count = 0;
    int width;
    std::atomic<bool> frozen{false};
};

class WriterWithPreroll final : public AudioFileWriter {
public:
    WriterWithPreroll(std::unique_ptr<AudioFileWriter> writer, std::shared_ptr<Preroll> preroll)
        : writer_(std::move(writer)), preroll_(std::move(preroll)) {}

    bool open(const std::filesystem::path& file, int rate, int channels, SampleFormat fmt, std::string& err) override {
        return writer_->open(file, rate, channels, fmt, err);
    }
    void write(const float* samples, std::size_t frames) override {
        if (preroll_ && preroll_->drain(*writer_)) preroll_.reset();
        if (frames) writer_->write(samples, frames);
    }
    void close() override { writer_->close(); }
    bool is_open() const override { return writer_->is_open(); }
    std::uint64_t frames() const override { return writer_->frames(); }
    const char* extension() const override { return writer_->extension(); }

private:
    std::unique_ptr<AudioFileWriter> writer_;
    std::shared_ptr<Preroll> preroll_;
};

struct Feed {
    Feed(int width, int block, std::size_t history) : channels(width), samples(static_cast<std::size_t>(block) * width),
        preroll(history ? std::make_shared<Preroll>(history, width) : nullptr) {}

    void push(Recorder& recorder, int frames, bool active) {
        if (preroll) {
            if (active) preroll->frozen.store(true, std::memory_order_release);
            else preroll->push(samples.data(), frames);
        }
        if (active) recorder.push(samples.data(), frames, channels);
    }

    int channels;
    std::vector<float> samples;
    std::shared_ptr<Preroll> preroll;
};

std::unique_ptr<AudioFileWriter> with_preroll(std::unique_ptr<AudioFileWriter> writer, const Feed& feed) {
    if (writer && feed.preroll) return std::make_unique<WriterWithPreroll>(std::move(writer), feed.preroll);
    return writer;
}

void map_source(float* dest, const float* source, int in, int out, int frames, bool add) {
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < out; ++c) {
            const int channel = in == 1 && c == 1 ? 0 : c;
            const float sample = source && channel < in ? source[i * in + channel] : 0.0f;
            if (add) dest[i * out + c] += sample;
            else dest[i * out + c] = sample;
        }
}

std::filesystem::path with_suffix(std::filesystem::path file, const std::string& suffix) {
    const auto extension = file.extension();
    file.replace_extension();
    file += suffix;
    file += extension;
    return file;
}

}  // namespace

struct RecordingCapture::Plan {
    Plan(const RecordingConfig& c, const MixerLayout& l, std::size_t preroll)
        : config(c), layout(l), mix(c.channels, l.max_block, preroll), history_frames(preroll) {
        if (!c.multitrack || c.armed.size() > 16) return;
        for (int strip : c.armed) {
            const int channels = std::min(2, l.strip_channels[static_cast<std::size_t>(strip)]);
            stems.emplace_back(std::make_unique<Stem>(strip, channels, l.max_block, preroll));
        }
    }

    struct Stem {
        Stem(int index, int channels, int block, std::size_t preroll)
            : strip(index), feed(channels, block, preroll) {}
        int strip;
        Feed feed;
        Recorder recorder;
    };

    RecordingConfig config;
    MixerLayout layout;
    Feed mix;
    std::vector<std::unique_ptr<Stem>> stems;
    std::size_t history_frames;
    std::atomic<bool> recording{false};
};

RecordingCapture::RecordingCapture() = default;
RecordingCapture::~RecordingCapture() {
    stop();
    pause_capture();
}

void RecordingCapture::pause_capture() {
    active_plan_.store(nullptr);
    while (in_capture_.load() != 0) std::this_thread::yield();
}

void RecordingCapture::configure(const RecordingConfig& requested, const MixerLayout& layout) {
    if (recording()) return;
    auto config = requested;
    config.channels = std::clamp(config.channels, 1, 64);
    config.bus = std::clamp(config.bus, 0, static_cast<int>(layout.bus_channels.size()) - 1);
    std::erase_if(config.armed, [&](int s) { return s < 0 || static_cast<std::size_t>(s) >= layout.strip_channels.size(); });
    const auto total_channels = config.channels + (config.multitrack ? std::min<std::size_t>(16, config.armed.size()) * 2 : 0);
    constexpr std::size_t max_history_bytes = 96 * 1024 * 1024;
    const auto requested_frames = static_cast<std::size_t>(std::clamp(config.preroll_seconds, 0, 60) * layout.sample_rate);
    const auto history_frames = std::min(requested_frames, max_history_bytes / (sizeof(float) * total_channels));
    auto next = std::make_unique<Plan>(config, layout, history_frames);
    pause_capture();
    plan_ = std::move(next);
    active_plan_.store(plan_.get());
}

double RecordingCapture::preroll_seconds() const {
    return plan_ ? static_cast<double>(plan_->history_frames) / plan_->layout.sample_rate : 0.0;
}

bool RecordingCapture::start(const std::filesystem::path& base_file, std::unique_ptr<AudioFileWriter> writer,
                             const WriterFactory& stem_writer, SampleFormat format, std::string& error) {
    if (recording()) return true;
    if (!plan_) { error = "the recording source is not ready"; return false; }
    auto& p = *plan_;
    if ((p.config.source == RecordingConfig::Source::inputs || p.config.multitrack) && p.config.armed.empty()) {
        error = "arm at least one input in Recording settings";
        return false;
    }
    if (p.config.multitrack && p.config.armed.size() > 16) {
        error = "the recorder can save up to 16 armed inputs per take";
        return false;
    }
    if (!writer) { error = "the audio format is unavailable"; return false; }

    std::vector<std::filesystem::path> targets;
    for (int index = 1; ; ++index) {
        const auto file = index == 1 ? base_file : with_suffix(base_file, " (" + std::to_string(index) + ")");
        targets = {file};
        for (const auto& stem : p.stems) targets.push_back(with_suffix(file, "_Track" + std::to_string(stem->strip + 1)));
        std::error_code ec;
        const bool taken = std::any_of(targets.begin(), targets.end(), [&](const auto& target) {
            return std::filesystem::exists(target, ec) || static_cast<bool>(ec);
        });
        if (ec) { error = ec.message(); return false; }
        if (!taken) break;
    }

    const int rate = static_cast<int>(p.layout.sample_rate);
    std::size_t opened = 0;
    for (auto& stem : p.stems) {
        if (!stem->recorder.start(with_preroll(stem_writer(), stem->feed), targets[opened + 1],
                                 rate, stem->feed.channels, format, error)) break;
        ++opened;
    }
    if (opened != p.stems.size() || !primary_.start(with_preroll(std::move(writer), p.mix), targets[0],
                                                    rate, p.mix.channels, format, error)) {
        for (std::size_t i = 0; i < opened; ++i) {
            p.stems[i]->recorder.stop();
            std::error_code ec;
            std::filesystem::remove(targets[i + 1], ec);
        }
        return false;
    }
    files_ = std::move(targets);
    p.recording.store(true, std::memory_order_release);
    return true;
}

void RecordingCapture::stop() {
    if (!recording()) return;
    pause_capture();
    auto& p = *plan_;
    const auto freeze = [](const Feed& feed) { if (feed.preroll) feed.preroll->frozen.store(true, std::memory_order_release); };
    freeze(p.mix);
    for (auto& stem : p.stems) freeze(stem->feed);
    primary_.stop();
    for (auto& stem : p.stems) stem->recorder.stop();
    const auto reset = [](Feed& feed) {
        if (!feed.preroll) return;
        feed.preroll->count = feed.preroll->next = 0;
        feed.preroll->frozen.store(false, std::memory_order_release);
    };
    reset(p.mix);
    for (auto& stem : p.stems) reset(stem->feed);
    p.recording.store(false, std::memory_order_release);
    active_plan_.store(&p);
}

void RecordingCapture::capture(const Mixer& mixer, const float* const* strips, float* const* buses, int frames) {
    in_capture_.fetch_add(1);
    struct Leave {
        std::atomic<int>& counter;
        ~Leave() { counter.fetch_sub(1); }
    } leave{in_capture_};
    auto* p = active_plan_.load();
    if (!p) return;
    const bool active = p->recording.load(std::memory_order_acquire);
    if (!active && !p->mix.preroll) return;
    const auto& config = p->config;
    const auto& layout = p->layout;
    auto* mix = p->mix.samples.data();
    const int channels = p->mix.channels;
    if (config.source == RecordingConfig::Source::inputs) {
        std::fill_n(mix, frames * channels, 0.0f);
        for (int s : config.armed) map_source(mix, strips[s], layout.strip_channels[static_cast<std::size_t>(s)], channels, frames, true);
    } else {
        const auto bus = static_cast<std::size_t>(config.bus);
        map_source(mix, buses[bus], layout.bus_channels[bus], channels, frames, false);
        if (config.source == RecordingConfig::Source::composite) mixer.patch_composite(mix, frames, channels);
    }
    p->mix.push(primary_, frames, active);
    for (auto& stem : p->stems) {
        const auto s = static_cast<std::size_t>(stem->strip);
        map_source(stem->feed.samples.data(), strips[s], layout.strip_channels[s], stem->feed.channels, frames, false);
        stem->feed.push(stem->recorder, frames, active);
    }
}

}  // namespace sb::engine
