// soundbar_asio64.dll – the virtual ASIO driver (architecture.md 3.4). A DAW sees "SoundBar Virtual ASIO"
// with 8 inputs (the engine's first virtual bus, B1) and 8 outputs (into the first virtual input strip).
// Audio and clock come from the running engine through shared memory (soundbar/sb_asio_shm.h): the
// engine signals a tick after every mix cycle and this driver calls bufferSwitch whenever a full buffer
// is ready, so the DAW runs on the engine's clock (no drift).
// Uses the Steinberg ASIO SDK headers (asio.h, iasiodrv.h); everything else is our own code.

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <olectl.h>

#include "asiosys.h"
#include "asio.h"
#include "iasiodrv.h"
#include "soundbar/sb_asio_shm.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace {

// {3E8B2B7A-5C1D-4E8F-9A6B-2D7C4F1E9B53}
const CLSID kClsid = {0x3e8b2b7a, 0x5c1d, 0x4e8f, {0x9a, 0x6b, 0x2d, 0x7c, 0x4f, 0x1e, 0x9b, 0x53}};
const wchar_t kClsidText[] = L"{3E8B2B7A-5C1D-4E8F-9A6B-2D7C4F1E9B53}";
const wchar_t kAsioName[] = L"SoundBar Virtual ASIO";
const CLSID kInsertClsid = {0x90cbcfcc, 0xccf0, 0x424c, {0xbf, 0x94, 0x78, 0xca, 0xe7, 0xf3, 0x22, 0x2d}};
const wchar_t kInsertClsidText[] = L"{90CBCFCC-CCF0-424C-BF94-78CAE7F3222D}";
const wchar_t kInsertName[] = L"SoundBar Insert ASIO";
constexpr long kCh = SB_ASIO_CH;

HMODULE g_module = nullptr;
std::atomic<long> g_objects{0}, g_locks{0};

void set64(ASIOSamples& s, long long v) {
    s.hi = static_cast<unsigned long>(static_cast<unsigned long long>(v) >> 32);
    s.lo = static_cast<unsigned long>(static_cast<unsigned long long>(v) & 0xFFFFFFFFu);
}
void set64(ASIOTimeStamp& s, long long v) {
    s.hi = static_cast<unsigned long>(static_cast<unsigned long long>(v) >> 32);
    s.lo = static_cast<unsigned long>(static_cast<unsigned long long>(v) & 0xFFFFFFFFu);
}

class Driver final : public IASIO {
public:
    explicit Driver(bool insert) : insert_(insert) { ++g_objects; }
    ~Driver() {
        stop();
        disposeBuffers();
        if (shm_ != nullptr) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&shm_->owner_pid), 0);
            UnmapViewOfFile(shm_);
        }
        if (map_ != nullptr) CloseHandle(map_);
        if (tick_ != nullptr) CloseHandle(tick_);
        --g_objects;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (ppv == nullptr) return E_POINTER;
        if (riid == IID_IUnknown || riid == (insert_ ? kInsertClsid : kClsid)) {
            *ppv = static_cast<IASIO*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const long r = --refs_;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // IASIO
    ASIOBool init(void*) override {
        if (shm_) return ASIOTrue;
        const auto pid = static_cast<LONG>(GetCurrentProcessId());
        bool engine_present = false;
        for (int slot = 0; slot < (insert_ ? 1 : SB_ASIO_CLIENTS); ++slot) {
            const auto suffix = std::to_wstring(slot);
            const auto name = (insert_ ? SB_ASIO_INSERT_SHM_PREFIX : SB_ASIO_SHM_PREFIX) + suffix;
            HANDLE map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
            if (!map) continue;
            auto* shm = static_cast<SbAsioShm*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SbAsioShm)));
            if (shm && shm->magic == SB_ASIO_MAGIC && shm->version == SB_ASIO_VERSION) {
                engine_present = true;
                auto* owner = reinterpret_cast<volatile LONG*>(&shm->owner_pid);
                LONG former = InterlockedCompareExchange(owner, pid, 0);
                if (former != 0 && former != pid) {
                    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(former));
                    const bool exited = process ? WaitForSingleObject(process, 0) == WAIT_OBJECT_0 : GetLastError() == ERROR_INVALID_PARAMETER;
                    if (process) CloseHandle(process);
                    if (exited && InterlockedCompareExchange(owner, pid, former) == former) former = 0;
                }
                if (former == 0) {
                    shm->daw_active = 0;
                    map_ = map;
                    shm_ = shm;
                    const auto tick = (insert_ ? SB_ASIO_INSERT_TICK_PREFIX : SB_ASIO_TICK_PREFIX) + suffix;
                    tick_ = OpenEventW(SYNCHRONIZE, FALSE, tick.c_str());
                    return ASIOTrue;
                }
            }
            if (shm) UnmapViewOfFile(shm);
            CloseHandle(map);
        }
        std::strcpy(error_, engine_present ? "All SoundBar Virtual ASIO client slots are in use." : "Start SoundBar before connecting Virtual ASIO.");
        return ASIOFalse;
    }
    void getDriverName(char* name) override { std::strcpy(name, insert_ ? "SoundBar Insert ASIO" : "SoundBar Virtual ASIO"); }
    long getDriverVersion() override { return 2; }
    void getErrorMessage(char* s) override { std::strcpy(s, error_); }
    ASIOError start() override {
        if (callbacks_ == nullptr || shm_ == nullptr) return ASE_NotPresent;
        if (running_.exchange(true)) return ASE_OK;
        read_pos_ = shm_->engine_pos;
        InterlockedExchange64(&shm_->daw_pos, 0);
        samples_ = 0;
        shm_->daw_active = 1;
        thread_ = std::thread([this] { loop(); });
        return ASE_OK;
    }
    ASIOError stop() override {
        if (!running_.exchange(false)) return ASE_OK;
        if (thread_.joinable()) thread_.join();
        if (shm_ != nullptr) shm_->daw_active = 0;
        return ASE_OK;
    }
    ASIOError getChannels(long* in, long* out) override {
        if (in) *in = kCh;
        if (out) *out = kCh;
        return ASE_OK;
    }
    ASIOError getLatencies(long* in, long* out) override {
        if (in) *in = buffer_;
        if (out) *out = 2 * buffer_;
        return ASE_OK;
    }
    ASIOError getBufferSize(long* mn, long* mx, long* pref, long* gran) override {
        if (mn) *mn = 64;
        if (mx) *mx = 4096;
        if (pref) *pref = 512;
        if (gran) *gran = -1;  // powers of two
        return ASE_OK;
    }
    ASIOError canSampleRate(ASIOSampleRate sr) override { return shm_ != nullptr && static_cast<unsigned>(sr) == shm_->sample_rate ? ASE_OK : ASE_NoClock; }
    ASIOError getSampleRate(ASIOSampleRate* sr) override {
        if (sr == nullptr || shm_ == nullptr) return ASE_NotPresent;
        *sr = shm_->sample_rate;
        return ASE_OK;
    }
    ASIOError setSampleRate(ASIOSampleRate sr) override { return canSampleRate(sr); }
    ASIOError getClockSources(ASIOClockSource* c, long* n) override {
        if (c != nullptr) {
            c->index = 0;
            c->associatedChannel = -1;
            c->associatedGroup = -1;
            c->isCurrentSource = ASIOTrue;
            std::strcpy(c->name, "SoundBar engine");
        }
        if (n) *n = 1;
        return ASE_OK;
    }
    ASIOError setClockSource(long ref) override { return ref == 0 ? ASE_OK : ASE_InvalidParameter; }
    ASIOError getSamplePosition(ASIOSamples* pos, ASIOTimeStamp* ts) override {
        if (pos) set64(*pos, samples_.load());
        if (ts) set64(*ts, static_cast<long long>(timeGetTime()) * 1000000LL);
        return ASE_OK;
    }
    ASIOError getChannelInfo(ASIOChannelInfo* info) override {
        if (info == nullptr || info->channel < 0 || info->channel >= kCh) return ASE_InvalidParameter;
        info->isActive = ASIOFalse;
        for (const auto& b : bufs_)
            if (b.input == (info->isInput != ASIOFalse) && b.ch == info->channel) info->isActive = ASIOTrue;
        info->channelGroup = 0;
        info->type = ASIOSTFloat32LSB;
        std::snprintf(info->name, sizeof info->name, "%s %ld", info->isInput ? "SoundBar B1" : "SoundBar In", info->channel + 1);
        return ASE_OK;
    }
    ASIOError createBuffers(ASIOBufferInfo* infos, long n, long size, ASIOCallbacks* cb) override {
        if (infos == nullptr || cb == nullptr || size < 16 || size > 8192) return ASE_InvalidParameter;
        disposeBuffers();
        buffer_ = size;
        for (long i = 0; i < n; ++i) {
            if (infos[i].channelNum < 0 || infos[i].channelNum >= kCh) return ASE_InvalidParameter;
            Buf b;
            b.input = infos[i].isInput != ASIOFalse;
            b.ch = infos[i].channelNum;
            b.data.assign(static_cast<std::size_t>(2 * size), 0.0f);
            bufs_.push_back(std::move(b));
        }
        for (long i = 0; i < n; ++i) {
            infos[i].buffers[0] = bufs_[static_cast<std::size_t>(i)].data.data();
            infos[i].buffers[1] = bufs_[static_cast<std::size_t>(i)].data.data() + size;
        }
        callbacks_ = cb;
        return ASE_OK;
    }
    ASIOError disposeBuffers() override {
        stop();
        bufs_.clear();
        callbacks_ = nullptr;
        return ASE_OK;
    }
    ASIOError controlPanel() override {
        // The SoundBar window is the control panel.
        ShellExecuteW(nullptr, L"open", L"soundbar.exe", nullptr, nullptr, SW_SHOWNORMAL);
        return ASE_OK;
    }
    ASIOError future(long, void*) override { return ASE_InvalidParameter; }
    ASIOError outputReady() override { return ASE_NotPresent; }

private:
    struct Buf {
        bool input = false;
        long ch = 0;
        std::vector<float> data;
    };

    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        long index = 0;
        while (running_.load()) {
            if (tick_ != nullptr) WaitForSingleObject(tick_, 20);
            else Sleep(2);
            if (shm_->magic != SB_ASIO_MAGIC) continue;  // engine restarting
            for (;;) {
                const long long end = shm_->engine_pos;
                if (end - read_pos_ > SB_ASIO_RING / 2 || read_pos_ > end) read_pos_ = end - buffer_;  // resync
                if (end - read_pos_ < buffer_ || !running_.load()) break;
                MemoryBarrier();
                for (auto& b : bufs_) {
                    if (!b.input) continue;
                    float* dst = b.data.data() + index * buffer_;
                    for (long i = 0; i < buffer_; ++i) dst[i] = shm_->to_daw[b.ch][(read_pos_ + i) % SB_ASIO_RING];
                }
                callbacks_->bufferSwitch(index, ASIOTrue);
                const long long out = shm_->daw_pos;
                for (long c = 0; c < kCh; ++c) {
                    const Buf* src = nullptr;
                    for (const auto& b : bufs_)
                        if (!b.input && b.ch == c) src = &b;
                    for (long i = 0; i < buffer_; ++i)
                        shm_->from_daw[c][(out + i) % SB_ASIO_RING] = src != nullptr ? src->data[static_cast<std::size_t>(index * buffer_ + i)] : 0.0f;
                }
                MemoryBarrier();
                InterlockedExchange64(&shm_->daw_pos, out + buffer_);
                read_pos_ += buffer_;
                samples_ += buffer_;
                index ^= 1;
            }
        }
    }

    bool insert_;
    std::atomic<long> refs_{1};
    HANDLE map_ = nullptr, tick_ = nullptr;
    SbAsioShm* shm_ = nullptr;
    char error_[124] = "";
    ASIOCallbacks* callbacks_ = nullptr;
    std::vector<Buf> bufs_;
    long buffer_ = 512;
    long long read_pos_ = 0;
    std::atomic<long long> samples_{0};
    std::atomic<bool> running_{false};
    std::thread thread_;
};

class Factory final : public IClassFactory {
public:
    explicit Factory(bool insert) : insert_(insert) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (outer != nullptr) return CLASS_E_NOAGGREGATION;
        auto* d = new (std::nothrow) Driver(insert_);
        if (d == nullptr) return E_OUTOFMEMORY;
        const HRESULT hr = d->QueryInterface(riid, ppv);
        d->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) ++g_locks;
        else --g_locks;
        return S_OK;
    }

private:
    bool insert_;
};
Factory g_factory(false), g_insert_factory(true);

LONG set_value(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    HKEY k;
    LONG r = RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) return r;
    r = RegSetValueExW(k, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r;
}

}  // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = h;
        DisableThreadLibraryCalls(h);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID* ppv) {
    if (clsid == kClsid) return g_factory.QueryInterface(riid, ppv);
    if (clsid == kInsertClsid) return g_insert_factory.QueryInterface(riid, ppv);
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return g_objects.load() == 0 && g_locks.load() == 0 ? S_OK : S_FALSE; }

STDAPI DllRegisterServer() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_module, path, MAX_PATH);
    const auto register_driver = [&](const wchar_t* name, const wchar_t* clsid) {
        const std::wstring clsid_key = std::wstring(L"CLSID\\") + clsid;
        const std::wstring server = clsid_key + L"\\InprocServer32";
        const std::wstring asio_key = std::wstring(L"SOFTWARE\\ASIO\\") + name;
        return set_value(HKEY_CLASSES_ROOT, clsid_key, nullptr, name) == ERROR_SUCCESS &&
               set_value(HKEY_CLASSES_ROOT, server, nullptr, path) == ERROR_SUCCESS &&
               set_value(HKEY_CLASSES_ROOT, server, L"ThreadingModel", L"Apartment") == ERROR_SUCCESS &&
               set_value(HKEY_LOCAL_MACHINE, asio_key, L"CLSID", clsid) == ERROR_SUCCESS &&
               set_value(HKEY_LOCAL_MACHINE, asio_key, L"Description", name) == ERROR_SUCCESS;
    };
    return register_driver(kAsioName, kClsidText) && register_driver(kInsertName, kInsertClsidText) ? S_OK : SELFREG_E_CLASS;
}

STDAPI DllUnregisterServer() {
    for (const wchar_t* clsid : {kClsidText, kInsertClsidText})
        RegDeleteTreeW(HKEY_CLASSES_ROOT, (std::wstring(L"CLSID\\") + clsid).c_str());
    for (const wchar_t* name : {kAsioName, kInsertName})
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, (std::wstring(L"SOFTWARE\\ASIO\\") + name).c_str());
    return S_OK;
}
