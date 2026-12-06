#include "sb/engine/mp3_writer.hpp"

#ifdef _WIN32
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "sb/utf8.hpp"

namespace sb::engine {
namespace {

template <class T>
void release(T*& p) {
    if (p != nullptr) p->Release();
    p = nullptr;
}

class Mp3Writer : public AudioFileWriter {
public:
    explicit Mp3Writer(int kbps) : kbps_(kbps) {}
    ~Mp3Writer() override { close(); }

    bool open(const std::filesystem::path& file, int sample_rate, int channels, SampleFormat, std::string& error) override {
        close();
        if (sample_rate != 32000 && sample_rate != 44100 && sample_rate != 48000) {
            error = "MP3 needs 32, 44.1 or 48 kHz (engine runs at " + std::to_string(sample_rate) + " Hz)";
            return false;
        }
        channels_ = std::clamp(channels, 1, 2);
        rate_ = sample_rate;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // the writer thread may be the first COM user
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
            error = "Media Foundation is not available";
            return false;
        }
        started_ = true;
        std::error_code ec;
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);

        IMFAttributes* attrs = nullptr;
        MFCreateAttributes(&attrs, 1);
        attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3);
        HRESULT hr = MFCreateSinkWriterFromURL(file.c_str(), nullptr, attrs, &writer_);
        release(attrs);
        IMFMediaType* out = nullptr;
        IMFMediaType* in = nullptr;
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&out);
        if (SUCCEEDED(hr)) {
            out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_MP3);
            out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(rate_));
            out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(channels_));
            out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(kbps_ * 1000 / 8));
            hr = writer_->AddStream(out, &stream_);
        }
        if (SUCCEEDED(hr)) hr = MFCreateMediaType(&in);
        if (SUCCEEDED(hr)) {
            in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(rate_));
            in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(channels_));
            in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, static_cast<UINT32>(2 * channels_));
            in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(2 * channels_ * rate_));
            hr = writer_->SetInputMediaType(stream_, in, nullptr);
        }
        release(out);
        release(in);
        if (SUCCEEDED(hr)) hr = writer_->BeginWriting();
        if (FAILED(hr)) {
            char b[64];
            std::snprintf(b, sizeof b, "MP3 encoder error 0x%08lx", static_cast<unsigned long>(hr));
            error = b;
            release(writer_);
            MFShutdown();
            started_ = false;
            return false;
        }
        frames_ = 0;
        return true;
    }

    void write(const float* x, std::size_t frames) override {
        if (writer_ == nullptr || frames == 0) return;
        const DWORD bytes = static_cast<DWORD>(frames * static_cast<std::size_t>(channels_) * 2);
        IMFMediaBuffer* buf = nullptr;
        IMFSample* sample = nullptr;
        if (FAILED(MFCreateMemoryBuffer(bytes, &buf))) return;
        BYTE* p = nullptr;
        if (SUCCEEDED(buf->Lock(&p, nullptr, nullptr))) {
            auto* s = reinterpret_cast<std::int16_t*>(p);
            for (std::size_t i = 0; i < frames * static_cast<std::size_t>(channels_); ++i)
                s[i] = static_cast<std::int16_t>(std::lrint(std::clamp(x[i], -1.0f, 1.0f) * 32767.0f));
            buf->Unlock();
            buf->SetCurrentLength(bytes);
            if (SUCCEEDED(MFCreateSample(&sample))) {
                sample->AddBuffer(buf);
                const LONGLONG t = static_cast<LONGLONG>(frames_) * 10000000LL / rate_;
                const LONGLONG d = static_cast<LONGLONG>(frames) * 10000000LL / rate_;
                sample->SetSampleTime(t);
                sample->SetSampleDuration(d);
                writer_->WriteSample(stream_, sample);
            }
        }
        release(sample);
        release(buf);
        frames_ += frames;
    }

    void close() override {
        if (writer_ != nullptr) {
            writer_->Finalize();
            release(writer_);
        }
        if (started_) {
            MFShutdown();
            started_ = false;
        }
    }

    bool is_open() const override { return writer_ != nullptr; }
    std::uint64_t frames() const override { return frames_; }
    const char* extension() const override { return ".mp3"; }

private:
    int kbps_ = 192, channels_ = 2, rate_ = 48000;
    IMFSinkWriter* writer_ = nullptr;
    DWORD stream_ = 0;
    std::uint64_t frames_ = 0;
    bool started_ = false;
};

}  // namespace

std::unique_ptr<AudioFileWriter> make_mp3_writer(int kbps) {
    static const int kRates[] = {128, 160, 192, 224, 256, 320};
    int best = 192;
    for (int r : kRates)
        if (std::abs(r - kbps) < std::abs(best - kbps)) best = r;
    return std::make_unique<Mp3Writer>(best);
}

}  // namespace sb::engine
#else
namespace sb::engine {
std::unique_ptr<AudioFileWriter> make_mp3_writer(int) { return nullptr; }
}  // namespace sb::engine
#endif
