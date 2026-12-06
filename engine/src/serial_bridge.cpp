#include "sb/engine/serial_bridge.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace sb::engine {

#ifdef _WIN32
std::string SerialBridge::open(const std::string& port, int baud, Reader on_read) {
    close();
    const std::string path = "\\\\.\\" + port;
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "cannot open " + port;
    DCB dcb{};
    dcb.DCBlength = sizeof dcb;
    GetCommState(h, &dcb);
    dcb.BaudRate = static_cast<DWORD>(baud);
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    if (!SetCommState(h, &dcb)) {
        CloseHandle(h);
        return "cannot set " + std::to_string(baud) + " baud on " + port;
    }
    COMMTIMEOUTS to{};
    to.ReadIntervalTimeout = 5;
    to.ReadTotalTimeoutConstant = 50;
    SetCommTimeouts(h, &to);
    handle_ = reinterpret_cast<std::intptr_t>(h);
    running_.store(true);
    thread_ = std::thread([this, h, on_read = std::move(on_read)] {
        char buf[512];
        while (running_.load()) {
            DWORD n = 0;
            if (!ReadFile(h, buf, sizeof buf, &n, nullptr)) break;
            if (n > 0 && on_read) on_read(std::string_view(buf, n));
        }
    });
    return {};
}

void SerialBridge::close() {
    running_.store(false);
    if (thread_.joinable()) thread_.join();
    if (handle_ != 0) CloseHandle(reinterpret_cast<HANDLE>(handle_));
    handle_ = 0;
}

bool SerialBridge::write(std::string_view bytes) {
    if (handle_ == 0) return false;
    DWORD n = 0;
    return WriteFile(reinterpret_cast<HANDLE>(handle_), bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) != FALSE;
}
#else
std::string SerialBridge::open(const std::string& port, int, Reader) { return "COM ports are Windows only: " + port; }
void SerialBridge::close() {}
bool SerialBridge::write(std::string_view) { return false; }
#endif

}  // namespace sb::engine
