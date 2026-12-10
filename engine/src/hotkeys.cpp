#include "sb/engine/hotkeys.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <map>

namespace sb::engine {
namespace {

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

const std::map<std::string, unsigned>& key_names() {
    static const std::map<std::string, unsigned> k = [] {
        std::map<std::string, unsigned> m = {
            {"SPACE", 0x20}, {"ENTER", 0x0D}, {"RETURN", 0x0D}, {"TAB", 0x09}, {"ESC", 0x1B}, {"ESCAPE", 0x1B},
            {"BACKSPACE", 0x08}, {"INSERT", 0x2D}, {"INS", 0x2D}, {"DELETE", 0x2E}, {"DEL", 0x2E}, {"HOME", 0x24},
            {"END", 0x23}, {"PAGEUP", 0x21}, {"PGUP", 0x21}, {"PAGEDOWN", 0x22}, {"PGDN", 0x22}, {"LEFT", 0x25},
            {"UP", 0x26}, {"RIGHT", 0x27}, {"DOWN", 0x28}, {"PAUSE", 0x13}, {"SCROLLLOCK", 0x91}, {"PRINTSCREEN", 0x2C},
            {"NUMMULTIPLY", 0x6A}, {"NUMADD", 0x6B}, {"NUMSUBTRACT", 0x6D}, {"NUMDECIMAL", 0x6E}, {"NUMDIVIDE", 0x6F},
            {"MEDIANEXT", 0xB0}, {"MEDIAPREV", 0xB1}, {"MEDIASTOP", 0xB2}, {"MEDIAPLAY", 0xB3},
            {"VOLUMEMUTE", 0xAD}, {"VOLUMEDOWN", 0xAE}, {"VOLUMEUP", 0xAF},
        };
        for (int i = 1; i <= 24; ++i) m["F" + std::to_string(i)] = 0x70u + static_cast<unsigned>(i - 1);
        for (char c = 'A'; c <= 'Z'; ++c) m[std::string(1, c)] = static_cast<unsigned>(c);
        for (char c = '0'; c <= '9'; ++c) {
            m[std::string(1, c)] = static_cast<unsigned>(c);
            m["NUM" + std::string(1, c)] = 0x60u + static_cast<unsigned>(c - '0');
        }
        return m;
    }();
    return k;
}

}  // namespace

std::optional<HotkeyCombo> Hotkeys::parse(const std::string& text) {
    HotkeyCombo c;
    std::string part;
    std::vector<std::string> parts;
    for (char ch : text) {
        if (ch == '+') {
            parts.push_back(part);
            part.clear();
        } else if (ch != ' ') {
            part += ch;
        }
    }
    parts.push_back(part);
    if (parts.empty()) return std::nullopt;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string m = upper(parts[i]);
        if (m == "CTRL" || m == "CONTROL" || m == "STRG") c.mods |= 1;
        else if (m == "ALT") c.mods |= 2;
        else if (m == "SHIFT") c.mods |= 4;
        else if (m == "WIN" || m == "META") c.mods |= 8;
        else return std::nullopt;
    }
    const auto& names = key_names();
    const auto it = names.find(upper(parts.back()));
    if (it == names.end()) return std::nullopt;
    c.vk = it->second;
    return c;
}

void Hotkeys::set(const std::vector<std::string>& combos) {
    std::lock_guard<std::mutex> lk(mutex_);
    combos_.clear();
    for (const auto& s : combos) combos_.push_back(s.empty() ? std::nullopt : parse(s));
    pressed_.assign(combos_.size(), false);
}

bool Hotkeys::on_key(unsigned vk, bool down, unsigned mods) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (volume_keys_.load() && (vk == 0xAF || vk == 0xAE || vk == 0xAD)) {
        if (down) {
            queue_.push_back({-1, true, vk == 0xAF ? 1 : vk == 0xAE ? -1 : 0});
            cv_.notify_one();
        }
        return true;  // the bus takes the key instead of the Windows volume
    }
    for (std::size_t i = 0; i < combos_.size(); ++i) {
        if (!combos_[i] || combos_[i]->vk != vk) continue;
        if (down && combos_[i]->mods == mods && !pressed_[i]) {
            pressed_[i] = true;
            queue_.push_back({static_cast<int>(i), true, 2});
            cv_.notify_one();
        } else if (!down && pressed_[i]) {
            pressed_[i] = false;
            queue_.push_back({static_cast<int>(i), false, 2});
            cv_.notify_one();
        }
    }
    return false;
}

void Hotkeys::dispatch_loop() {
    std::unique_lock<std::mutex> lk(mutex_);
    while (running_.load()) {
        cv_.wait(lk, [&] { return !queue_.empty() || !running_.load(); });
        while (!queue_.empty()) {
            const Event e = queue_.front();
            queue_.pop_front();
            lk.unlock();
            if (e.volume != 2) {
                if (on_volume_) on_volume_(e.volume);
            } else if (on_key_) {
                on_key_(e.index, e.down);
            }
            lk.lock();
        }
    }
}

#ifdef _WIN32
namespace {
Hotkeys* g_hotkeys = nullptr;

LRESULT CALLBACK keyboard_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_hotkeys != nullptr) {
        const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
        const bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
        if ((down || up) && (k->flags & LLKHF_INJECTED) == 0) {
            auto held = [](int v) { return (GetAsyncKeyState(v) & 0x8000) != 0; };
            unsigned mods = 0;
            if (held(VK_CONTROL)) mods |= 1;
            if (held(VK_MENU)) mods |= 2;
            if (held(VK_SHIFT)) mods |= 4;
            if (held(VK_LWIN) || held(VK_RWIN)) mods |= 8;
            if (g_hotkeys->on_key(k->vkCode, down, mods)) return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
}  // namespace

bool Hotkeys::supported() { return true; }

void Hotkeys::start(Handler on_key, VolumeHandler on_volume) {
    stop();
    on_key_ = std::move(on_key);
    on_volume_ = std::move(on_volume);
    running_.store(true);
    g_hotkeys = this;
    dispatch_thread_ = std::thread([this] { dispatch_loop(); });
    std::mutex m;
    std::condition_variable ready;
    bool started = false;
    hook_thread_ = std::thread([&, this] {
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the message queue
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard_hook, GetModuleHandleW(nullptr), 0);
        {
            std::lock_guard<std::mutex> lk(m);
            hook_thread_id_ = GetCurrentThreadId();
            started = true;
            ready.notify_one();  // under the lock: start() may return (and destroy m, ready) right after
        }
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (hook != nullptr) UnhookWindowsHookEx(hook);
    });
    std::unique_lock<std::mutex> lk(m);
    ready.wait(lk, [&] { return started; });
}

void Hotkeys::stop() {
    if (!running_.exchange(false)) return;
    if (hook_thread_id_ != 0) PostThreadMessageW(hook_thread_id_, WM_QUIT, 0, 0);
    if (hook_thread_.joinable()) hook_thread_.join();
    hook_thread_id_ = 0;
    { std::lock_guard<std::mutex> lk(mutex_); }
    cv_.notify_all();
    if (dispatch_thread_.joinable()) dispatch_thread_.join();
    g_hotkeys = nullptr;
}
#else
bool Hotkeys::supported() { return false; }
void Hotkeys::start(Handler on_key, VolumeHandler on_volume) {
    on_key_ = std::move(on_key);
    on_volume_ = std::move(on_volume);
    running_.store(true);
    dispatch_thread_ = std::thread([this] { dispatch_loop(); });
}
void Hotkeys::stop() {
    if (!running_.exchange(false)) return;
    { std::lock_guard<std::mutex> lk(mutex_); }
    cv_.notify_all();
    if (dispatch_thread_.joinable()) dispatch_thread_.join();
}
#endif

}  // namespace sb::engine
