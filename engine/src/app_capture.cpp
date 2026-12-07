// Capture without a driver (architecture.md 5.2, channel types "app" and "loopback"):
//   "app:<program.exe>"  – the sound of one program and its child processes (Windows build 20348+ process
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
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "sb/base64.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <unordered_map>
#include <cmath>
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

std::unordered_map<DWORD, std::wstring> process_names() {
    std::unordered_map<DWORD, std::wstring> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) out[e.th32ProcessID] = e.szExeFile;
    CloseHandle(snap);
    return out;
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


// ─── Installed programs (Start menu, App Paths, uninstall entries) ───────────

bool skip_exe(const std::wstring& exe) {
    static const wchar_t* words[] = {L"unins", L"setup", L"install", L"update", L"crash", L"helper", L"redist", L"msiexec",
                                     L"cmd.exe", L"powershell", L"regedit", L"rundll", L"conhost", L"dllhost"};
    const std::wstring l = lower(exe);
    return std::any_of(std::begin(words), std::end(words), [&](const wchar_t* w) { return l.find(w) != std::wstring::npos; });
}

std::wstring reg_string(HKEY key, const wchar_t* name) {
    DWORD type = 0, size = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size < 2) return {};
    std::wstring v(size / sizeof(wchar_t) + 1, L'\0');
    DWORD got = size;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(v.data()), &got) != ERROR_SUCCESS) return {};
    v.resize(wcslen(v.c_str()));
    return v;
}

// "C:\x\a.exe",0  or  C:\x\a.exe,0  →  a.exe ; anything that is not an .exe → empty.
std::wstring exe_name_of(std::wstring path) {
    if (!path.empty() && path[0] == L'"') {
        const auto end = path.find(L'"', 1);
        path = path.substr(1, end == std::wstring::npos ? std::wstring::npos : end - 1);
    }
    const auto dot = lower(path).find(L".exe");
    if (dot == std::wstring::npos) return {};
    path.resize(dot + 4);
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

void scan_uninstall(HKEY root, REGSAM view, std::map<std::wstring, std::wstring>& out) {
    HKEY base = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | view, &base) != ERROR_SUCCESS) return;
    for (DWORD i = 0;; ++i) {
        wchar_t name[256];
        DWORD n = 256;
        if (RegEnumKeyExW(base, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY k = nullptr;
        if (RegOpenKeyExW(base, name, 0, KEY_READ | view, &k) != ERROR_SUCCESS) continue;
        const std::wstring display = reg_string(k, L"DisplayName");
        const std::wstring exe = exe_name_of(reg_string(k, L"DisplayIcon"));
        DWORD sys = 0, size = sizeof sys, type = 0;
        RegQueryValueExW(k, L"SystemComponent", nullptr, &type, reinterpret_cast<BYTE*>(&sys), &size);
        RegCloseKey(k);
        if (!display.empty() && !exe.empty() && sys == 0 && !skip_exe(exe)) out.emplace(lower(exe), display);
    }
    RegCloseKey(base);
}

void scan_app_paths(HKEY root, REGSAM view, std::map<std::wstring, std::wstring>& out) {
    HKEY base = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths", 0, KEY_READ | view, &base) != ERROR_SUCCESS) return;
    for (DWORD i = 0;; ++i) {
        wchar_t name[256];
        DWORD n = 256;
        if (RegEnumKeyExW(base, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        const std::wstring exe = name;
        if (exe.size() < 5 || lower(exe).substr(exe.size() - 4) != L".exe" || skip_exe(exe)) continue;
        out.emplace(lower(exe), exe.substr(0, exe.size() - 4));
    }
    RegCloseKey(base);
}

void scan_start_menu(std::map<std::wstring, std::wstring>& out) {
    namespace fs = std::filesystem;
    for (const KNOWNFOLDERID* id : {&FOLDERID_CommonPrograms, &FOLDERID_Programs}) {
        PWSTR dir = nullptr;
        if (FAILED(SHGetKnownFolderPath(*id, 0, nullptr, &dir)) || dir == nullptr) continue;
        const fs::path root = dir;
        CoTaskMemFree(dir);
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || lower(it->path().extension().wstring()) != L".lnk") continue;
            ComPtr<IShellLinkW> link;
            ComPtr<IPersistFile> file;
            if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || FAILED(link.As(&file)) ||
                FAILED(file->Load(it->path().c_str(), STGM_READ)))
                continue;
            wchar_t target[MAX_PATH * 2] = {};
            if (FAILED(link->GetPath(target, MAX_PATH * 2, nullptr, 0))) continue;
            const std::wstring exe = exe_name_of(target);
            if (exe.empty() || skip_exe(exe) || skip_exe(it->path().stem().wstring())) continue;
            out[lower(exe)] = it->path().stem().wstring();  // the Start menu name wins over the registry's
        }
    }
}

// exe (lower case) → display name; scanned at most once every two minutes.
std::map<std::wstring, std::wstring> installed_programs() {
    static std::mutex mutex;
    static std::map<std::wstring, std::wstring> cache;
    static std::chrono::steady_clock::time_point stamp{};
    std::lock_guard<std::mutex> lock(mutex);
    const auto now = std::chrono::steady_clock::now();
    if (!cache.empty() && now - stamp < std::chrono::minutes(2)) return cache;
    std::map<std::wstring, std::wstring> out;
    scan_uninstall(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, out);
    scan_uninstall(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, out);
    scan_uninstall(HKEY_CURRENT_USER, 0, out);
    scan_app_paths(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, out);
    scan_app_paths(HKEY_CURRENT_USER, 0, out);
    scan_start_menu(out);
    for (auto it = out.begin(); it != out.end();) it = hidden_program(it->first) ? out.erase(it) : std::next(it);
    cache = std::move(out);
    stamp = now;
    return cache;
}

// ─── Muting the original sound of a captured program ─────────────────────────

std::atomic<bool> g_mute_source{true};

class SessionMuter {
public:
    ~SessionMuter() { restore(); }
    // Mutes every audio session of the program that is not muted yet (sessions appear when it starts to play).
    void scan(const std::wstring& exe) {
        ComPtr<IMMDeviceEnumerator> en;
        ComPtr<IMMDeviceCollection> coll;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
            FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll)))
            return;
        const auto names = process_names();
        const std::wstring want = lower(exe);
        UINT count = 0;
        coll->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IMMDevice> dev;
            ComPtr<IAudioSessionManager2> mgr;
            ComPtr<IAudioSessionEnumerator> sessions;
            if (FAILED(coll->Item(i, &dev)) ||
                FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(mgr.GetAddressOf()))) ||
                FAILED(mgr->GetSessionEnumerator(&sessions)))
                continue;
            int n = 0;
            sessions->GetCount(&n);
            for (int s = 0; s < n; ++s) {
                ComPtr<IAudioSessionControl> ctl;
                ComPtr<IAudioSessionControl2> ctl2;
                DWORD pid = 0;
                if (FAILED(sessions->GetSession(s, &ctl)) || FAILED(ctl.As(&ctl2)) || FAILED(ctl2->GetProcessId(&pid)) || pid == 0) continue;
                const auto name = names.find(pid);
                if (name == names.end() || lower(name->second) != want) continue;
                LPWSTR sid = nullptr;
                if (FAILED(ctl2->GetSessionInstanceIdentifier(&sid)) || sid == nullptr) continue;
                const std::wstring key = sid;
                CoTaskMemFree(sid);
                if (!known_.insert(key).second) continue;
                ComPtr<ISimpleAudioVolume> vol;
                BOOL was = FALSE;
                if (FAILED(ctl.As(&vol)) || FAILED(vol->GetMute(&was)) || was) continue;  // already muted by the user: leave it
                if (SUCCEEDED(vol->SetMute(TRUE, nullptr))) muted_.push_back({vol, ctl2});
            }
        }
    }
    bool any_active() const {
        for (const auto& m : muted_) {
            AudioSessionState st = AudioSessionStateInactive;
            if (SUCCEEDED(m.control->GetState(&st)) && st == AudioSessionStateActive) return true;
        }
        return false;
    }
    bool any() const { return !muted_.empty(); }
    void restore() {
        for (auto& m : muted_) m.volume->SetMute(FALSE, nullptr);
        muted_.clear();
        known_.clear();
    }

private:
    struct Muted {
        ComPtr<ISimpleAudioVolume> volume;
        ComPtr<IAudioSessionControl2> control;
    };
    std::vector<Muted> muted_;
    std::set<std::wstring> known_;
};

// Opens the process loopback of one process.
std::unique_ptr<CaptureDevice> open_process(DWORD pid, const std::string& label, std::string& error) {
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
    const HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, handler, &op);
    if (FAILED(hr) || !handler->wait(5000) || FAILED(handler->result) || !handler->client) {
        handler->Release();
        error = "could not open process loopback for " + label + " (documented on Windows build 20348 and later)";
        return nullptr;
    }
    ComPtr<IAudioClient> client = handler->client;
    handler->Release();
    if (!init_client(client.Get(), error)) return nullptr;
    DeviceInfo info;
    info.id = "app:" + label;
    info.dir = Direction::input;
    info.sample_rate = kRate;
    info.channels = kChannels;
    info.name = label + " (App)";
    info.api = "app";
    return std::make_unique<CaptureDevice>(info, client);
}

// "app:<program.exe>": waits until the program runs, captures it, follows restarts of the program and
// mutes its own playback while it is captured (it would be heard twice otherwise).
class AppCaptureDevice final : public AudioDevice {
public:
    AppCaptureDevice(DeviceInfo info, std::string label) : info_(std::move(info)), label_(std::move(label)), exe_(widen(label_)) {}
    ~AppCaptureDevice() override { stop(); }
    const DeviceInfo& info() const override { return info_; }
    int sample_rate() const override { return kRate; }
    int channels() const override { return kChannels; }
    int buffer_frames() const override { return kRate / 100; }
    bool running() const override { return running_.load(); }

    bool start(DeviceCallback cb, std::string&) override {
        cb_ = std::move(cb);
        running_.store(true);
        thread_ = std::thread([this] { run(); });
        return true;
    }
    void stop() override {
        if (!running_.exchange(false)) return;
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::unique_ptr<CaptureDevice> inner;
        SessionMuter muter;
        DWORD current = 0;
        int silent_ms = 0;
        bool mute_failed = false;
        auto forward = [this](float* data, int frames, int channels) {
            float peak = 0;
            for (int i = 0; i < frames * channels; ++i) peak = std::max(peak, std::fabs(data[i]));
            if (peak > peak_.load(std::memory_order_relaxed)) peak_.store(peak, std::memory_order_relaxed);
            cb_(data, frames, channels);
        };
        while (running_.load()) {
            const DWORD pid = find_process(exe_);
            if (pid != current) {  // started, ended or restarted
                if (inner) inner->stop();
                inner.reset();
                muter.restore();
                silent_ms = 0;
                mute_failed = false;
                current = pid;
                if (pid != 0) {
                    std::string err;
                    inner = open_process(pid, label_, err);
                    if (inner && !inner->start(forward, err)) inner.reset();
                    if (!inner) current = 0;  // try again in a moment
                }
            }
            if (inner && g_mute_source.load() && !mute_failed) {
                muter.scan(exe_);
                const float peak = peak_.exchange(0.0f, std::memory_order_relaxed);
                // The session is playing but nothing arrives: muting it also silenced the capture → undo.
                silent_ms = muter.any() && muter.any_active() && peak < 1e-5f ? silent_ms + 500 : 0;
                if (silent_ms >= 3000) {
                    muter.restore();
                    mute_failed = true;
                }
            } else if (muter.any()) {
                muter.restore();
            }
            for (int i = 0; i < 5 && running_.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (inner) inner->stop();
        muter.restore();
        CoUninitialize();
    }

    DeviceInfo info_;
    std::string label_;
    std::wstring exe_;
    DeviceCallback cb_;
    std::atomic<bool> running_{false};
    std::atomic<float> peak_{0.0f};
    std::thread thread_;
};

}  // namespace

void capture_set_mute_source(bool on) { g_mute_source.store(on); }

std::string capture_app_icon(const std::string& id) {
    if (!id.starts_with("app:") || id.size() > 265) return {};
    const auto exe = lower(widen(id.substr(4)));
    if (!exe.ends_with(L".exe") || exe.find_first_of(L"/\\:") != std::wstring::npos) return {};
    const DWORD pid = find_process(exe);
    if (pid == 0) return {};
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    const BOOL found = QueryFullProcessImageNameW(process, 0, path.data(), &length);
    CloseHandle(process);
    if (!found || lower(std::filesystem::path(path.substr(0, length)).filename().wstring()) != exe) return {};

    struct Apartment {
        HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    } apartment;
    if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE) return {};
    struct Icon {
        HICON handle = nullptr;
        ~Icon() { if (handle) DestroyIcon(handle); }
    } icon;
    if (ExtractIconExW(path.c_str(), 0, &icon.handle, nullptr, 1) != 1 || !icon.handle) return {};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateBitmapFromHICON(icon.handle, &bitmap)) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->WriteSource(bitmap.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) return {};

    STATSTG stat{};
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart == 0 || stat.cbSize.QuadPart > 256 * 1024 ||
        FAILED(stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr))) return {};
    std::vector<std::uint8_t> png(static_cast<std::size_t>(stat.cbSize.QuadPart));
    ULONG read = 0;
    if (FAILED(stream->Read(png.data(), static_cast<ULONG>(png.size()), &read)) || read != png.size()) return {};
    return "data:image/png;base64," + base64_encode(png.data(), png.size());
}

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
    // Programs: the ones running now first, then everything else that is installed on this PC.
    const auto installed = installed_programs();
    std::set<std::wstring> running;
    for (const auto& a : apps) {
        running.insert(lower(a));
        const auto known = installed.find(lower(a));
        DeviceInfo d;
        d.id = "app:" + narrow(a);
        d.name = (known != installed.end() ? narrow(known->second) : narrow(a)) + " (App)";
        d.api = "app";
        d.kind = "program";
        d.bus = "running";
        d.dir = Direction::input;
        out.push_back(d);
    }
    for (const auto& [exe, display] : installed) {
        if (running.count(exe) != 0) continue;
        DeviceInfo d;
        d.id = "app:" + narrow(exe);
        d.name = narrow(display) + " (App)";
        d.api = "app";
        d.kind = "program";
        d.bus = "installed";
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
        const std::string label = cfg.id.substr(4);
        info.name = label + " (App)";
        info.api = "app";
        return std::make_unique<AppCaptureDevice>(info, label);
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
std::string capture_app_icon(const std::string&) { return {}; }
void capture_set_mute_source(bool) {}
std::unique_ptr<AudioDevice> capture_open(const DeviceConfig& cfg, std::string& error) {
    error = "capture is Windows only: " + cfg.id;
    return nullptr;
}
}  // namespace sb::engine
#endif
