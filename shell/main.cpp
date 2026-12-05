// soundbar.exe – the SoundBar window (architecture.md 3.2): a Win32 window with WebView2 that shows the
// web UI served by the engine. Starts soundbar-engine.exe if it is not running, reads <state>/control.json
// for port and token, and keeps the engine running when the window closes.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <shellapi.h>
#include <wrl.h>

#include <WebView2.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "sb/engine/engine.hpp"
#include "sb/utf8.hpp"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

HWND g_window = nullptr;
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

fs::path exe_dir() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(std::wstring(buf, n)).parent_path();
}

bool read_control(int& port, std::string& token) {
    std::ifstream in(sb::engine::default_state_dir() / "control.json", std::ios::binary);
    if (!in) return false;
    try {
        const auto j = nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
        port = j.value("port", 0);
        token = j.value("token", std::string());
        return port > 0 && !token.empty();
    } catch (...) {
        return false;
    }
}

bool engine_reachable(int port) {
    // The control file can be stale after a crash: check that something listens on the port.
    WSADATA d;
    if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<u_short>(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const bool ok = s != INVALID_SOCKET && connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    if (s != INVALID_SOCKET) closesocket(s);
    WSACleanup();
    return ok;
}

bool ensure_engine(int& port, std::string& token, std::wstring& error) {
    if (read_control(port, token) && engine_reachable(port)) return true;
    const fs::path engine = exe_dir() / L"soundbar-engine.exe";
    if (!fs::exists(engine)) {
        error = L"soundbar-engine.exe was not found next to soundbar.exe.";
        return false;
    }
    std::error_code ec;
    fs::remove(sb::engine::default_state_dir() / "control.json", ec);
    std::wstring cmd = L"\"" + engine.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, exe_dir().c_str(), &si, &pi)) {
        error = L"The SoundBar engine could not be started.";
        return false;
    }
    CloseHandle(pi.hThread);
    for (int i = 0; i < 150; ++i) {
        if (read_control(port, token) && engine_reachable(port)) {
            CloseHandle(pi.hProcess);
            return true;
        }
        DWORD code = 0;
        if (GetExitCodeProcess(pi.hProcess, &code) && code != STILL_ACTIVE) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CloseHandle(pi.hProcess);
    error = L"The SoundBar engine did not start. See %LOCALAPPDATA%\\SoundBar\\state for details.";
    return false;
}

void resize() {
    if (!g_controller) return;
    RECT r;
    GetClientRect(g_window, &r);
    g_controller->put_Bounds(r);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            resize();
            return 0;
        case WM_DPICHANGED: {
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_DESTROY:
            g_controller.Reset();
            g_webview.Reset();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // One window per session: bring the existing one to the front.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\SoundBar.Window");
    if (single != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"SoundBarWindow", nullptr)) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

    int port = 0;
    std::string token;
    std::wstring error;
    if (!ensure_engine(port, token, error)) {
        MessageBoxW(nullptr, error.c_str(), L"SoundBar", MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(0x12, 0x11, 0x10));
    wc.lpszClassName = L"SoundBarWindow";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);
    g_window = CreateWindowExW(0, wc.lpszClassName, L"SoundBar", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1440, 900,
                               nullptr, nullptr, inst, nullptr);
    if (g_window == nullptr) return 1;
    ShowWindow(g_window, show);
    UpdateWindow(g_window);

    const std::wstring url = L"http://127.0.0.1:" + std::to_wstring(port) + L"/?token=" + widen(token);
    const fs::path data_dir = sb::engine::default_state_dir().parent_path() / "webview";
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data_dir.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [url](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || env == nullptr) {
                    MessageBoxW(g_window, L"Microsoft Edge WebView2 Runtime is missing. Install it from https://go.microsoft.com/fwlink/p/?LinkId=2124703 and start SoundBar again.",
                                L"SoundBar", MB_ICONERROR);
                    PostQuitMessage(1);
                    return S_OK;
                }
                return env->CreateCoreWebView2Controller(
                    g_window, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                                  [url](HRESULT res, ICoreWebView2Controller* controller) -> HRESULT {
                                      if (FAILED(res) || controller == nullptr) return S_OK;
                                      g_controller = controller;
                                      g_controller->get_CoreWebView2(&g_webview);
                                      ComPtr<ICoreWebView2Settings> settings;
                                      if (SUCCEEDED(g_webview->get_Settings(&settings))) {
                                          settings->put_AreDevToolsEnabled(FALSE);
                                          settings->put_IsStatusBarEnabled(FALSE);
                                          settings->put_AreDefaultContextMenusEnabled(FALSE);
                                      }
                                      // Links to other sites open in the default browser, not inside SoundBar.
                                      EventRegistrationToken tok{};
                                      g_webview->add_NewWindowRequested(
                                          Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                              [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                                  LPWSTR uri = nullptr;
                                                  if (SUCCEEDED(args->get_Uri(&uri)) && uri != nullptr) {
                                                      ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
                                                      CoTaskMemFree(uri);
                                                  }
                                                  args->put_Handled(TRUE);
                                                  return S_OK;
                                              })
                                              .Get(),
                                          &tok);
                                      resize();
                                      g_webview->Navigate(url.c_str());
                                      return S_OK;
                                  })
                                  .Get());
            })
            .Get());
    if (FAILED(hr)) {
        MessageBoxW(g_window, L"Microsoft Edge WebView2 Runtime is missing. Install it from https://go.microsoft.com/fwlink/p/?LinkId=2124703 and start SoundBar again.",
                    L"SoundBar", MB_ICONERROR);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
