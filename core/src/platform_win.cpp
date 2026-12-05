// Plattformteil für Windows: LoadLibraryExW, CreateProcessW in einem Job-Objekt (Dienste enden mit der
// Engine), WinHTTP (nur https, Proxy automatisch), BCryptGenRandom.
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <cstring>
#include <cwchar>
#include <fstream>
#include <functional>
#include <vector>

#include "kw/platform.hpp"

namespace kw {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string last_error_text() {
    const DWORD code = GetLastError();
    wchar_t* buf = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    std::string text = n != 0 && buf != nullptr ? narrow(std::wstring(buf, n)) : "Fehler " + std::to_string(code);
    if (buf != nullptr) LocalFree(buf);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text;
}

// ── Module ───────────────────────────────────────────────────────────────────
class WinModule : public LoadedModule {
public:
    explicit WinModule(HMODULE h) : h_(h) {}
    ~WinModule() override {
        if (h_ != nullptr) FreeLibrary(h_);
    }
    void* symbol(const char* name) override {
        FARPROC p = GetProcAddress(h_, name);
        void* out = nullptr;
        static_assert(sizeof(p) == sizeof(out), "Funktionszeiger");
        std::memcpy(&out, &p, sizeof out);
        return out;
    }

private:
    HMODULE h_;
};

class WinLoader : public ModuleLoader {
public:
    std::unique_ptr<LoadedModule> load(const std::filesystem::path& file, std::string& error) override {
        // Abhängige DLLs nur aus dem App-Ordner und System32 – nicht aus dem aktuellen Ordner.
        HMODULE h = LoadLibraryExW(file.c_str(), nullptr,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (h == nullptr) {
            error = last_error_text();
            return nullptr;
        }
        return std::make_unique<WinModule>(h);
    }
};

// ── Prozesse ────────────────────────────────────────────────────────────────
class WinProcess : public Process {
public:
    WinProcess(HANDLE process, HANDLE job) : process_(process), job_(job) {}
    ~WinProcess() override {
        terminate();
        if (process_ != nullptr) CloseHandle(process_);
        if (job_ != nullptr) CloseHandle(job_);
    }
    bool running() override { return WaitForSingleObject(process_, 0) == WAIT_TIMEOUT; }
    std::optional<int> exit_code() override {
        if (running()) return std::nullopt;
        DWORD code = 0;
        if (!GetExitCodeProcess(process_, &code)) return -1;
        return static_cast<int>(code);
    }
    void terminate() override {
        if (process_ != nullptr && running()) {
            TerminateProcess(process_, 1);
            WaitForSingleObject(process_, 5000);
        }
    }

private:
    HANDLE process_;
    HANDLE job_;
};

std::wstring quote_arg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out += c;
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            out += c;
            backslashes = 0;
        }
    }
    out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
}

class WinLauncher : public ProcessLauncher {
public:
    std::unique_ptr<Process> start(const std::filesystem::path& exe, const std::vector<std::string>& args,
                                   const EnvVars& env, std::string& error) override {
        std::wstring cmd = quote_arg(exe.wstring());
        for (const auto& a : args) cmd += L" " + quote_arg(widen(a));

        // Umgebung: aktuelle plus eigene Variablen (eigene überschreiben gleichnamige)
        std::vector<std::wstring> vars;
        if (wchar_t* block = GetEnvironmentStringsW()) {
            for (const wchar_t* p = block; *p != L'\0'; p += wcslen(p) + 1) {
                std::wstring kv(p);
                const std::wstring key = kv.substr(0, kv.find(L'=', 1));
                bool overridden = false;
                for (const auto& [k, v] : env) overridden = overridden || _wcsicmp(widen(k).c_str(), key.c_str()) == 0;
                if (!overridden) vars.push_back(kv);
            }
            FreeEnvironmentStringsW(block);
        }
        for (const auto& [k, v] : env) vars.push_back(widen(k) + L"=" + widen(v));
        std::wstring block;
        for (const auto& v : vars) {
            block += v;
            block += L'\0';
        }
        block += L'\0';

        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (job != nullptr) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info);
        }
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        const std::wstring dir = exe.parent_path().wstring();
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                            CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, block.data(),
                            dir.empty() ? nullptr : dir.c_str(), &si, &pi)) {
            error = last_error_text();
            if (job != nullptr) CloseHandle(job);
            return nullptr;
        }
        if (job != nullptr) AssignProcessToJobObject(job, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        return std::make_unique<WinProcess>(pi.hProcess, job);
    }
};

// ── HTTP ────────────────────────────────────────────────────────────────────
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET x) : h(x) {}
    ~Handle() {
        if (h != nullptr) WinHttpCloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

class WinHttp : public HttpClient {
public:
    HttpResponse get(const std::string& url) override {
        HttpResponse r;
        std::string body;
        if (!request(url, [&](const char* d, std::size_t n) { body.append(d, n); return true; }, r.status, r.error)) {
            r.status = 0;
            return r;
        }
        r.body = std::move(body);
        return r;
    }

    bool download(const std::string& url, const std::filesystem::path& to, std::string& error) override {
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "Datei nicht schreibbar";
            return false;
        }
        int status = 0;
        const bool ok = request(
            url,
            [&](const char* d, std::size_t n) {
                out.write(d, static_cast<std::streamsize>(n));
                return static_cast<bool>(out);
            },
            status, error);
        if (!ok) return false;
        if (status != 200) {
            error = "HTTP " + std::to_string(status);
            return false;
        }
        return true;
    }

private:
    bool request(const std::string& url, const std::function<bool(const char*, std::size_t)>& sink, int& status,
                 std::string& error) {
        const std::wstring wurl = widen(url);
        URL_COMPONENTS uc{};
        uc.dwStructSize = sizeof uc;
        uc.dwHostNameLength = static_cast<DWORD>(-1);
        uc.dwUrlPathLength = static_cast<DWORD>(-1);
        uc.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
            error = "URL ungültig";
            return false;
        }
        if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
            error = "nur https erlaubt";
            return false;
        }
        const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
        std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
        if (uc.lpszExtraInfo != nullptr) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);

        Handle session(WinHttpOpen(L"KlangWerk/2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS, 0));
        if (session.h == nullptr) {
            error = last_error_text();
            return false;
        }
        Handle connect(WinHttpConnect(session.h, host.c_str(), uc.nPort, 0));
        if (connect.h == nullptr) {
            error = last_error_text();
            return false;
        }
        Handle req(WinHttpOpenRequest(connect.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (req.h == nullptr || !WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(req.h, nullptr)) {
            error = last_error_text();
            return false;
        }
        DWORD code = 0;
        DWORD len = sizeof code;
        WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &code, &len, WINHTTP_NO_HEADER_INDEX);
        status = static_cast<int>(code);
        std::vector<char> buf;
        while (true) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req.h, &avail)) {
                error = last_error_text();
                return false;
            }
            if (avail == 0) break;
            buf.resize(avail);
            DWORD read = 0;
            if (!WinHttpReadData(req.h, buf.data(), avail, &read)) {
                error = last_error_text();
                return false;
            }
            if (read == 0) break;
            if (!sink(buf.data(), read)) {
                error = "Schreiben fehlgeschlagen";
                return false;
            }
        }
        return true;
    }
};

}  // namespace

std::unique_ptr<ModuleLoader> make_native_module_loader() { return std::make_unique<WinLoader>(); }
std::unique_ptr<ProcessLauncher> make_native_process_launcher() { return std::make_unique<WinLauncher>(); }
std::unique_ptr<HttpClient> make_native_http_client() { return std::make_unique<WinHttp>(); }

bool secure_random(void* buf, std::size_t size) {
    return BCryptGenRandom(nullptr, static_cast<PUCHAR>(buf), static_cast<ULONG>(size),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

}  // namespace kw
