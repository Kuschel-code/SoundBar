// WASAPI devices (architecture.md 5.6): event-driven shared mode with float32 and automatic format
// conversion, or exclusive mode with the device period. Each device runs its own MMCSS "Pro Audio" thread.

#ifdef _WIN32

#include <windows.h>

#include <mmdeviceapi.h>

#include <audioclient.h>
#include <avrt.h>
#include <ksmedia.h>
#include <wrl/client.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "sb/engine/audio_device.hpp"

using Microsoft::WRL::ComPtr;

namespace sb::engine {
namespace {

// PKEY_Device_FriendlyName (functiondiscoverykeys_devpkey.h does not build with WIN32_LEAN_AND_MEAN).
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

// PKEY_AudioEndpoint_FormFactor and PKEY_Device_EnumeratorName: what kind of connector/bus the endpoint sits on.
const PROPERTYKEY kFormFactor = {{0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 0};
const PROPERTYKEY kEnumeratorName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 24};

const char* kind_from_form_factor(unsigned f) {
    switch (f) {
        case 1: return "speakers";
        case 2: return "line";
        case 3: return "headphones";
        case 4: return "microphone";
        case 5: return "headset";
        case 6: return "handset";
        case 7: return "digital";
        case 8: return "spdif";
        case 9: return "display";  // HDMI / DisplayPort
        default: return "other";
    }
}

std::string narrow(const wchar_t* w) {
    if (w == nullptr) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

std::string hr_text(const char* what, HRESULT hr) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "0x%08lX", static_cast<unsigned long>(hr));
    return std::string(what) + " failed (" + buf + ")";
}

// COM must be initialized on every thread that touches WASAPI objects.
struct ComScope {
    HRESULT hr;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

WAVEFORMATEXTENSIBLE float_format(int sr, int ch) {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = static_cast<WORD>(ch);
    f.Format.nSamplesPerSec = static_cast<DWORD>(sr);
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = static_cast<WORD>(4 * ch);
    f.Format.nAvgBytesPerSec = f.Format.nSamplesPerSec * f.Format.nBlockAlign;
    f.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = ch == 1 ? SPEAKER_FRONT_CENTER : ch == 2 ? (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT) : 0;
    f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return f;
}

DeviceInfo describe(IMMDevice* dev, Direction dir, const std::wstring& default_id) {
    DeviceInfo info;
    info.api = "wasapi";
    info.dir = dir;
    LPWSTR id = nullptr;
    if (SUCCEEDED(dev->GetId(&id))) {
        info.id = narrow(id);
        info.is_default = default_id == id;
        CoTaskMemFree(id);
    }
    ComPtr<IPropertyStore> props;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kFriendlyName, &v)) && v.vt == VT_LPWSTR) info.name = narrow(v.pwszVal);
        PropVariantClear(&v);
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kFormFactor, &v)) && v.vt == VT_UI4) info.kind = kind_from_form_factor(v.ulVal);
        PropVariantClear(&v);
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kEnumeratorName, &v)) && v.vt == VT_LPWSTR) {
            std::string e = narrow(v.pwszVal);
            for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            info.bus = e == "usb" ? "usb" : e == "hdaudio" ? "onboard" : e.rfind("bth", 0) == 0 ? "bluetooth" : e == "swd" || e == "root" ? "virtual" : "other";
        }
        PropVariantClear(&v);
    }
    if (info.kind == "display") info.bus = "hdmi";
    ComPtr<IAudioClient> client;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) {
        WAVEFORMATEX* mix = nullptr;
        if (SUCCEEDED(client->GetMixFormat(&mix)) && mix != nullptr) {
            info.channels = mix->nChannels;
            info.sample_rate = static_cast<int>(mix->nSamplesPerSec);
            CoTaskMemFree(mix);
        }
    }
    return info;
}

class WasapiDevice final : public AudioDevice {
public:
    WasapiDevice(Direction dir, DeviceConfig cfg) : dir_(dir), cfg_(std::move(cfg)) {}
    ~WasapiDevice() override {
        stop();
        if (event_ != nullptr) CloseHandle(event_);
    }

    // Opens on the calling thread to report errors early, then reopens on the audio thread
    // (COM objects stay on the thread that created them).
    bool probe(std::string& error) {
        ComScope com;
        const bool ok = open_client(error);
        render_.Reset();
        capture_.Reset();
        client_.Reset();
        device_.Reset();
        return ok;
    }

    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return sr_; }
    int channels() const override { return ch_; }
    int buffer_frames() const override { return static_cast<int>(buffer_); }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        if (running_.load()) {
            error = "already running";
            return false;
        }
        cb_ = std::move(cb);
        running_.store(true);
        started_.store(0);
        thread_ = std::thread([this] { run(); });
        while (started_.load() == 0) Sleep(1);
        if (started_.load() < 0) {
            error = start_error_;
            stop();
            return false;
        }
        return true;
    }

    void stop() override {
        running_.store(false);
        if (event_ != nullptr) SetEvent(event_);
        if (thread_.joinable()) thread_.join();
    }

private:
    bool open_client(std::string& error) {
        render_.Reset();
        capture_.Reset();
        client_.Reset();
        device_.Reset();
        ComPtr<IMMDeviceEnumerator> en;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
        if (FAILED(hr)) {
            error = hr_text("MMDeviceEnumerator", hr);
            return false;
        }
        const EDataFlow flow = dir_ == Direction::output ? eRender : eCapture;
        std::wstring default_id;
        {
            ComPtr<IMMDevice> def;
            if (SUCCEEDED(en->GetDefaultAudioEndpoint(flow, eConsole, &def))) {
                LPWSTR id = nullptr;
                if (SUCCEEDED(def->GetId(&id))) {
                    default_id = id;
                    CoTaskMemFree(id);
                }
            }
        }
        hr = cfg_.id.empty() ? en->GetDefaultAudioEndpoint(flow, eConsole, &device_) : en->GetDevice(widen(cfg_.id).c_str(), &device_);
        if (FAILED(hr)) {
            error = hr_text("opening the device", hr);
            return false;
        }
        info_ = describe(device_.Get(), dir_, default_id);
        hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client_.GetAddressOf()));
        if (FAILED(hr)) {
            error = hr_text("IAudioClient", hr);
            return false;
        }
        WAVEFORMATEX* mix = nullptr;
        hr = client_->GetMixFormat(&mix);
        if (FAILED(hr) || mix == nullptr) {
            error = hr_text("GetMixFormat", hr);
            return false;
        }
        ch_ = cfg_.channels > 0 ? cfg_.channels : mix->nChannels;
        sr_ = cfg_.sample_rate > 0 ? cfg_.sample_rate : static_cast<int>(mix->nSamplesPerSec);
        const bool rate_differs = static_cast<DWORD>(sr_) != mix->nSamplesPerSec || ch_ != mix->nChannels;
        CoTaskMemFree(mix);

        WAVEFORMATEXTENSIBLE fmt = float_format(sr_, ch_);
        REFERENCE_TIME period = 0;
        if (cfg_.buffer_frames > 0) period = static_cast<REFERENCE_TIME>(10000000.0 * cfg_.buffer_frames / sr_);
        if (cfg_.exclusive) {
            REFERENCE_TIME def_period = 0, min_period = 0;
            client_->GetDevicePeriod(&def_period, &min_period);
            if (period == 0) period = def_period;
            hr = client_->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period,
                                     reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr);
        } else {
            DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
            if (rate_differs) flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, period, 0, reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr);
        }
        if (FAILED(hr)) {
            error = hr_text(cfg_.exclusive ? "exclusive mode (float32)" : "shared mode", hr);
            return false;
        }
        if (event_ == nullptr) event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        client_->SetEventHandle(event_);
        UINT32 size = 0;
        client_->GetBufferSize(&size);
        buffer_ = size;
        hr = dir_ == Direction::output ? client_->GetService(IID_PPV_ARGS(&render_)) : client_->GetService(IID_PPV_ARGS(&capture_));
        if (FAILED(hr)) {
            error = hr_text("GetService", hr);
            return false;
        }
        info_.channels = ch_;
        info_.sample_rate = sr_;
        return true;
    }

    void run() {
        ComScope com;
        if (!open_client(start_error_)) {
            started_.store(-1);
            return;
        }
        DWORD task_index = 0;
        HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
        if (dir_ == Direction::output) {
            // Pre-fill with silence so the first period does not underrun.
            BYTE* data = nullptr;
            if (SUCCEEDED(render_->GetBuffer(buffer_, &data))) render_->ReleaseBuffer(buffer_, AUDCLNT_BUFFERFLAGS_SILENT);
        }
        HRESULT hr = client_->Start();
        if (FAILED(hr)) {
            start_error_ = hr_text("Start", hr);
            started_.store(-1);
            if (task != nullptr) AvRevertMmThreadCharacteristics(task);
            return;
        }
        started_.store(1);
        std::vector<float> silence;
        while (running_.load()) {
            if (WaitForSingleObject(event_, 200) != WAIT_OBJECT_0) continue;
            if (!running_.load()) break;
            if (dir_ == Direction::output) {
                UINT32 padding = 0;
                if (FAILED(client_->GetCurrentPadding(&padding))) break;
                const UINT32 avail = cfg_.exclusive ? buffer_ : buffer_ - padding;
                if (avail == 0) continue;
                BYTE* data = nullptr;
                if (FAILED(render_->GetBuffer(avail, &data))) break;
                cb_(reinterpret_cast<float*>(data), static_cast<int>(avail), ch_);
                render_->ReleaseBuffer(avail, 0);
            } else {
                UINT32 packet = 0;
                while (SUCCEEDED(capture_->GetNextPacketSize(&packet)) && packet > 0) {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr) {
                        silence.assign(static_cast<std::size_t>(frames) * static_cast<std::size_t>(ch_), 0.0f);
                        cb_(silence.data(), static_cast<int>(frames), ch_);
                    } else {
                        cb_(reinterpret_cast<float*>(data), static_cast<int>(frames), ch_);
                    }
                    capture_->ReleaseBuffer(frames);
                }
            }
        }
        client_->Stop();
        if (task != nullptr) AvRevertMmThreadCharacteristics(task);
        render_.Reset();
        capture_.Reset();
        client_.Reset();
        device_.Reset();
    }

    Direction dir_;
    DeviceConfig cfg_;
    DeviceInfo info_;
    int sr_ = 48000, ch_ = 2;
    UINT32 buffer_ = 0;
    DeviceCallback cb_;
    ComPtr<IMMDevice> device_;
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioRenderClient> render_;
    ComPtr<IAudioCaptureClient> capture_;
    HANDLE event_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<int> started_{0};
    std::string start_error_;
    std::thread thread_;
};

class WasapiApi final : public AudioApi {
public:
    std::string name() const override { return "wasapi"; }

    std::vector<DeviceInfo> list(std::string& error) override {
        ComScope com;
        std::vector<DeviceInfo> out;
        ComPtr<IMMDeviceEnumerator> en;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
        if (FAILED(hr)) {
            error = hr_text("MMDeviceEnumerator", hr);
            return out;
        }
        for (const auto& [flow, dir] : {std::pair{eRender, Direction::output}, std::pair{eCapture, Direction::input}}) {
            std::wstring default_id;
            ComPtr<IMMDevice> def;
            if (SUCCEEDED(en->GetDefaultAudioEndpoint(flow, eConsole, &def))) {
                LPWSTR id = nullptr;
                if (SUCCEEDED(def->GetId(&id))) {
                    default_id = id;
                    CoTaskMemFree(id);
                }
            }
            ComPtr<IMMDeviceCollection> coll;
            if (FAILED(en->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &coll))) continue;
            UINT count = 0;
            coll->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                ComPtr<IMMDevice> dev;
                if (SUCCEEDED(coll->Item(i, &dev))) out.push_back(describe(dev.Get(), dir, default_id));
            }
        }
        return out;
    }

    std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string& error) override {
        auto dev = std::make_unique<WasapiDevice>(dir, cfg);
        if (!dev->probe(error)) return nullptr;
        return dev;
    }
};

}  // namespace

std::unique_ptr<AudioApi> make_wasapi_api() { return std::make_unique<WasapiApi>(); }

}  // namespace sb::engine

#endif  // _WIN32
