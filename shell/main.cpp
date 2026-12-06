// soundbar.exe – the SoundBar window (architecture.md 3.2): a Win32 window with WebView2 that shows the
// web UI served by the engine. Starts soundbar-engine.exe if it is not running, reads <state>/control.json
// for port and token, and keeps the engine running when the window closes.
// The window has a fixed size and no Windows title bar: the interface's top bar moves the window
// (a "drag" web message on mouse down) and has its own minimize and close buttons.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl.h>

#include <WebView2.h>

#include <algorithm>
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

// Fixed window size in 96-DPI pixels, scaled to the monitor and kept inside its work area.
constexpr int kBaseWidth = 1440;
constexpr int kBaseHeight = 900;

SIZE window_size(UINT dpi, const RECT& work) {
    SIZE s{MulDiv(kBaseWidth, static_cast<int>(dpi), 96), MulDiv(kBaseHeight, static_cast<int>(dpi), 96)};
    s.cx = std::min<LONG>(s.cx, work.right - work.left);
    s.cy = std::min<LONG>(s.cy, work.bottom - work.top);
    return s;
}

RECT work_area(HWND hwnd, const POINT* at) {
    HMONITOR mon = at ? MonitorFromPoint(*at, MONITOR_DEFAULTTONEAREST) : MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    return mi.rcWork;
}

void center_window(HWND hwnd) {
    const RECT work = work_area(hwnd, nullptr);
    const SIZE s = window_size(GetDpiForWindow(hwnd), work);
    SetWindowPos(hwnd, nullptr, work.left + (work.right - work.left - s.cx) / 2, work.top + (work.bottom - work.top - s.cy) / 2, s.cx, s.cy,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void style_frame(HWND hwnd) {
    // Windows 11: rounded corners and a dark border; ignored on Windows 10.
    const DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof corner);
    const COLORREF border = RGB(0x2A, 0x28, 0x26);
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof border);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    const MARGINS shadow{0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(hwnd, &shadow);
}

// Windows folder dialog; the answer goes back to the interface as "folder:<path>" ("folder:" = cancelled).
void pick_folder() {
    std::wstring result;
    ComPtr<IFileOpenDialog> dialog;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (SUCCEEDED(dialog->Show(g_window))) {
            ComPtr<IShellItem> item;
            PWSTR path = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                result = path;
                CoTaskMemFree(path);
            }
        }
    }
    if (g_webview) g_webview->PostWebMessageAsString((L"folder:" + result).c_str());
}

// Windows file dialog (WAV or all files); the answer goes back as "file:<path>" ("file:" = cancelled).
void pick_file() {
    std::wstring result;
    ComPtr<IFileOpenDialog> dialog;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        const COMDLG_FILTERSPEC types[] = {{L"WAV (*.wav)", L"*.wav"}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(2, types);
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        if (SUCCEEDED(dialog->Show(g_window))) {
            ComPtr<IShellItem> item;
            PWSTR path = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                result = path;
                CoTaskMemFree(path);
            }
        }
    }
    if (g_webview) g_webview->PostWebMessageAsString((L"file:" + result).c_str());
}

// Messages from the interface (window.chrome.webview.postMessage): "drag", "minimize", "close", "pick-folder", "pick-file".
void on_web_message(const std::wstring& msg) {
    if (msg == L"drag") {
        POINT pt;
        GetCursorPos(&pt);
        ReleaseCapture();
        PostMessageW(g_window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(pt.x, pt.y));
    } else if (msg == L"pick-folder") {
        pick_folder();
    } else if (msg == L"pick-file") {
        pick_file();
    } else if (msg == L"minimize") {
        ShowWindow(g_window, SW_MINIMIZE);
    } else if (msg == L"close") {
        PostMessageW(g_window, WM_CLOSE, 0, 0);
    }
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
            const POINT at{r->left, r->top};
            const SIZE s = window_size(HIWORD(wp), work_area(hwnd, &at));
            SetWindowPos(hwnd, nullptr, r->left, r->top, s.cx, s.cy, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_NCCALCSIZE:
            if (wp == TRUE) return 0;  // no title bar or frame: the client area is the whole window
            break;
        case WM_NCHITTEST:
            return HTCLIENT;  // no resize borders anywhere
        case WM_DESTROY:
            g_controller.Reset();
            g_webview.Reset();
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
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
    // Fixed size: no WS_THICKFRAME (no resizing) and no WS_MAXIMIZEBOX. WS_CAPTION keeps the Windows 11
    // shadow and the taskbar animations; WM_NCCALCSIZE removes the title bar itself.
    g_window = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"SoundBar", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                               CW_USEDEFAULT, CW_USEDEFAULT, kBaseWidth, kBaseHeight, nullptr, nullptr, inst, nullptr);
    if (g_window == nullptr) return 1;
    style_frame(g_window);
    center_window(g_window);
    SetWindowPos(g_window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(g_window, show == SW_SHOWMINIMIZED || show == SW_SHOWMINNOACTIVE || show == SW_MINIMIZE ? show : SW_SHOWNORMAL);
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
                                          settings->put_IsZoomControlEnabled(FALSE);
                                      }
                                      EventRegistrationToken msg_tok{};
                                      g_webview->add_WebMessageReceived(
                                          Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                              [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                                  LPWSTR text = nullptr;
                                                  if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text != nullptr) {
                                                      on_web_message(text);
                                                      CoTaskMemFree(text);
                                                  }
                                                  return S_OK;
                                              })
                                              .Get(),
                                          &msg_tok);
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
