#pragma once
// Device layer of the engine (architecture.md 5.6). One AudioDevice = one input or output endpoint.
// Output devices pull audio in their callback; input devices push it. The engine connects them to the
// mixer through ring buffers and resamplers; the master device's callback drives the mix cycle.

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sb::engine {

enum class Direction { input, output };

struct DeviceInfo {
    std::string id;     // stable endpoint ID ("null:out:0", WASAPI endpoint ID …)
    std::string name;   // friendly name
    std::string api;    // "null", "wasapi"
    Direction dir = Direction::output;
    int channels = 2;
    int sample_rate = 48000;
    bool is_default = false;
    // What the PC tells about the connector (WASAPI endpoints) or the kind of source:
    //   kind: speakers, line, headphones, microphone, headset, handset, digital, spdif, display, other, program
    //   bus:  onboard, usb, bluetooth, hdmi, virtual, other; programs: running or installed
    std::string kind;
    std::string bus;
};

struct DeviceConfig {
    std::string id;           // empty = default device
    int sample_rate = 0;      // 0 = device default
    int channels = 0;         // 0 = device default
    int buffer_frames = 0;    // 0 = API default
    bool exclusive = false;   // WASAPI exclusive mode
    int asio_first = 0;       // zero-based physical output channel
    int asio_limit = 64;
    bool asio_clock = false;  // render the master bus before the other outputs
    std::vector<int> asio_inputs;  // zero-based physical input channels
};

// Called from the device's real-time thread. Output: fill `data` (frames × channels interleaved).
// Input: consume `data`.
using DeviceCallback = std::function<void(float* data, int frames, int channels)>;

class AudioDevice {
public:
    virtual ~AudioDevice() = default;
    virtual const DeviceInfo& info() const = 0;
    virtual int sample_rate() const = 0;
    virtual int channels() const = 0;
    virtual int buffer_frames() const = 0;
    virtual bool start(DeviceCallback cb, std::string& error) = 0;
    virtual void stop() = 0;
    virtual bool running() const = 0;
};

class AudioApi {
public:
    virtual ~AudioApi() = default;
    virtual std::string name() const = 0;
    virtual std::vector<DeviceInfo> list(std::string& error) = 0;
    virtual std::unique_ptr<AudioDevice> open(Direction dir, const DeviceConfig& cfg, std::string& error) = 0;
};

// Timer-driven devices without hardware: output discards (keeps the latest block for tests),
// input produces silence or a test tone. Always available; used for CI and headless runs.
std::unique_ptr<AudioApi> make_null_api(double test_tone_hz = 0);
// WASAPI shared/exclusive, event-driven (Windows). nullptr elsewhere.
std::unique_ptr<AudioApi> make_wasapi_api();
// WASAPI plus MME and DirectSound devices (IDs "mme:…", "ds:…"). nullptr elsewhere.
std::unique_ptr<AudioApi> make_windows_api();
// Core Audio on macOS and the system ALSA library on Linux.
std::unique_ptr<AudioApi> make_platform_audio_api();
// ASIO drivers (IDs "asio:<name>"); empty / nullptr in builds without the ASIO SDK.
std::vector<DeviceInfo> asio_list();
std::unique_ptr<AudioDevice> asio_open(Direction dir, const DeviceConfig& cfg, std::string& error);
bool asio_available();
// Capture without a driver: "app:<program.exe>" (process loopback) and "loop:<endpoint id>" (device loopback).
std::vector<DeviceInfo> capture_list();
std::string capture_app_icon(const std::string& id);
std::unique_ptr<AudioDevice> capture_open(const DeviceConfig& cfg, std::string& error);
// While a program is captured its own playback is muted (session mute), so it is not heard twice
// (once directly, once through SoundBar). Switched off automatically if the capture would go silent.
void capture_set_mute_source(bool on);

}  // namespace sb::engine
