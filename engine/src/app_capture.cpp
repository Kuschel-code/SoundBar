// Capture without a driver (architecture.md 5.2, channel types "app" and "loopback"):
//   "app:<program.exe>"  – the sound of one program and its child processes (Windows 10 2004+ process
//                          loopback, ActivateAudioInterfaceAsync with PROCESS_LOOPBACK);
//   "loop:<endpoint id>" – everything that plays on an output device (WASAPI loopback).
// Both deliver float stereo at 48 kHz (Windows converts); the engine resamples like for any device.

#include "sb/engine/audio_device.hpp"

#ifdef _WIN32
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwctype>
#include <iterator>
#include <set>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace sb::engine {
namespace {

// PKEY_Device_FriendlyName (functiondiscoverykeys_devpkey.h does not build with WIN32_LEAN_AND_MEAN)
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
constexpr int kRate = 48000;
constexpr int kChannels = 2;

std::string narrow(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 1 ? static_cast<std::size_t>(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 1 ? static_cast<std::size_t>(n - 1) : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}
std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

WAVEFORMATEX float_format() {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = kChannels;
    f.nSamplesPerSec = kRate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = kChannels * 4;
    f.nAvgBytesPerSec = kRate * kChannels * 4;
    return f;
}

// Process id of the top process with this executable name (its children are included by the loopback).
DWORD find_process(const std::wstring& exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    std::vector<PROCESSENTRY32W> all;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) all.push_back(e);
    CloseHandle(snap);
    const std::wstring want = lower(exe);
    DWORD first = 0;
    for (const auto& p : all) {
        if (lower(p.szExeFile) != want) continue;
        if (first == 0) first = p.th32ProcessID;
        const bool parent_same = std::any_of(all.begin(), all.end(), [&](const PROCESSENTRY32W& q) {
            return q.th32ProcessID == p.th32ParentProcessID && lower(q.szExeFile) == want;
        });
        if (!parent_same) return p.th32ProcessID;
    }
    return first;
}

// Executable name of a process. The process snapshot needs no access rights, so this also works for
// elevated programs and Store apps (OpenProcess fails for those).
std::wstring process_name(DWORD pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};
    std::wstring name;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == pid) {
            name = e.szExeFile;
            break;
        }
    }
    CloseHandle(snap);
    return name;
}

// Programs with a visible window (a player that is open but not playing right now has no audio session yet).
BOOL CALLBACK collect_window(HWND hwnd, LPARAM lp) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr || GetWindowTextLengthW(hwnd) == 0) return TRUE;
    if (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof cloaked)) && cloaked != 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0) reinterpret_cast<std::set<DWORD>*>(lp)->insert(pid);
    return TRUE;
}

bool hidden_program(const std::wstring& exe) {
    static const wchar_t* skip[] = {L"soundbar.exe", L"soundbar-engine.exe", L"explorer.exe", L"applicationframehost.exe",
                                    L"textinputhost.exe", L"systemsettings.exe", L"shellexperiencehost.exe", L"searchhost.exe",
                                    L"startmenuexperiencehost.exe", L"lockapp.exe", L"widgets.exe", L"dwm.exe"};
    const std::wstring l = lower(exe);
    return std::any_of(std::begin(skip), std::end(skip), [&](const wchar_t* x) { return l == x; });
}

class ActivateHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
public:
    ActivateHandler() : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ActivateHandler() { CloseHandle(done_); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler)) {
            *ppv = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        } else if (riid == __uuidof(IAgileObject)) {
            *ppv = static_cast<IAgileObject*>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&refs_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        HRESULT ahr = E_FAIL;
        ComPtr<IUnknown> unk;
        if (SUCCEEDED(op->GetActivateResult(&ahr, &unk)) && SUCCEEDED(ahr)) ahr = unk.As(&client);
        result = ahr;
        SetEvent(done_);
        return S_OK;
    }
    bool wait(DWORD ms) { return WaitForSingleObject(done_, ms) == WAIT_OBJECT_0; }
    ComPtr<IAudioClient> client;
    HRESULT result = E_FAIL;

private:
    LONG refs_ = 1;
    HANDLE done_;
};

class CaptureDevice final : public AudioDevice {
public:
    CaptureDevice(DeviceInfo info, ComPtr<IAudioClient> client) : info_(std::move(info)), client_(std::move(client)) {}
    ~CaptureDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return kRate; }
    int channels() const override { return kChannels; }
    int buffer_frames() const override { return kRate / 100; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string& error) override {
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (FAILED(client_->SetEventHandle(event_)) || FAILED(client_->GetService(IID_PPV_ARGS(&capture_))) || FAILED(client_->Start())) {
            error = "cannot start capture of " + info_.name;
            return false;
        }
        cb_ = std::move(cb);
        running_.store(true);
        thread_ = std::thread([this] { loop(); });
        return true;
    }
    void stop() override {
        if (!running_.exchange(false)) return;
        SetEvent(event_);
        if (thread_.joinable()) thread_.join();
        client_->Stop();
        CloseHandle(event_);
    }

private:
    void loop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        std::vector<float> silence;
        while (running_.load()) {
            WaitForSingleObject(event_, 50);
            UINT32 packet = 0;
            while (running_.load() && SUCCEEDED(capture_->GetNextPacketSize(&packet)) && packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    silence.assign(static_cast<std::size_t>(frames) * kChannels, 0.0f);
                    cb_(silence.data(), static_cast<int>(frames), kChannels);
                } else {
                    cb_(reinterpret_cast<float*>(data), static_cast<int>(frames), kChannels);
                }
                capture_->ReleaseBuffer(frames);
            }
        }
        CoUninitialize();
    }

    DeviceInfo info_;
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;
    HANDLE event_ = nullptr;
    DeviceCallback cb_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

bool init_client(IAudioClient* c, std::string& error) {
    WAVEFORMATEX f = float_format();
    const HRESULT hr = c->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                         AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                     200000 /* 20 ms */, 0, &f, nullptr);
    if (FAILED(hr)) {
        char b[64];
        std::snprintf(b, sizeof b, "capture format refused (0x%08lx)", static_cast<unsigned long>(hr));
        error = b;
        return false;
    }
    return true;
}

}  // namespace

std::vector<DeviceInfo> capture_list() {
    std::vector<DeviceInfo> out;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)))) return out;
    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return out;
    UINT count = 0;
    coll->GetCount(&count);
    std::set<std::wstring> apps;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> dev;
        if (FAILED(coll->Item(i, &dev))) continue;
        LPWSTR id = nullptr;
        std::wstring wid, wname;
        if (SUCCEEDED(dev->GetId(&id))) {
            wid = id;
            CoTaskMemFree(id);
        }
        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(props->GetValue(kFriendlyName, &v)) && v.vt == VT_LPWSTR) wname = v.pwszVal;
            PropVariantClear(&v);
        }
        DeviceInfo d;
        d.id = "loop:" + narrow(wid);
        d.name = narrow(wname) + " (Loopback)";
        d.api = "loopback";
        d.dir = Direction::input;
        out.push_back(d);
        // Programs that currently have an audio session on this device
        ComPtr<IAudioSessionManager2> mgr;
        if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(mgr.GetAddressOf())))) continue;
        ComPtr<IAudioSessionEnumerator> sessions;
        if (FAILED(mgr->GetSessionEnumerator(&sessions))) continue;
        int n = 0;
        sessions->GetCount(&n);
        for (int s = 0; s < n; ++s) {
            ComPtr<IAudioSessionControl> ctl;
            ComPtr<IAudioSessionControl2> ctl2;
            DWORD pid = 0;
            if (FAILED(sessions->GetSession(s, &ctl)) || FAILED(ctl.As(&ctl2)) || FAILED(ctl2->GetProcessId(&pid)) || pid == 0) continue;
            const std::wstring name = process_name(pid);
            if (!name.empty() && !hidden_program(name)) apps.insert(name);
        }
    }
    std::set<DWORD> window_pids;
    EnumWindows(collect_window, reinterpret_cast<LPARAM>(&window_pids));
    for (const DWORD pid : window_pids) {
        const std::wstring name = process_name(pid);
        if (!name.empty() && !hidden_program(name)) apps.insert(name);
    }
    // One entry per program, whatever the capitalisation.
    std::set<std::wstring> seen;
    for (auto it = apps.begin(); it != apps.end();) it = seen.insert(lower(*it)).second ? std::next(it) : apps.erase(it);
    for (const auto& a : apps) {
        DeviceInfo d;
        d.id = "app:" + narrow(a);
        d.name = narrow(a) + " (App)";
        d.api = "app";
        d.dir = Direction::input;
        out.push_back(d);
    }
    return out;
}

std::unique_ptr<AudioDevice> capture_open(const DeviceConfig& cfg, std::string& error) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DeviceInfo info;
    info.id = cfg.id;
    info.dir = Direction::input;
    info.sample_rate = kRate;
    info.channels = kChannels;
    if (cfg.id.rfind("app:", 0) == 0) {
        const std::wstring exe = widen(cfg.id.substr(4));
        const DWORD pid = find_process(exe);
        if (pid == 0) {
            error = "program not running: " + cfg.id.substr(4);
            return nullptr;
        }
        AUDIOCLIENT_ACTIVATION_PARAMS params{};
        params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        params.ProcessLoopbackParams.TargetProcessId = pid;
        params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT pv;
        PropVariantInit(&pv);
        pv.vt = VT_BLOB;
        pv.blob.cbSize = sizeof params;
        pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
        auto* handler = new ActivateHandler();
        ComPtr<IActivateAudioInterfaceAsyncOperation> op;
        HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, handler, &op);
        if (FAILED(hr) || !handler->wait(5000) || FAILED(handler->result) || !handler->client) {
            handler->Release();
            error = "app capture needs Windows 10 version 2004 or newer (" + cfg.id.substr(4) + ")";
            return nullptr;
        }
        ComPtr<IAudioClient> client = handler->client;
        handler->Release();
        if (!init_client(client.Get(), error)) return nullptr;
        info.name = cfg.id.substr(4) + " (App)";
        info.api = "app";
        return std::make_unique<CaptureDevice>(info, client);
    }
    // "loop:<endpoint id>": loopback of an output device
    ComPtr<IMMDeviceEnumerator> en;
    ComPtr<IMMDevice> dev;
    ComPtr<IAudioClient> client;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
        FAILED(en->GetDevice(widen(cfg.id.substr(5)).c_str(), &dev)) ||
        FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) {
        error = "output device not found for loopback: " + cfg.id;
        return nullptr;
    }
    if (!init_client(client.Get(), error)) return nullptr;
    info.name = "Loopback";
    info.api = "loopback";
    return std::make_unique<CaptureDevice>(info, client);
}

}  // namespace sb::engine
#else
namespace sb::engine {
std::vector<DeviceInfo> capture_list() { return {}; }
std::unique_ptr<AudioDevice> capture_open(const DeviceConfig& cfg, std::string& error) {
    error = "capture is Windows only: " + cfg.id;
    return nullptr;
}
}  // namespace sb::engine
#endif
