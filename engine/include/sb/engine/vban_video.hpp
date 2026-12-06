#pragma once
// VBAN video (FRAME sub-protocol, VBAN revision 13): sends the screen as JPG/PNG images at a frame rate
// (vban.video.*); received frames are kept per stream for the UI. Screen capture and encoding use GDI and
// the Windows Imaging Component; on other systems capture returns nothing.
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace sb::engine {

struct VideoConfig {
    std::string stream = "Video1", host;
    int fps = 10;
    bool png = false;
    int quality = 75;      // JPG 1 … 100
    int max_width = 1280;  // larger screens are scaled down
};

// One encoded screenshot (JPG or PNG bytes), or empty on failure / non-Windows.
std::string capture_screen(bool png, int quality, int max_width);

class VideoSender {
public:
    using Send = std::function<void(const std::string& stream, const std::string& host, const std::string& image)>;
    ~VideoSender() { stop(); }
    void start(VideoConfig cfg, Send send);
    void stop();
    bool running() const { return running_.load(); }
    std::uint64_t frames() const { return frames_.load(); }

private:
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> frames_{0};
    std::thread thread_;
};

std::string base64(const std::string& data);

}  // namespace sb::engine
