#include "sb/engine/recording_preview.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <system_error>
#include <utility>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "sb/platform.hpp"
#include "sb/sha256.hpp"

namespace sb::engine {

RecordingPreview::~RecordingPreview() {
    if (file.empty()) return;
    std::error_code ec;
    std::filesystem::remove(file, ec);
    std::filesystem::remove(file.parent_path(), ec);
}

std::shared_ptr<RecordingPreview> create_recording_preview() {
    std::error_code ec;
    const auto temp = std::filesystem::temp_directory_path(ec);
    std::array<std::uint8_t, 16> random{};
    if (ec || !secure_random(random.data(), random.size())) return {};
    auto preview = std::make_shared<RecordingPreview>();
    preview->id = to_hex(random.data(), random.size());
    const auto directory = temp / ("soundbar-preview-" + preview->id);
#ifdef _WIN32
    if (!std::filesystem::create_directory(directory, ec)) return {};
#else
    if (::mkdir(directory.c_str(), S_IRWXU) != 0) return {};
#endif
    preview->file = directory / "recording.wav";
    return preview;
}

namespace {
class PreviewWriter final : public AudioFileWriter {
public:
    PreviewWriter(std::unique_ptr<AudioFileWriter> output, std::shared_ptr<RecordingPreview> preview)
        : output_(std::move(output)), preview_(std::move(preview)) {}

    bool open(const std::filesystem::path& file, int rate, int channels, SampleFormat format, std::string& error) override {
        if (!output_->open(file, rate, channels, format, error)) return false;
        channels_ = channels;
        std::string preview_error;
        stereo_.open(preview_->file, rate, 2, SampleFormat::pcm16, preview_error);
        return true;
    }

    void write(const float* samples, std::size_t frames) override {
        output_->write(samples, frames);
        while (stereo_.is_open() && frames > 0) {
            // RIFF uses a 32-bit data size. Keep the preview valid even for very long takes.
            constexpr std::uint64_t max_frames = (std::numeric_limits<std::uint32_t>::max() - 128) / 4;
            const auto count = std::min({frames, buffer_.size() / 2, static_cast<std::size_t>(max_frames - stereo_.frames())});
            if (count == 0) break;
            for (std::size_t n = 0; n < count; ++n) {
                const float* frame = samples + n * static_cast<std::size_t>(channels_);
                buffer_[n * 2] = frame[0];
                buffer_[n * 2 + 1] = channels_ == 1 ? frame[0] : frame[1];
                const float amplitude = std::max(std::abs(buffer_[n * 2]), std::abs(buffer_[n * 2 + 1]));
                add_peak(std::isfinite(amplitude) ? std::min(amplitude, 1.0f) : 0.0f);
            }
            stereo_.write(buffer_.data(), count);
            samples += count * static_cast<std::size_t>(channels_);
            frames -= count;
        }
    }

    void close() override {
        output_->close();
        stereo_.close();
        std::error_code ec;
        const auto size = std::filesystem::file_size(preview_->file, ec);
        const auto bars = used_ + (filled_ ? 1 : 0);
        preview_->waveform.reserve(bars);
        for (std::size_t n = 0; n < bars; ++n) preview_->waveform.push_back(static_cast<int>(std::lround(100 * peaks_[n])));
        preview_->ready.store(!ec && stereo_.frames() != 0 && size >= 44 + stereo_.frames() * 4);
    }
    bool is_open() const override { return output_->is_open(); }
    std::uint64_t frames() const override { return output_->frames(); }
    const char* extension() const override { return output_->extension(); }

private:
    void add_peak(float value) {
        if (used_ == peaks_.size()) {
            // Merge adjacent buckets to keep the overview bounded, even for long recordings.
            for (std::size_t n = 0; n < peaks_.size() / 2; ++n) peaks_[n] = std::max(peaks_[2 * n], peaks_[2 * n + 1]);
            used_ /= 2;
            bucket_frames_ *= 2;
        }
        if (filled_ == 0) peaks_[used_] = 0.0f;
        peaks_[used_] = std::max(peaks_[used_], value);
        if (++filled_ == bucket_frames_) { ++used_; filled_ = 0; }
    }
    std::unique_ptr<AudioFileWriter> output_;
    std::shared_ptr<RecordingPreview> preview_;
    WavWriter stereo_;
    std::array<float, 4096> buffer_{};
    std::array<float, 192> peaks_{};
    std::size_t used_ = 0;
    std::uint64_t filled_ = 0, bucket_frames_ = 256;
    int channels_ = 2;
};
}  // namespace

std::unique_ptr<AudioFileWriter> preview_writer(std::unique_ptr<AudioFileWriter> output,
                                               std::shared_ptr<RecordingPreview> preview) {
    if (!preview) return output;
    return std::make_unique<PreviewWriter>(std::move(output), std::move(preview));
}

}  // namespace sb::engine
