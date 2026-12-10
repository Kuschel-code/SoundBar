#pragma once
// The SoundBar engine (architecture.md 3.1, 5): devices → input ports → mixer → output ports → devices.
// The device on bus A1 is the master clock; every other device runs through a ring buffer with an
// adaptive resampler. Parameters live in a ParamStore; the control protocol changes them.

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/control.hpp"
#include "sb/i18n.hpp"
#include "sb/engine/app_manager.hpp"
#include "sb/engine/audio_device.hpp"
#include "sb/engine/dj.hpp"
#include "sb/engine/hotkeys.hpp"
#include "sb/engine/midi_io.hpp"
#include "sb/engine/now_playing.hpp"
#include "sb/engine/recording_capture.hpp"
#include "sb/engine/recording_preview.hpp"
#include "sb/engine/updater.hpp"
#include "sb/engine/mqtt_client.hpp"
#include "sb/engine/ports.hpp"
#include "sb/engine/serial_bridge.hpp"
#include "sb/engine/soundboard.hpp"
#include "sb/engine/vban_io.hpp"
#include "sb/engine/vban_video.hpp"
#include "sb/engine/virtual_asio_link.hpp"
#include "sb/fft.hpp"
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
    std::filesystem::path bundled_apps;            // packages shipped with the installer (offline fallback, never installed on their own)
    std::filesystem::path install_dir;             // where SoundBar is installed; default folder of the recordings
    std::string release_pubkey;                    // minisign key for the app catalog
    bool fetch_catalog = true;                     // download the catalog at start
};

// Device Checker state: one device opened next to the mix (device_test.cpp).
struct DeviceTest {
    std::unique_ptr<AudioDevice> dev;
    Direction dir = Direction::output;
    double phase = 0, inc = 0;
    float amp = 0.1f;
    int channel = -1;  // −1 = all
    std::array<std::atomic<float>, 32> peaks{};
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
    Control::ListenerId on_change(Control::ChangeListener listener);
    void off_change(Control::ListenerId id);
    // Set by "Command.Shutdown" / {"op":"command","name":"shutdown"}.
    bool shutdown_requested() const { return shutdown_.load(); }
    void wait_for_shutdown();

    nlohmann::json status();
    nlohmann::json meters();
    nlohmann::json devices();
    // UI strings in the requested language ("" = setting app.language, "system" = OS language).
    nlohmann::json strings(const std::string& language);
    nlohmann::json recorder(const std::string& action);
    std::shared_ptr<const RecordingPreview> recording_preview(const std::string& id);
    nlohmann::json schema(const nlohmann::json& paths) const;
    nlohmann::json midi(const nlohmann::json& req);
    nlohmann::json profiles(const nlohmann::json& req);
    nlohmann::json macro(const nlohmann::json& req);
    nlohmann::json device_test(const nlohmann::json& req);
    nlohmann::json vban_video(const nlohmann::json& req);
    nlohmann::json autoeq(const nlohmann::json& req);
    nlohmann::json spectrum(const nlohmann::json& req);
    nlohmann::json replay(const nlohmann::json& req);
    nlohmann::json auto_latency(const nlohmann::json& req);
    nlohmann::json soundboard(const nlohmann::json& req);
    std::optional<std::filesystem::path> soundboard_preview(int pad);
    std::optional<std::string> dj_view();
    void load_pad(int pad);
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
    nlohmann::json master_status() const;
    nlohmann::json audio_paths() const;
    nlohmann::json edit_track(const nlohmann::json& request, const std::string& client);
    bool track_removed(bool output, int index) const;
    nlohmann::json add_track(const nlohmann::json& request, const std::string& client);
    nlohmann::json dj(const nlohmann::json& request, const std::string& client);
    int configured_dj_strip() const;
    void mix_cycle(float* master_out, int frames, int channels);
    void load_state();
    void save_state();
    void saver_loop();
    void update_devices(std::vector<DeviceInfo> devices);
    std::string command(const std::string& name, const nlohmann::json& args);
    bool extra_op(const nlohmann::json& req, nlohmann::json& reply, ControlClient& client);
    void on_param_change(const std::string& key, const nlohmann::json& value);

    EngineOptions opt_;
    std::unique_ptr<Registry> registry_;
    std::unique_ptr<ParamStore> store_;
    std::unique_ptr<Control> control_;
    Mixer mixer_;
    std::unique_ptr<AudioApi> api_;
    std::vector<DeviceInfo> device_snapshot_;
    std::unique_ptr<AppManager> apps_;
    DjDecks dj_;
    int dj_strip_ = -1;
    RecordingCapture recorder_;
    bool recorder_config_dirty_ = true;
    void configure_recording();
    std::shared_ptr<RecordingPreview> recording_preview_;
    VbanIo vban_;
    void open_vban();
    std::atomic<int> driver_endpoints_{0};
    NowPlaying now_playing_;
    std::vector<std::unique_ptr<SampleRing>> analyzer_;  // newest samples of the first 16 buses (Analyzer app); on the heap: 128 KB each
    std::atomic<long long> analyzer_asked_ms_{0};
    // Replay Buffer app: the last seconds of one bus (stereo) in memory; "save" writes them to a file.
    std::unique_ptr<std::atomic<float>[]> replay_data_;
    std::size_t replay_frames_ = 0;
    std::atomic<std::size_t> replay_pos_{0};
    std::atomic<int> replay_bus_{0};
    std::atomic<bool> replay_on_{false};       // fed only while the interface asks for it
    std::thread scene_fade_;
    std::thread latency_thread_;                  // Auto Latency app: test run on its own thread
    std::atomic<bool> latency_running_{false}, latency_cancel_{false};
    std::mutex latency_mutex_;
    nlohmann::json latency_state_;
    std::atomic<bool> scene_cancel_{false};
    std::unique_ptr<Updater> updater_;
    std::string recordings_dir_;            // cached default recordings folder (status)
    std::atomic<int> cable_endpoints_{0};   // VB-CABLE endpoints (virtual output without our driver)
    std::filesystem::path profile_dir() const;
    std::filesystem::path macro_file() const;
    void load_macros();
    void refresh_hotkeys();
    void soundboard_hotkey(int pad, bool down);
    bool soundboard_keys_active_ = false;
    static constexpr int kSoundboardHotkeyBase = 1024;
    std::array<bool, Soundboard::kPads> invalid_pad_keys_{};
    nlohmann::json macro_trigger(int index, bool press);
    void on_volume_key(int key);
    nlohmann::json macros_ = nlohmann::json::array();
    Hotkeys hotkeys_;  // endpoints of sbaudio.sys seen at the last device open
    std::unique_ptr<MqttClient> mqtt_;
    std::atomic<bool> mqtt_restart_{false};
    void start_mqtt();
    MidiIo midi_io_;
    MidiMap midi_map_;
    std::atomic<bool> midi_reopen_{false};
    std::string midi_error_;
    void open_midi();
    void on_midi(const MidiMessage& m, bool from_vban = false);
    SerialBridge serial_;
    VirtualAsioLink vasio_;           // virtual ASIO driver: DAW ↔ first virtual strip / bus
    VirtualAsioLink insert_asio_;
    struct InsertRoute {
        int first = 0, channels = 0;
        bool after_effects = false;
    };
    std::vector<InsertRoute> inserts_;
    std::vector<float> insert_send_, insert_return_;
    bool insert_return_ready_ = false;
    void patch_insert(std::size_t strip, bool after_effects, float* samples, int frames, int channels);
    int vasio_strip_ = -1, vasio_bus_ = -1;
    Soundboard soundboard_;
    PadUpload pad_upload_;
    nlohmann::json import_pad(const nlohmann::json& request, const std::string& client);
    int soundboard_strip_ = -1;                   // the last virtual strip carries the soundboard
    std::array<std::string, Soundboard::kPads> pad_loaded_;
    VideoSender video_;
    struct ReceivedFrame {
        std::string data, from;
        std::uint64_t count = 0;
        std::chrono::steady_clock::time_point at{};
    };
    std::map<std::string, ReceivedFrame> video_in_;
    std::mutex video_mutex_;
    MidiParser vban_midi_parser_;
    // VBAN MIDI/serial settings, copied when VBAN opens (read on MIDI and network threads)
    struct VbanSerialSettings {
        bool midi_on = false, serial_on = false;
        std::string midi_stream, midi_ip, serial_stream, serial_ip;
        int baud = 9600;
    };
    std::shared_ptr<const VbanSerialSettings> vban_serial_;
    std::mutex vban_serial_mutex_;
    std::shared_ptr<const VbanSerialSettings> vban_serial() {
        std::lock_guard<std::mutex> lk(vban_serial_mutex_);
        return vban_serial_;
    }
    std::filesystem::path midi_file() const { return opt_.state_file.empty() ? std::filesystem::path() : opt_.state_file.parent_path() / "midi.json"; }
    bool catalog_fetched_ = false;

    std::recursive_mutex lock_;  // serializes control access (store, control, device changes)
    std::unique_ptr<AudioDevice> master_;
    std::vector<InputDev> inputs_;
    std::vector<OutputDev> outputs_;
    std::vector<std::vector<float>> strip_buf_, bus_buf_;
    std::vector<const float*> strip_ptr_;
    std::vector<float*> bus_ptr_;
    struct ExtSlot {  // FX1/FX2: external effect device chain
        std::unique_ptr<AudioDevice> send_dev, ret_dev;
        std::unique_ptr<OutputPort> send;
        std::unique_ptr<InputPort> ret;
        int send_ch = 0, send_first = 0, ret_ch = 0, ret_first = 0;
        std::vector<float> send_buf, ret_buf, ret_stereo;
    };
    std::array<ExtSlot, 2> ext_;
    // ASIO Bridge: the Hi-Fi cable's recording side straight to an (ASIO) output, on the engine clock.
    struct Bridge {
        std::unique_ptr<AudioDevice> in_dev, out_dev;
        std::unique_ptr<InputPort> in;
        std::unique_ptr<OutputPort> out;
        std::vector<float> buf, mapped;
        int in_ch = 0, out_ch = 0, first = 0;
    } bridge_;
    void open_bridge();
    std::unique_ptr<DeviceTest> test_;
    void stop_device_test();
    void open_ext();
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
// <install dir>\Recordings when that folder is writable, otherwise Documents\SoundBar\Recordings.
std::filesystem::path default_recordings_dir(const std::filesystem::path& install_dir = {});

}  // namespace sb::engine
