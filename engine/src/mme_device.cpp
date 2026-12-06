// MME (waveIn/waveOut) and DirectSound devices (architecture.md 5.2) plus the combined API the engine
// uses on Windows: device IDs carry their API ("mme:out:2", "ds:in:{GUID}"; WASAPI IDs stay as they are).
// Both run a thread with a few float buffers; latency is higher than WASAPI, they exist for old drivers.

#include "sb/engine/audio_device.hpp"

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>

#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "sb/utf8.hpp"

namespace sb::engine {
namespace {

std::string narrow(const wchar_t* w) {
    std::string out;
    if (w == nullptr) return out;
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return out;
    out.resize(static_cast<std::size_t>(n - 1));
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

WAVEFORMATEXTENSIBLE float_format(int rate, int channels) {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = static_cast<WORD>(channels);
    f.Format.nSamplesPerSec = static_cast<DWORD>(rate);
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = static_cast<WORD>(channels * 4);
    f.Format.nAvgBytesPerSec = static_cast<DWORD>(rate * channels * 4);
    f.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = channels == 1 ? SPEAKER_FRONT_CENTER : channels == 2 ? (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT) : 0;
    // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT (ks.h is not included: its GUID_NULL macro breaks cguid.h)
    f.SubFormat = GUID{0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
    return f;
}

void boost_thread() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); }

// ─── MME ─────────────────────────────────────────────────────────────────────

class MmeDevice final : public AudioDevice {
public:
    MmeDevice(Direction dir, UINT index, DeviceInfo info, int rate, int channels, int buffer)
        : dir_(dir), index_(index), info_(std::move(info)), rate_(rate), ch_(channels), frames_(buffer) {}
    ~MmeDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return rate_; }
    int channels() const override { return ch_; }
    int buffer_frames() const override { return frames_; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        cb_ = std::move(cb);
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const auto fmt = float_format(rate_, ch_);
        MMRESULT r = dir_ == Direction::output
                         ? waveOutOpen(&out_, index_, &fmt.Format, reinterpret_cast<DWORD_PTR>(event_), 0, CALLBACK_EVENT)
                         : waveInOpen(&in_, index_, &fmt.Format, reinterpret_cast<DWORD_PTR>(event_), 0, CALLBACK_EVENT);
        if (r != MMSYSERR_NOERROR) {
            error = "MME: cannot open " + info_.name + " (" + std::to_string(r) + ")";
            CloseHandle(event_);
            event_ = nullptr;
            return false;
        }
        bufs_.assign(kBuffers, std::vector<float>(static_cast<std::size_t>(frames_ * ch_), 0.0f));
        hdrs_.assign(kBuffers, WAVEHDR{});
        for (int i = 0; i < kBuffers; ++i) {
            WAVEHDR& h = hdrs_[static_cast<std::size_t>(i)];
            h.lpData = reinterpret_cast<LPSTR>(bufs_[static_cast<std::size_t>(i)].data());
            h.dwBufferLength = static_cast<DWORD>(frames_ * ch_ * 4);
            if (dir_ == Direction::output) {
                waveOutPrepareHeader(out_, &h, sizeof h);
                waveOutWrite(out_, &h, sizeof h);  // silence first
            } else {
                waveInPrepareHeader(in_, &h, sizeof h);
                waveInAddBuffer(in_, &h, sizeof h);
            }
        }
        if (dir_ == Direction::input) waveInStart(in_);
        running_.store(true);
        thread_ = std::thread([this] { loop(); });
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        SetEvent(event_);
        if (thread_.joinable()) thread_.join();
        if (dir_ == Direction::output) {
            waveOutReset(out_);
            for (auto& h : hdrs_) waveOutUnprepareHeader(out_, &h, sizeof h);
            waveOutClose(out_);
        } else {
            waveInReset(in_);
            for (auto& h : hdrs_) waveInUnprepareHeader(in_, &h, sizeof h);
            waveInClose(in_);
        }
        CloseHandle(event_);
        event_ = nullptr;
    }

private:
    static constexpr int kBuffers = 4;
    void loop() {
        boost_thread();
        while (running_.load()) {
            WaitForSingleObject(event_, 100);
            if (!running_.load()) break;
            for (auto& h : hdrs_) {
                if ((h.dwFlags & WHDR_DONE) == 0) continue;
                float* data = reinterpret_cast<float*>(h.lpData);
                if (dir_ == Direction::output) {
                    cb_(data, frames_, ch_);
                    waveOutWrite(out_, &h, sizeof h);
                } else {
                    const int got = static_cast<int>(h.dwBytesRecorded / static_cast<DWORD>(4 * ch_));
                    if (got > 0) cb_(data, got, ch_);
                    waveInAddBuffer(in_, &h, sizeof h);
                }
            }
        }
    }

    Direction dir_;
    UINT index_;
    DeviceInfo info_;
    int rate_, ch_, frames_;
    HWAVEOUT out_ = nullptr;
    HWAVEIN in_ = nullptr;
    HANDLE event_ = nullptr;
    std::vector<std::vector<float>> bufs_;
    std::vector<WAVEHDR> hdrs_;
    DeviceCallback cb_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

std::vector<DeviceInfo> mme_list() {
    std::vector<DeviceInfo> out;
    for (UINT i = 0; i < waveOutGetNumDevs(); ++i) {
        WAVEOUTCAPSW c{};
        if (waveOutGetDevCapsW(i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
        DeviceInfo d;
        d.id = "mme:out:" + std::to_string(i);
        d.name = narrow(c.szPname) + " (MME)";
        d.api = "mme";
        d.dir = Direction::output;
        d.channels = c.wChannels;
        out.push_back(d);
    }
    for (UINT i = 0; i < waveInGetNumDevs(); ++i) {
        WAVEINCAPSW c{};
        if (waveInGetDevCapsW(i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
        DeviceInfo d;
        d.id = "mme:in:" + std::to_string(i);
        d.name = narrow(c.szPname) + " (MME)";
        d.api = "mme";
        d.dir = Direction::input;
        d.channels = c.wChannels;
        out.push_back(d);
    }
    return out;
}

// ─── DirectSound ─────────────────────────────────────────────────────────────

std::string guid_text(const GUID& g) {
    wchar_t b[64];
    StringFromGUID2(g, b, 64);
    return narrow(b);
}

struct DsEnum {
    std::vector<DeviceInfo>* out;
    Direction dir;
};

BOOL CALLBACK ds_enum(LPGUID guid, LPCWSTR desc, LPCWSTR, LPVOID ctx) {
    if (guid == nullptr) return TRUE;  // primary driver: same as the default device
    auto* e = static_cast<DsEnum*>(ctx);
    DeviceInfo d;
    d.id = std::string(e->dir == Direction::output ? "ds:out:" : "ds:in:") + guid_text(*guid);
    d.name = narrow(desc) + " (DirectSound)";
    d.api = "dsound";
    d.dir = e->dir;
    e->out->push_back(d);
    return TRUE;
}

class DsDevice final : public AudioDevice {
public:
    DsDevice(Direction dir, GUID guid, bool has_guid, DeviceInfo info, int rate, int channels, int buffer)
        : dir_(dir), guid_(guid), has_guid_(has_guid), info_(std::move(info)), rate_(rate), ch_(channels), frames_(buffer) {}
    ~DsDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return rate_; }
    int channels() const override { return ch_; }
    int buffer_frames() const override { return frames_; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        cb_ = std::move(cb);
        auto fmt = float_format(rate_, ch_);
        ring_bytes_ = static_cast<DWORD>(frames_ * ch_ * 4 * kBlocks);
        HRESULT hr;
        if (dir_ == Direction::output) {
            hr = DirectSoundCreate8(has_guid_ ? &guid_ : nullptr, &ds_, nullptr);
            if (SUCCEEDED(hr)) hr = ds_->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY);
            DSBUFFERDESC d{};
            d.dwSize = sizeof d;
            d.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2;
            d.dwBufferBytes = ring_bytes_;
            d.lpwfxFormat = &fmt.Format;
            if (SUCCEEDED(hr)) hr = ds_->CreateSoundBuffer(&d, &out_, nullptr);
            if (SUCCEEDED(hr)) hr = out_->Play(0, 0, DSBPLAY_LOOPING);
        } else {
            hr = DirectSoundCaptureCreate8(has_guid_ ? &guid_ : nullptr, &dsc_, nullptr);
            DSCBUFFERDESC d{};
            d.dwSize = sizeof d;
            d.dwBufferBytes = ring_bytes_;
            d.lpwfxFormat = &fmt.Format;
            if (SUCCEEDED(hr)) hr = dsc_->CreateCaptureBuffer(&d, &in_, nullptr);
            if (SUCCEEDED(hr)) hr = in_->Start(DSCBSTART_LOOPING);
        }
        if (FAILED(hr)) {
            char b[96];
            std::snprintf(b, sizeof b, "DirectSound: cannot open (0x%08lx)", static_cast<unsigned long>(hr));
            error = b;
            release();
            return false;
        }
        block_.assign(static_cast<std::size_t>(frames_ * ch_), 0.0f);
        pos_ = 0;
        running_.store(true);
        thread_ = std::thread([this] { loop(); });
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        if (thread_.joinable()) thread_.join();
        release();
    }

private:
    static constexpr int kBlocks = 4;
    void release() {
        if (out_) out_->Stop(), out_->Release(), out_ = nullptr;
        if (in_) in_->Stop(), in_->Release(), in_ = nullptr;
        if (ds_) ds_->Release(), ds_ = nullptr;
        if (dsc_) dsc_->Release(), dsc_ = nullptr;
    }
    // Moves whole blocks between the ring and the callback as soon as the cursor has passed them.
    void loop() {
        boost_thread();
        const DWORD block = static_cast<DWORD>(frames_ * ch_ * 4);
        const DWORD sleep_ms = std::max<DWORD>(1, static_cast<DWORD>(frames_ * 1000 / rate_ / 4));
        while (running_.load()) {
            DWORD play = 0, write = 0;
            const HRESULT hr = dir_ == Direction::output ? out_->GetCurrentPosition(&play, &write) : in_->GetCurrentPosition(&write, &play);
            if (FAILED(hr)) break;
            // output: the block at pos_ may be written when the play cursor is outside it;
            // input: the block at pos_ may be read when the capture cursor has moved past it.
            (void)write;
            const DWORD cursor = play;
            const bool ready = dir_ == Direction::input && ((cursor + ring_bytes_ - pos_) % ring_bytes_) >= block;
            if (dir_ == Direction::output) {
                // keep up to kBlocks−1 blocks queued ahead of the play cursor
                const DWORD queued = (pos_ + ring_bytes_ - cursor) % ring_bytes_;
                if (queued < block * (kBlocks - 1)) {
                    cb_(block_.data(), frames_, ch_);
                    copy_to_ring(block);
                    continue;
                }
            } else if (ready) {
                copy_from_ring(block);
                cb_(block_.data(), frames_, ch_);
                continue;
            }
            Sleep(sleep_ms);
        }
    }
    void copy_to_ring(DWORD block) {
        void *p1 = nullptr, *p2 = nullptr;
        DWORD n1 = 0, n2 = 0;
        if (SUCCEEDED(out_->Lock(pos_, block, &p1, &n1, &p2, &n2, 0))) {
            std::memcpy(p1, block_.data(), n1);
            if (p2) std::memcpy(p2, reinterpret_cast<const char*>(block_.data()) + n1, n2);
            out_->Unlock(p1, n1, p2, n2);
        }
        pos_ = (pos_ + block) % ring_bytes_;
    }
    void copy_from_ring(DWORD block) {
        void *p1 = nullptr, *p2 = nullptr;
        DWORD n1 = 0, n2 = 0;
        if (SUCCEEDED(in_->Lock(pos_, block, &p1, &n1, &p2, &n2, 0))) {
            std::memcpy(block_.data(), p1, n1);
            if (p2) std::memcpy(reinterpret_cast<char*>(block_.data()) + n1, p2, n2);
            in_->Unlock(p1, n1, p2, n2);
        }
        pos_ = (pos_ + block) % ring_bytes_;
    }

    Direction dir_;
    GUID guid_;
    bool has_guid_;
    DeviceInfo info_;
    int rate_, ch_, frames_;
    LPDIRECTSOUND8 ds_ = nullptr;
    LPDIRECTSOUNDBUFFER out_ = nullptr;
    LPDIRECTSOUNDCAPTURE8 dsc_ = nullptr;
    LPDIRECTSOUNDCAPTUREBUFFER in_ = nullptr;
    DWORD ring_bytes_ = 0, pos_ = 0;
    std::vector<float> block_;
    DeviceCallback cb_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

// ─── Combined API ────────────────────────────────────────────────────────────

class WindowsApi final : public AudioApi {
public:
    WindowsApi() : wasapi_(make_wasapi_api()) {}
    std::string name() const override { return "wasapi"; }

    std::vector<DeviceInfo> list(std::string& error) override {
        std::vector<DeviceInfo> out = wasapi_ ? wasapi_->list(error) : std::vector<DeviceInfo>{};
        for (auto& d : mme_list()) out.push_back(d);
        DsEnum e{&out, Direction::output};
        DirectSoundEnumerateW(ds_enum, &e);
        e.dir = Direction::input;
        DirectSoundCaptureEnumerateW(ds_enum, &e);
        for (auto& d : asio_list()) out.push_back(d);
        for (auto& d : capture_list()) out.push_back(d);
        return out;
    }

    std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string& error) override {
        const int rate = cfg.sample_rate > 0 ? cfg.sample_rate : 48000;
        const int ch = cfg.channels > 0 ? cfg.channels : 2;
        const int buffer = cfg.buffer_frames > 0 ? cfg.buffer_frames : rate / 50;  // 20 ms
        if (cfg.id.rfind("asio:", 0) == 0) return asio_open(dir, cfg, error);
        if (cfg.id.rfind("app:", 0) == 0 || cfg.id.rfind("loop:", 0) == 0) {
            if (dir != Direction::input) {
                error = "app and loopback capture are inputs";
                return nullptr;
            }
            return capture_open(cfg, error);
        }
        if (cfg.id.rfind("mme:", 0) == 0) {
            const auto p = cfg.id.rfind(':');
            const UINT index = static_cast<UINT>(std::strtoul(cfg.id.c_str() + p + 1, nullptr, 10));
            DeviceInfo info;
            for (const auto& d : mme_list())
                if (d.id == cfg.id) info = d;
            if (info.id.empty()) {
                error = "MME device not found: " + cfg.id;
                return nullptr;
            }
            info.sample_rate = rate;
            return std::make_unique<MmeDevice>(dir, index, info, rate, ch, buffer);
        }
        if (cfg.id.rfind("ds:", 0) == 0) {
            const std::string g = cfg.id.substr(cfg.id.find('{'));
            std::wstring w(g.begin(), g.end());
            GUID guid{};
            if (FAILED(CLSIDFromString(w.c_str(), &guid))) {
                error = "bad DirectSound ID: " + cfg.id;
                return nullptr;
            }
            DeviceInfo info;
            info.id = cfg.id;
            info.api = "dsound";
            info.dir = dir;
            info.name = cfg.id;
            std::vector<DeviceInfo> all;
            DsEnum e{&all, dir};
            if (dir == Direction::output) DirectSoundEnumerateW(ds_enum, &e);
            else DirectSoundCaptureEnumerateW(ds_enum, &e);
            for (const auto& d : all)
                if (d.id == cfg.id) info.name = d.name;
            info.sample_rate = rate;
            return std::make_unique<DsDevice>(dir, guid, true, info, rate, ch, buffer);
        }
        if (!wasapi_) {
            error = "WASAPI is not available";
            return nullptr;
        }
        return wasapi_->open(dir, cfg, error);
    }

private:
    std::unique_ptr<AudioApi> wasapi_;
};

}  // namespace

std::unique_ptr<AudioApi> make_windows_api() { return std::make_unique<WindowsApi>(); }

}  // namespace sb::engine
#else
namespace sb::engine {
std::unique_ptr<AudioApi> make_windows_api() { return nullptr; }
}  // namespace sb::engine
#endif
