#pragma once
// Global hotkeys for macro buttons and the Windows volume keys (architecture.md 7.6).
// Windows: a low-level keyboard hook on its own thread (key down and up, so push buttons work);
// events go through a queue to a dispatcher thread, so slow handlers never stall the keyboard.
// Other systems: parsing only (tests), no hook.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace sb::engine {

struct HotkeyCombo {
    unsigned mods = 0;  // 1 ctrl, 2 alt, 4 shift, 8 win
    unsigned vk = 0;    // Windows virtual-key code
    bool operator==(const HotkeyCombo& o) const { return mods == o.mods && vk == o.vk; }
};

class Hotkeys {
public:
    using Handler = std::function<void(int index, bool down)>;
    using VolumeHandler = std::function<void(int key)>;  // +1 up, -1 down, 0 mute

    ~Hotkeys() { stop(); }
    void start(Handler on_key, VolumeHandler on_volume);
    void stop();
    void set(const std::vector<std::string>& combos);  // index = macro button; "" = none
    void set_volume_keys(bool on) { volume_keys_.store(on); }

    // "Ctrl+Alt+F1", "Shift+Num5", "Win+M" …
    static std::optional<HotkeyCombo> parse(const std::string& text);
    static bool supported();

    // Called by the hook (Windows): returns true to swallow the key.
    bool on_key(unsigned vk, bool down, unsigned mods);

private:
    void dispatch_loop();
    struct Event {
        int index;
        bool down;
        int volume;  // 2 = not a volume event
    };
    std::mutex mutex_;
    std::vector<std::optional<HotkeyCombo>> combos_;
    std::vector<bool> pressed_;
    std::deque<Event> queue_;
    std::condition_variable cv_;
    std::atomic<bool> running_{false}, volume_keys_{false};
    Handler on_key_;
    VolumeHandler on_volume_;
    std::thread hook_thread_, dispatch_thread_;
    unsigned long hook_thread_id_ = 0;
};

}  // namespace sb::engine
