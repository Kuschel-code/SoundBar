#pragma once
// The SoundBar engine (architecture.md 3.1, 5): devices → input ports → mixer → output ports → devices.
// The device on bus A1 is the master clock; every other device runs through a ring buffer with an
// adaptive resampler. Parameters live in a ParamStore; the control protocol changes them.

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/control.hpp"
#include "sb/i18n.hpp"
#include "sb/engine/app_manager.hpp"
#include "sb/engine/audio_device.hpp"
#include "sb/mixer.hpp"
#include "sb/model.hpp"
#include "sb/param_store.hpp"
#include "sb/recorder.hpp"
#include "sb/resampler.hpp"
#include "sb/rt.hpp"

namespace sb::engine {

struct EngineOptions {
    std::filesystem::path model_dir;      // params.json
    std::filesystem::path state_file;     // saved parameter values (autosave); empty = none
    std::filesystem::path defaults_file;  // first start only: values chosen in the installer
    std::string api = "auto";             // "auto" (wasapi on Windows, else null), "wasapi", "null"
    double null_tone_hz = 0;              // null inputs play a test tone
    int null_sample_rate = 48000;
    int null_block = 480;
    int strips = 0;                       // 0 = from layout.hw_inputs + layout.virtual_inputs
    int buses = 0;                        // 0 = from layout.a_buses + layout.b_buses
    std::string version = "dev";
    std::filesystem::path lang_base;               // en.json (English base strings)
    std::vector<std::filesystem::path> lang_dirs;  // folders with languages.json + <code>.json (language pack, dev i18n/)
    std::filesystem::path apps_root;               // installed apps; empty = App Manager off
    std::filesystem::path bundled_apps;            // packages shipped with the installer
    std::string release_pubkey;                    // minisign key for the app catalog
    bool fetch_catalog = true;                     // download the catalog at start
};

// Audio from an input device (device thread) to the mix thread, resampled to the engine rate.
class InputPort {
public:
    void prepare(int device_rate, int engine_rate, int channels, int max_frames);
    void push(const float* data, int frames);               // device thread
    void pull(float* out, int frames, int out_channels);     // mix thread; maps channels, pads silence
    std::uint64_t underruns() const { return underruns_.load(); }
    double drift_ppm() const { return (drift_.factor() - 1.0) * 1e6; }

private:
    AudioRing ring_;
    Resampler rs_;
    DriftController drift_;
    std::vector<float> in_, out_;
    double nominal_ = 1.0;
    int channels_ = 2;
    std::atomic<std::uint64_t> underruns_{0};
};

// Audio from the mix thread to an output device (device thread), resampled to the device rate.
class OutputPort {
public:
    void prepare(int engine_rate, int device_rate, int channels, int max_frames);
    void push(const float* data, int frames, int src_channels);  // mix thread; maps channels
    void pull(float* out, int frames);                            // device thread
    std::uint64_t underruns() const { return underruns_.load(); }

private:
    AudioRing ring_;
    Resampler rs_;
    DriftController drift_;
    std::vector<float> in_, map_;
    double nominal_ = 1.0;
    int channels_ = 2;
    std::atomic<std::uint64_t> underruns_{0};
};

class Engine {
public:
    explicit Engine(EngineOptions opt);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Loads the model and state, opens the devices and starts the mix clock.
    bool start(std::string& error);
    void stop();
    bool running() const { return running_.load(); }

    // Thread-safe entry for all clients (server threads).
    nlohmann::json handle(const nlohmann::json& request, ControlClient& client);
    // Registers a sink for change events (server); called under the engine lock.
    void on_change(Control::ChangeListener l);
    // Set by "Command.Shutdown" / {"op":"command","name":"shutdown"}.
    bool shutdown_requested() const { return shutdown_.load(); }
    void wait_for_shutdown();

    nlohmann::json status();
    nlohmann::json meters();
    nlohmann::json devices();
    // UI strings in the requested language ("" = setting app.language, "system" = OS language).
    nlohmann::json strings(const std::string& language);
    nlohmann::json recorder(const std::string& action);
    std::uint64_t cycles() const { return cycles_.load(); }

private:
    struct InputDev {
        int strip = 0;
        std::unique_ptr<AudioDevice> dev;
        std::unique_ptr<InputPort> port;
    };
    struct OutputDev {
        int bus = 0;
        std::unique_ptr<AudioDevice> dev;
        std::unique_ptr<OutputPort> port;
    };

    bool open_devices(std::string& error);
    void close_devices();
    void mix_cycle(float* master_out, int frames, int channels);
    void load_state();
    void save_state();
    void saver_loop();
    std::string command(const std::string& name, const nlohmann::json& args);
    bool extra_op(const nlohmann::json& req, nlohmann::json& reply, ControlClient& client);
    void on_param_change(const std::string& key, const nlohmann::json& value);

    EngineOptions opt_;
    std::unique_ptr<Registry> registry_;
    std::unique_ptr<ParamStore> store_;
    std::unique_ptr<Control> control_;
    Mixer mixer_;
    std::unique_ptr<AudioApi> api_;
    std::unique_ptr<AppManager> apps_;
    Recorder recorder_;
    std::atomic<int> rec_bus_{0};
    bool catalog_fetched_ = false;

    std::recursive_mutex lock_;  // serializes control access (store, control, device changes)
    std::unique_ptr<AudioDevice> master_;
    std::vector<InputDev> inputs_;
    std::vector<OutputDev> outputs_;
    std::vector<std::vector<float>> strip_buf_, bus_buf_;
    std::vector<const float*> strip_ptr_;
    std::vector<float*> bus_ptr_;
    std::vector<InputPort*> strip_port_;    // per strip, nullptr = no device (read by the mix thread)
    std::vector<OutputPort*> bus_port_;     // per bus, nullptr = no device or master
    std::atomic<bool> devices_ready_{false};
    int engine_rate_ = 48000;
    int max_block_ = 4096;

    std::atomic<bool> running_{false};
    std::atomic<bool> shutdown_{false};
    std::atomic<bool> dirty_{false};
    std::atomic<bool> reopen_{false};
    std::atomic<std::uint64_t> cycles_{0};
    std::thread saver_;
    std::mutex saver_mutex_;
    std::condition_variable saver_cv_;
    std::mutex shutdown_mutex_;
    std::condition_variable shutdown_cv_;
};

std::filesystem::path default_state_dir();
std::string system_language();
std::filesystem::path default_recordings_dir();

}  // namespace sb::engine
