#include "sb/engine/vban_video.hpp"

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

#include <algorithm>
#include <chrono>
#include <vector>

namespace sb::engine {

std::string base64(const std::string& d) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < d.size(); i += 3) {
        const unsigned v = (static_cast<unsigned char>(d[i]) << 16) | (static_cast<unsigned char>(d[i + 1]) << 8) | static_cast<unsigned char>(d[i + 2]);
        out += t[(v >> 18) & 63];
        out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];
        out += t[v & 63];
    }
    if (i < d.size()) {
        unsigned v = static_cast<unsigned char>(d[i]) << 16;
        if (i + 1 < d.size()) v |= static_cast<unsigned char>(d[i + 1]) << 8;
        out += t[(v >> 18) & 63];
        out += t[(v >> 12) & 63];
        out += i + 1 < d.size() ? t[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

#ifdef _WIN32
std::string capture_screen(bool png, int quality, int max_width) {
    const int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN), sh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const int sx = GetSystemMetrics(SM_XVIRTUALSCREEN), sy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    if (sw <= 0 || sh <= 0) return {};
    const int w = std::min(sw, std::max(64, max_width));
    const int h = static_cast<int>(static_cast<long long>(sh) * w / sw);
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    std::string out;
    if (bmp != nullptr) {
        HGDIOBJ old = SelectObject(mem, bmp);
        SetStretchBltMode(mem, HALFTONE);
        StretchBlt(mem, 0, 0, w, h, screen, sx, sy, sw, sh, SRCCOPY | CAPTUREBLT);
        GdiFlush();
        const UINT stride = static_cast<UINT>((w * 3 + 3) & ~3);
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IWICImagingFactory* f = nullptr;
        IStream* st = nullptr;
        IWICBitmapEncoder* enc = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        IPropertyBag2* props = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
        if (SUCCEEDED(hr)) hr = CreateStreamOnHGlobal(nullptr, TRUE, &st);
        if (SUCCEEDED(hr)) hr = f->CreateEncoder(png ? GUID_ContainerFormatPng : GUID_ContainerFormatJpeg, nullptr, &enc);
        if (SUCCEEDED(hr)) hr = enc->Initialize(st, WICBitmapEncoderNoCache);
        if (SUCCEEDED(hr)) hr = enc->CreateNewFrame(&frame, &props);
        if (SUCCEEDED(hr) && !png && props != nullptr) {
            PROPBAG2 opt{};
            wchar_t name[] = L"ImageQuality";
            opt.pstrName = name;
            VARIANT v;
            VariantInit(&v);
            v.vt = VT_R4;
            v.fltVal = std::clamp(quality, 1, 100) / 100.0f;
            props->Write(1, &opt, &v);
        }
        if (SUCCEEDED(hr)) hr = frame->Initialize(props);
        if (SUCCEEDED(hr)) hr = frame->SetSize(static_cast<UINT>(w), static_cast<UINT>(h));
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&fmt);
        if (SUCCEEDED(hr)) hr = frame->WritePixels(static_cast<UINT>(h), stride, stride * static_cast<UINT>(h), static_cast<BYTE*>(bits));
        if (SUCCEEDED(hr)) hr = frame->Commit();
        if (SUCCEEDED(hr)) hr = enc->Commit();
        if (SUCCEEDED(hr)) {
            HGLOBAL g = nullptr;
            if (SUCCEEDED(GetHGlobalFromStream(st, &g))) {
                STATSTG s{};
                st->Stat(&s, STATFLAG_NONAME);
                const void* p = GlobalLock(g);
                if (p != nullptr) out.assign(static_cast<const char*>(p), static_cast<std::size_t>(s.cbSize.QuadPart));
                GlobalUnlock(g);
            }
        }
        if (props) props->Release();
        if (frame) frame->Release();
        if (enc) enc->Release();
        if (st) st->Release();
        if (f) f->Release();
        SelectObject(mem, old);
        DeleteObject(bmp);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return out;
}
#else
std::string capture_screen(bool, int, int) { return {}; }
#endif

void VideoSender::start(VideoConfig cfg, Send send) {
    stop();
    running_.store(true);
    thread_ = std::thread([this, cfg, send = std::move(send)] {
        const auto period = std::chrono::milliseconds(1000 / std::clamp(cfg.fps, 1, 60));
        auto next = std::chrono::steady_clock::now();
        while (running_.load()) {
            const std::string img = capture_screen(cfg.png, cfg.quality, cfg.max_width);
            if (!img.empty()) {
                send(cfg.stream, cfg.host, img);
                frames_.fetch_add(1);
            }
            next += period;
            const auto now = std::chrono::steady_clock::now();
            if (next < now) next = now;
            while (running_.load() && std::chrono::steady_clock::now() < next) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
}

void VideoSender::stop() {
    running_.store(false);
    if (thread_.joinable()) thread_.join();
}

}  // namespace sb::engine
