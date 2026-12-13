#include "sb/engine/engine.hpp"
#include "sb/engine/mp3_writer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <fstream>
#include <iterator>
#include <new>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

#include "sb/error.hpp"
#include "sb/mixer_binding.hpp"
#include "sb/engine/autoeq.hpp"
#include "sb/utf8.hpp"
#include "soundbar/sb_asio_shm.h"

namespace sb::engine {
namespace {

int as_int(const std::optional<nlohmann::json>& v, int fallback) {
    return v && v->is_number() ? v->get<int>() : fallback;
}
std::string as_str(const std::optional<nlohmann::json>& v) {
    return v && v->is_string() ? v->get<std::string>() : std::string();
}
bool as_bool(const std::optional<nlohmann::json>& v, bool fallback) {
    return v && v->is_boolean() ? v->get<bool>() : fallback;
}
// Virtual devices (other mixers, cables, SoundBar's own) must never be picked automatically as "the speakers".
bool looks_virtual(const DeviceInfo& d) {
    if (d.bus == "virtual") return true;
    std::string n = d.name;
    for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* w : {"voicemeeter", "vb-audio", "vb audio", "cable", "vaio", "virtual", "soundbar", "steam streaming", "oculus", "hi-fi", "loopback"})
        if (n.find(w) != std::string::npos) return true;
    return false;
}
bool is_vb_cable_output(const DeviceInfo& device) {
    return device.dir == Direction::output && device.api == "wasapi" &&
        (device.name.starts_with("CABLE Input") || device.name.starts_with("CABLE-A Input") ||
         device.name.starts_with("CABLE-B Input") || device.name.starts_with("CABLE-C Input") ||
         device.name.starts_with("CABLE-D Input"));
}

double round1(double v) { return std::round(v * 10.0) / 10.0; }

void map_channels(const float* src, int src_ch, float* dst, int dst_ch, int frames) {
    for (int i = 0; i < frames; ++i) {
        const float* s = src + static_cast<std::ptrdiff_t>(i) * src_ch;
        float* d = dst + static_cast<std::ptrdiff_t>(i) * dst_ch;
        for (int c = 0; c < dst_ch; ++c) {
            if (c < src_ch) d[c] = s[c];
            else if (src_ch == 1 && c == 1) d[c] = s[0];
            else d[c] = 0.0f;
        }
    }
}

}  // namespace

// ─── Ports ──────────────────────────────────────────────────────────────────

void InputPort::prepare(int device_rate, int engine_rate, int channels, int max_frames) {
    channels_ = std::max(1, channels);
    nominal_ = static_cast<double>(device_rate) / static_cast<double>(engine_rate);
    const std::size_t max_in = static_cast<std::size_t>(std::ceil(max_frames * nominal_ * 1.01)) + 16;
    ring_.prepare(channels_, next_pow2(max_in * 4));
    rs_.prepare(channels_, max_in);
    drift_.configure(static_cast<double>(ring_.capacity()) / 4.0, 500);
    in_.assign(max_in * static_cast<std::size_t>(channels_), 0.0f);
    out_.assign(static_cast<std::size_t>(max_frames) * static_cast<std::size_t>(channels_), 0.0f);
}

void InputPort::push(const float* data, int frames) { ring_.write(data, static_cast<std::size_t>(frames)); }

void InputPort::pull(float* out, int frames, int out_channels) {
    if (!ready()) {
        std::fill(out, out + static_cast<std::ptrdiff_t>(frames) * out_channels, 0.0f);
        return;
    }
    const double ratio = nominal_ * drift_.update(static_cast<double>(ring_.fill()));
    const std::size_t cap = in_.size() / static_cast<std::size_t>(channels_);
    const std::size_t need = std::min(rs_.input_needed(static_cast<std::size_t>(frames), ratio), cap);
    if (ring_.read(in_.data(), need) < need) underruns_.fetch_add(1);
    const std::size_t got = rs_.process(in_.data(), need, out_.data(), static_cast<std::size_t>(frames), ratio);
    if (got < static_cast<std::size_t>(frames))
        std::fill(out_.begin() + static_cast<std::ptrdiff_t>(got * static_cast<std::size_t>(channels_)),
                  out_.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels_)), 0.0f);
    map_channels(out_.data(), channels_, out, out_channels, frames);
}

void OutputPort::prepare(int engine_rate, int device_rate, int channels, int max_frames) {
    channels_ = std::max(1, channels);
    nominal_ = static_cast<double>(engine_rate) / static_cast<double>(device_rate);
    const std::size_t max_in = static_cast<std::size_t>(std::ceil(max_frames * nominal_ * 1.01)) + 16;
    ring_.prepare(channels_, next_pow2(std::max<std::size_t>(max_in * 4, 4096)));
    rs_.prepare(channels_, max_in);
    drift_.configure(static_cast<double>(ring_.capacity()) / 4.0, 500);
    in_.assign(max_in * static_cast<std::size_t>(channels_), 0.0f);
    map_.assign(static_cast<std::size_t>(ring_.capacity()) * static_cast<std::size_t>(channels_), 0.0f);
}

void OutputPort::push(const float* data, int frames, int src_channels) {
    const int n = std::min<int>(frames, static_cast<int>(map_.size() / static_cast<std::size_t>(channels_)));
    map_channels(data, src_channels, map_.data(), channels_, n);
    ring_.write(map_.data(), static_cast<std::size_t>(n));
}

void OutputPort::pull(float* out, int frames) {
    const double ratio = nominal_ * drift_.update(static_cast<double>(ring_.fill()));
    const std::size_t cap = in_.size() / static_cast<std::size_t>(channels_);
    const std::size_t need = std::min(rs_.input_needed(static_cast<std::size_t>(frames), ratio), cap);
    if (ring_.read(in_.data(), need) < need) underruns_.fetch_add(1);
    const std::size_t got = rs_.process(in_.data(), need, out, static_cast<std::size_t>(frames), ratio);
    if (got < static_cast<std::size_t>(frames))
        std::fill(out + got * static_cast<std::size_t>(channels_), out + static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels_), 0.0f);
}

// ─── Engine ─────────────────────────────────────────────────────────────────

std::filesystem::path default_state_dir() {
    if (const char* s = std::getenv("SOUNDBAR_STATE_DIR"); s != nullptr && *s != 0) return path_from_utf8(s);
#ifdef _WIN32
    if (const char* p = std::getenv("LOCALAPPDATA")) return path_from_utf8(p) / "SoundBar" / "state";
    return std::filesystem::temp_directory_path() / "SoundBar" / "state";
#elif defined(__APPLE__)
    if (const char* h = std::getenv("HOME")) return std::filesystem::path(h) / "Library" / "Application Support" / "SoundBar" / "state";
    return std::filesystem::temp_directory_path() / "soundbar" / "state";
#else
    if (const char* p = std::getenv("XDG_STATE_HOME"); p && *p) return std::filesystem::path(p) / "soundbar" / "state";
    if (const char* h = std::getenv("HOME")) return std::filesystem::path(h) / ".local" / "state" / "soundbar" / "state";
    return std::filesystem::temp_directory_path() / "soundbar" / "state";
#endif
}

Engine::Engine(EngineOptions opt) : opt_(std::move(opt)) {}

Engine::~Engine() { stop(); }

bool Engine::start(std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    if (running_.load()) return true;
    try {
        registry_ = std::make_unique<Registry>(Registry::from_file(opt_.model_dir / "params.json"));
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    store_ = std::make_unique<ParamStore>(*registry_, ParamCounts{256, 256});
    load_state();
    ParamCounts counts;
    counts.strips = opt_.strips > 0 ? opt_.strips
                                    : as_int(store_->get("layout.hw_inputs"), 5) + as_int(store_->get("layout.virtual_inputs"), 3);
    counts.buses = opt_.buses > 0 ? opt_.buses : as_int(store_->get("layout.a_buses"), 5) + as_int(store_->get("layout.b_buses"), 3);
    counts.strips = std::clamp(counts.strips, 1, 256);
    counts.buses = std::clamp(counts.buses, 1, 256);
    store_->set_counts(counts);
    // Strip types follow the layout: hardware inputs first, then virtual inputs (unless set explicitly).
    const int hw = as_int(store_->get("layout.hw_inputs"), 5);
    for (int s = hw; s < counts.strips; ++s) {
        const std::string key = "strip[" + std::to_string(s) + "].type";
        if (store_->values().count(key) == 0) store_->set(key, "virtual");
    }
    const int a_buses = as_int(store_->get("layout.a_buses"), 5);
    for (int b = a_buses; b < counts.buses; ++b) {
        const std::string key = "bus[" + std::to_string(b) + "].type";
        if (store_->values().count(key) == 0) store_->set(key, "virtual");
    }

    control_ = std::make_unique<Control>(*store_);
    control_->set_server_info({{"product", "SoundBar"}, {"version", opt_.version}, {"protocol", kControlProtocol}});
    control_->on_change([this](const std::string& key, const nlohmann::json& v, const std::string&) { on_param_change(key, v); });
    control_->on_command([this](const std::string& name, const nlohmann::json& args) { return command(name, args); });
    control_->on_op([this](const nlohmann::json& req, nlohmann::json& reply, ControlClient& c) { return extra_op(req, reply, c); });

    std::string api = opt_.api;
    if (api == "auto") {
#ifdef _WIN32
        api = "windows";
#else
        api = "native";
#endif
    }
    api_ = api == "windows" ? make_windows_api() : api == "wasapi" ? make_wasapi_api() :
           api == "native" ? make_platform_audio_api() : make_null_api(opt_.null_tone_hz);
    if (!api_) api_ = make_null_api(opt_.null_tone_hz);
    if (!api_) {
        error = "audio API not available: " + api;
        return false;
    }
    capture_set_mute_source(as_bool(store_->get("engine.mute_app_source"), true));
    std::string device_error;
    device_snapshot_ = api_->list(device_error);
    if (analyzer_.empty())
        for (int i = 0; i < 16; ++i) analyzer_.push_back(std::make_unique<SampleRing>());
    if (!open_devices(error)) return false;
    if (!opt_.apps_root.empty()) {
        AppManagerOptions ao;
        ao.root = opt_.apps_root;
        ao.bundled_dir = opt_.bundled_apps;
        ao.host_version = opt_.version;
        ao.release_pubkey = opt_.release_pubkey;
        const std::string repo = as_str(store_->get("update.repo"));
        if (!repo.empty()) ao.repo = repo;
        apps_ = std::make_unique<AppManager>(ao);
        apps_->start();
        if (opt_.fetch_catalog) {  // SoundBar's own updates: look at the releases now and then; in mode "auto" install by itself, otherwise only on request
            updater_ = std::make_unique<Updater>(opt_.version, opt_.release_pubkey, opt_.apps_root.parent_path() / "downloads", [this] {
                std::lock_guard<std::recursive_mutex> lock(lock_);
                UpdateSettings s;
                if (const std::string v = as_str(store_->get("update.repo")); !v.empty()) s.repo = v;
                s.channel = as_str(store_->get("update.channel"));
                s.mode = as_str(store_->get("update.mode"));
                s.skipped = as_str(store_->get("update.skip"));
                s.interval_h = as_int(store_->get("update.interval_h"), 6);
                s.restart = as_str(store_->get("update.restart"));
                s.window = as_str(store_->get("update.window"));
                if (s.restart.empty()) s.restart = "exit";
                if (s.channel.empty()) s.channel = "stable";
                return s;
            });
            updater_->start();
        }
    }
    // MIDI map from <state>/midi.json, then the ports.
    if (!midi_file().empty()) {
        std::ifstream in(midi_file(), std::ios::binary);
        if (in) {
            try {
                midi_map_ = MidiMap::from_json(nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>())));
            } catch (const std::exception&) {
            }
        }
    }
    open_midi();
    start_mqtt();
    load_macros();
    {
        const auto vk = store_->get("volkeys.on");
        hotkeys_.set_volume_keys(vk && vk->is_boolean() && vk->get<bool>());
    }
    hotkeys_.start(
        [this](int index, bool down) {
            for (int i = 0; i < 50; ++i) {
                std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
                if (lock.owns_lock()) {
                    if (control_) {
                        if (index >= kSoundboardHotkeyBase) soundboard_hotkey(index - kSoundboardHotkeyBase, down);
                        else macro_trigger(index, down);
                    }
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        },
        [this](int key) { on_volume_key(key); });
    running_.store(true);
    saver_ = std::thread([this] { saver_loop(); });
    return true;
}

void Engine::stop() {
    {
        std::lock_guard<std::recursive_mutex> lock(lock_);
        if (!running_.exchange(false)) return;
        close_devices();
    }
    saver_cv_.notify_all();
    scene_cancel_.store(true);
    latency_cancel_.store(true);
    if (scene_fade_.joinable()) scene_fade_.join();
    if (latency_thread_.joinable()) latency_thread_.join();
    if (updater_) {
        updater_->stop();  // its thread reads parameters under lock_
        updater_->run_pending_on_exit();  // an update that was downloaded and verified during the session (restart = exit)
    }
    if (saver_.joinable()) saver_.join();
    hotkeys_.stop();
    stop_device_test();
    midi_io_.close();
    if (mqtt_) mqtt_->stop();
    recorder_.stop();
    if (apps_) apps_->stop();
    std::lock_guard<std::recursive_mutex> lock(lock_);
    dj_.clear();
    pad_upload_.reset();
    if (dirty_.load()) save_state();
}

bool Engine::open_devices(std::string& error) {
    // Master clock: the device on A1 (bus 0). Falls back to the default device, then to a null clock.
    DeviceConfig mc;
    mc.id = as_str(store_->get("bus[0].out.device"));
    mc.buffer_frames = as_int(store_->get("bus[0].out.buffer"), 0);
    if (as_str(store_->get("engine.sr_source")) == "preferred") mc.sample_rate = as_int(store_->get("engine.sr"), 48000);
    if (api_->name() == "null") {
        mc.sample_rate = mc.sample_rate > 0 ? mc.sample_rate : opt_.null_sample_rate;
        mc.buffer_frames = mc.buffer_frames > 0 ? mc.buffer_frames : opt_.null_block;
    }
    if (mc.id.starts_with("asio:")) {
        mc.channels = as_int(store_->get("bus[0].out.channels"), 8);
        mc.asio_first = as_int(store_->get("engine.asio.a1_first_out"), 0);
        mc.asio_limit = as_int(store_->get("engine.asio.max_io"), 64);
        mc.asio_clock = true;
    }
    std::string err;
    master_ = api_->open(Direction::output, mc, err);
    if (!master_ && !mc.id.empty()) {
        mc.id.clear();
        mc.channels = 0;
        master_ = api_->open(Direction::output, mc, err);
    }
    if (!master_) {
        auto null_api = make_null_api();
        DeviceConfig nc;
        nc.sample_rate = mc.sample_rate > 0 ? mc.sample_rate : 48000;
        nc.buffer_frames = 480;
        master_ = null_api->open(Direction::output, nc, err);
    }
    if (!master_) {
        error = "no master device: " + err;
        return false;
    }
    engine_rate_ = master_->sample_rate();
    max_block_ = std::max(4096, master_->buffer_frames());

    MixerLayout layout = layout_from_store(*store_, engine_rate_, max_block_);
    layout.smooth_ms = registry_->find("engine.smoothing") ? as_int(store_->get("engine.smoothing"), 10) : 10;
    mixer_.configure(layout);
    mixer_.collect_garbage();
    sync_mixer(mixer_, *store_);
    configure_recording();

    const int ns = mixer_.strips(), nb = mixer_.buses();
    strip_buf_.assign(static_cast<std::size_t>(ns), {});
    bus_buf_.assign(static_cast<std::size_t>(nb), {});
    strip_ptr_.assign(static_cast<std::size_t>(ns), nullptr);
    bus_ptr_.assign(static_cast<std::size_t>(nb), nullptr);
    strip_port_.assign(static_cast<std::size_t>(ns), nullptr);
    bus_port_.assign(static_cast<std::size_t>(nb), nullptr);
    for (int s = 0; s < ns; ++s)
        strip_buf_[static_cast<std::size_t>(s)].assign(static_cast<std::size_t>(max_block_ * layout.strip_channels[static_cast<std::size_t>(s)]), 0.0f);
    dj_strip_ = configured_dj_strip();
    if (dj_strip_ >= 0 && !track_removed(false, dj_strip_))
        strip_ptr_[static_cast<std::size_t>(dj_strip_)] = strip_buf_[static_cast<std::size_t>(dj_strip_)].data();
    else dj_strip_ = -1;
    for (int b = 0; b < nb; ++b) {
        bus_buf_[static_cast<std::size_t>(b)].assign(static_cast<std::size_t>(max_block_ * layout.bus_channels[static_cast<std::size_t>(b)]), 0.0f);
        bus_ptr_[static_cast<std::size_t>(b)] = bus_buf_[static_cast<std::size_t>(b)].data();
    }

    // Virtual channels without an explicit device use the endpoints of the SoundBar driver
    // (docs/driver.md): the n-th virtual input reads cable n, the n-th virtual bus plays into cable 3 + n.
    const auto& listed = device_snapshot_;
    std::array<std::string, 5> virtual_cables;
    for (const auto& d : listed) {
        if (!is_vb_cable_output(d)) continue;
        const auto index = d.name.starts_with("CABLE Input") ? 0 : d.name[6] - 'A' + 1;
        virtual_cables[static_cast<std::size_t>(index)] = d.id;
    }
    for (int b = 0; b < nb; ++b) {
        if (track_removed(true, b)) continue;
        const auto explicit_id = as_str(store_->get("bus[" + std::to_string(b) + "].out.device"));
        if (!explicit_id.empty())
            for (auto& cable : virtual_cables) if (cable == explicit_id) cable.clear();
    }
    auto vaio_id = [&](Direction d, int k) -> std::string {
        static const char* const kIn[] = {"SoundBar Input (engine)", "SoundBar AUX Input (engine)", "SoundBar VAIO3 Input (engine)"};
        static const char* const kOut[] = {"SoundBar Output (engine)", "SoundBar AUX Output (engine)", "SoundBar VAIO3 Output (engine)"};
        if (k < 3) {
            const std::string want = d == Direction::input ? kIn[k] : kOut[k];
            for (const auto& i : listed)
                if (i.dir == d && (i.name == want || i.name.starts_with(want + " ("))) return i.id;
        }
        if (d == Direction::output && static_cast<std::size_t>(k) < virtual_cables.size())
            return virtual_cables[static_cast<std::size_t>(k)];
        return {};
    };
    int virtual_in = 0, virtual_out = 0;
    {
        int n = 0, cable = 0;
        for (const auto& i : listed) {
            if (i.name.rfind("SoundBar ", 0) == 0) ++n;
            if (i.api == "wasapi" && i.name.rfind("CABLE ", 0) == 0) ++cable;
        }
        driver_endpoints_.store(n);
        cable_endpoints_.store(cable);
    }

    // Inputs: every strip with a device.
    for (int s = 0; s < ns; ++s) {
        if (s == dj_strip_) continue;
        const std::string base = "strip[" + std::to_string(s) + "].in.";
        DeviceConfig ic;
        ic.id = as_str(store_->get(base + "device"));
        if (as_str(store_->get("strip[" + std::to_string(s) + "].type")) == "virtual") {
            const int k = virtual_in++;
            if (ic.id.empty()) ic.id = vaio_id(Direction::input, k);
        }
        if (ic.id.empty() || track_removed(false, s)) continue;
        ic.sample_rate = as_int(store_->get(base + "sr"), 0);
        ic.buffer_frames = as_int(store_->get(base + "buffer"), 0);
        if (ic.id.starts_with("asio:")) {
            ic.channels = layout.strip_channels[static_cast<std::size_t>(s)];
            ic.asio_limit = as_int(store_->get("engine.asio.max_io"), 64);
            for (int c = 0; c < ic.channels; ++c) {
                const int source = as_int(store_->get(base + "asio_ch[" + std::to_string(c) + "]"), 0);
                ic.asio_inputs.push_back(source > 0 ? source - 1 : c);
            }
        }
        auto dev = api_->open(Direction::input, ic, err);
        if (!dev) continue;  // reported in status
        InputDev in;
        in.strip = s;
        in.port = std::make_unique<InputPort>();
        in.port->prepare(dev->sample_rate(), engine_rate_, dev->channels(), max_block_);
        InputPort* port = in.port.get();
        if (!dev->start([port](float* data, int frames, int) { port->push(data, frames); }, err)) continue;
        in.dev = std::move(dev);
        strip_port_[static_cast<std::size_t>(s)] = port;
        strip_ptr_[static_cast<std::size_t>(s)] = strip_buf_[static_cast<std::size_t>(s)].data();
        inputs_.push_back(std::move(in));
    }
    // Further outputs: buses 1 … n with a device.
    for (int b = 1; b < nb; ++b) {
        const std::string base = "bus[" + std::to_string(b) + "].out.";
        DeviceConfig oc;
        oc.id = as_str(store_->get(base + "device"));
        if (as_str(store_->get("bus[" + std::to_string(b) + "].type")) == "virtual") {
            const int k = virtual_out++;
            if (oc.id.empty()) oc.id = vaio_id(Direction::output, k);
        }
        if (oc.id.empty() || track_removed(true, b)) continue;
        oc.sample_rate = as_int(store_->get(base + "sr"), 0);
        oc.buffer_frames = as_int(store_->get(base + "buffer"), 0);
        if (oc.id.starts_with("asio:")) {
            oc.channels = layout.bus_channels[static_cast<std::size_t>(b)];
            oc.asio_first = as_int(store_->get(base + "asio_first"), 0);
            oc.asio_limit = as_int(store_->get("engine.asio.max_io"), 64);
        }
        auto dev = api_->open(Direction::output, oc, err);
        if (!dev) continue;
        OutputDev out;
        out.bus = b;
        out.port = std::make_unique<OutputPort>();
        out.port->prepare(engine_rate_, dev->sample_rate(), dev->channels(), std::max(dev->buffer_frames(), 1024));
        OutputPort* port = out.port.get();
        if (!dev->start([port](float* data, int frames, int) { port->pull(data, frames); }, err)) continue;
        out.dev = std::move(dev);
        bus_port_[static_cast<std::size_t>(b)] = port;
        outputs_.push_back(std::move(out));
    }

    open_vban();
    open_ext();
    open_bridge();
    // Virtual ASIO: DAW outputs → first virtual strip, first virtual bus → DAW inputs.
    vasio_strip_ = vasio_bus_ = -1;
    for (int s = 0; s < ns && vasio_strip_ < 0; ++s)
        if (as_str(store_->get("strip[" + std::to_string(s) + "].type")) == "virtual") vasio_strip_ = s;
    for (int b = 0; b < nb && vasio_bus_ < 0; ++b)
        if (as_str(store_->get("bus[" + std::to_string(b) + "].type")) == "virtual") vasio_bus_ = b;
    if (vasio_strip_ >= 0 && vasio_bus_ >= 0 && vasio_.open(engine_rate_, as_int(store_->get("vaio[0].asio_clients"), 4)))
        strip_ptr_[static_cast<std::size_t>(vasio_strip_)] = strip_buf_[static_cast<std::size_t>(vasio_strip_)].data();

    inserts_.assign(static_cast<std::size_t>(ns), {});
    int patch_channels = 0;
    for (int s = 0; s < ns && patch_channels < SB_ASIO_CH; ++s) {
        const auto key = "strip[" + std::to_string(s) + "].";
        if (track_removed(false, s) || !as_bool(store_->get(key + "asio_insert"), false)) continue;
        const auto index = static_cast<std::size_t>(s);
        const int channels = std::min(layout.strip_channels[index], SB_ASIO_CH - patch_channels);
        inserts_[index] = {patch_channels, channels, as_str(store_->get(key + "asio_insert_tap")) == "post"};
        patch_channels += channels;
    }
    if (patch_channels > 0 && insert_asio_.open(engine_rate_, 1, true)) {
        const auto samples = static_cast<std::size_t>(max_block_) * SB_ASIO_CH;
        insert_send_.resize(samples);
        insert_return_.resize(samples);
    }
    // Soundboard app: its sound is added to the last virtual strip.
    soundboard_.set_rate(engine_rate_);
    soundboard_strip_ = -1;
    for (int s = 0; s < ns; ++s)
        if (as_str(store_->get("strip[" + std::to_string(s) + "].type")) == "virtual") soundboard_strip_ = s;
    if (soundboard_strip_ >= 0) strip_ptr_[static_cast<std::size_t>(soundboard_strip_)] = strip_buf_[static_cast<std::size_t>(soundboard_strip_)].data();
    std::fill(pad_loaded_.begin(), pad_loaded_.end(), std::string());  // decoded again for the new rate
    devices_ready_.store(true);
    if (!master_->start([this](float* data, int frames, int channels) { mix_cycle(data, frames, channels); }, err)) {
        error = "master device: " + err;
        close_devices();
        return false;
    }
    return true;
}

void Engine::open_bridge() {
    bridge_ = Bridge{};
    const auto on = store_->get("hifi.bridge.on");
    if (!on || !on->is_boolean() || !on->get<bool>()) return;
    const std::string target = as_str(store_->get("hifi.bridge.device"));
    if (target.empty()) return;
    std::string err, source;
    for (const auto& d : api_->list(err))
        if (d.dir == Direction::input && d.name.rfind("SoundBar Hi-Fi Cable Output", 0) == 0) source = d.id;
    if (source.empty()) return;  // driver not installed
    DeviceConfig ic;
    ic.id = source;
    DeviceConfig oc;
    oc.id = target;
    oc.buffer_frames = as_int(store_->get("hifi.bridge.buffer"), 0);
    auto in = api_->open(Direction::input, ic, err);
    auto out = api_->open(Direction::output, oc, err);
    if (!in || !out) return;
    Bridge b;
    b.in_ch = in->channels();
    b.out_ch = out->channels();
    b.first = std::clamp(as_int(store_->get("hifi.bridge.first_out"), 0), 0, std::max(0, b.out_ch - 1));
    b.in = std::make_unique<InputPort>();
    b.in->prepare(in->sample_rate(), engine_rate_, b.in_ch, max_block_);
    b.out = std::make_unique<OutputPort>();
    b.out->prepare(engine_rate_, out->sample_rate(), b.out_ch, std::max(out->buffer_frames(), 1024));
    b.buf.assign(static_cast<std::size_t>(max_block_ * b.in_ch), 0.0f);
    b.mapped.assign(static_cast<std::size_t>(max_block_ * b.out_ch), 0.0f);
    InputPort* ip = b.in.get();
    OutputPort* op = b.out.get();
    if (!in->start([ip](float* data, int frames, int) { ip->push(data, frames); }, err)) return;
    if (!out->start([op](float* data, int frames, int) { op->pull(data, frames); }, err)) {
        in->stop();
        return;
    }
    b.in_dev = std::move(in);
    b.out_dev = std::move(out);
    bridge_ = std::move(b);
}

void Engine::open_ext() {
    for (int x = 0; x < 2; ++x) {
        ExtSlot& e = ext_[static_cast<std::size_t>(x)];
        e = ExtSlot{};
        const std::string base = "fx.ext.slot[" + std::to_string(x) + "].";
        std::string err;
        DeviceConfig sc;
        sc.id = as_str(store_->get(base + "send_device"));
        if (!sc.id.empty()) {
            if (auto dev = api_->open(Direction::output, sc, err)) {
                e.send = std::make_unique<OutputPort>();
                e.send->prepare(engine_rate_, dev->sample_rate(), dev->channels(), std::max(dev->buffer_frames(), 1024));
                OutputPort* port = e.send.get();
                if (dev->start([port](float* data, int frames, int) { port->pull(data, frames); }, err)) {
                    e.send_ch = dev->channels();
                    e.send_first = std::clamp(as_int(store_->get(base + "send_first"), 0), 0, std::max(0, e.send_ch - 1));
                    e.send_buf.assign(static_cast<std::size_t>(max_block_ * e.send_ch), 0.0f);
                    e.send_dev = std::move(dev);
                } else {
                    e.send.reset();
                }
            }
        }
        DeviceConfig rc;
        rc.id = as_str(store_->get(base + "return_device"));
        if (!rc.id.empty()) {
            if (auto dev = api_->open(Direction::input, rc, err)) {
                e.ret = std::make_unique<InputPort>();
                e.ret->prepare(dev->sample_rate(), engine_rate_, dev->channels(), max_block_);
                InputPort* port = e.ret.get();
                if (dev->start([port](float* data, int frames, int) { port->push(data, frames); }, err)) {
                    e.ret_ch = dev->channels();
                    e.ret_first = std::clamp(as_int(store_->get(base + "return_first"), 0), 0, std::max(0, e.ret_ch - 1));
                    e.ret_buf.assign(static_cast<std::size_t>(max_block_ * e.ret_ch), 0.0f);
                    e.ret_stereo.assign(static_cast<std::size_t>(max_block_ * 2), 0.0f);
                    e.ret_dev = std::move(dev);
                } else {
                    e.ret.reset();
                }
            }
        }
    }
}

nlohmann::json Engine::vban_video(const nlohmann::json& req) {
    // {"action":"streams"} → received video streams; {"action":"frame","stream":"Video1"} → last image (base64)
    std::lock_guard<std::mutex> lk(video_mutex_);
    const auto now = std::chrono::steady_clock::now();
    if (req.value("action", std::string("streams")) == "frame") {
        const auto it = video_in_.find(req.value("stream", std::string()));
        if (it == video_in_.end()) return {{"ok", false}, {"error", "no frames from this stream"}};
        const std::string& d = it->second.data;
        const bool png = d.size() > 4 && static_cast<unsigned char>(d[0]) == 0x89 && d[1] == 'P';
        return {{"ok", true}, {"mime", png ? "image/png" : "image/jpeg"}, {"data", base64(d)}, {"count", it->second.count}, {"from", it->second.from}};
    }
    nlohmann::json list = nlohmann::json::array();
    for (const auto& [s, f] : video_in_)
        list.push_back({{"stream", s}, {"from", f.from}, {"frames", f.count},
                        {"age_ms", std::chrono::duration_cast<std::chrono::milliseconds>(now - f.at).count()}});
    return {{"ok", true}, {"streams", list}, {"sending", video_.running()}, {"sent", video_.frames()}};
}

void Engine::open_vban() {
    const auto flag = [&](const std::string& k) { const auto v = store_->get(k); return v && v->is_boolean() && v->get<bool>(); };
    if (!flag("vban.enable")) return;
    auto stream_name = [](std::string n, int i) {
        const auto p = n.find("{n}");
        if (p != std::string::npos) n.replace(p, 3, std::to_string(i + 1));
        return n;
    };
    std::vector<VbanOutConfig> outs;
    for (const auto& key : store_->expand("vban.out[*].on")) {
        if (!flag(key)) continue;
        const std::string base = key.substr(0, key.size() - 2);  // "vban.out[i]."
        const int i = std::atoi(base.substr(9).c_str());
        VbanOutConfig c;
        c.name = stream_name(as_str(store_->get(base + "name")), i);
        c.host = as_str(store_->get(base + "ip"));
        c.port = as_int(store_->get(base + "port"), 6980);
        c.sample_rate = as_int(store_->get(base + "sr"), engine_rate_);
        c.channels = as_int(store_->get(base + "channels"), 2);
        c.format = sample_format_from(as_str(store_->get(base + "bits")));
        c.bus = as_int(store_->get(base + "route"), i);
        if (c.bus < mixer_.buses() && !c.host.empty()) outs.push_back(c);
    }
    std::vector<VbanInConfig> ins;
    for (const auto& key : store_->expand("vban.in[*].on")) {
        if (!flag(key)) continue;
        const std::string base = key.substr(0, key.size() - 2);
        const int i = std::atoi(base.substr(8).c_str());
        VbanInConfig c;
        c.name = stream_name(as_str(store_->get(base + "name")), i);
        c.ip = as_str(store_->get(base + "ip"));
        c.port = as_int(store_->get(base + "port"), 6980);
        c.strip = as_int(store_->get(base + "route"), i);
        if (c.strip >= mixer_.strips()) continue;
        c.channels = mixer_.layout().strip_channels[static_cast<std::size_t>(c.strip)];
        ins.push_back(c);
    }
    VbanTextConfig tc;
    tc.on = flag("vban.text.on");
    tc.stream = as_str(store_->get("vban.text.stream"));
    std::string ips = as_str(store_->get("vban.text.allow_ips"));
    for (std::size_t p = 0; p <= ips.size();) {
        const std::size_t q = ips.find_first_of(", ;", p);
        const std::string ip = ips.substr(p, q == std::string::npos ? std::string::npos : q - p);
        if (!ip.empty()) tc.allowed_ips.push_back(ip);
        if (q == std::string::npos) break;
        p = q + 1;
    }
    // VBAN MIDI and the COM port bridge
    auto ss = std::make_shared<VbanSerialSettings>();
    ss->midi_on = flag("vban.midi.on");
    ss->midi_stream = as_str(store_->get("vban.midi.stream"));
    ss->midi_ip = as_str(store_->get("vban.midi.ip"));
    ss->serial_on = flag("vban.serial.on");
    ss->serial_stream = as_str(store_->get("vban.serial.stream"));
    ss->serial_ip = as_str(store_->get("vban.serial.ip"));
    ss->baud = as_int(store_->get("vban.serial.baud"), 9600);
    {
        std::lock_guard<std::mutex> lk(vban_serial_mutex_);
        vban_serial_ = ss;
    }
    serial_.close();
    if (ss->serial_on) {
        const std::string com = as_str(store_->get("vban.serial.com"));
        if (!com.empty())
            serial_.open(com, ss->baud, [this](std::string_view bytes) {
                if (auto s = vban_serial(); s && s->serial_on) vban_.send_serial(s->serial_stream, s->serial_ip, bytes, s->baud, false);
            });
    }
    vban_.set_serial_handler([this](const std::string& stream, const std::string& bytes, bool midi) {
        const auto s = vban_serial();
        if (!s) return;
        if (s->midi_on && stream == s->midi_stream && (midi || s->midi_stream != s->serial_stream)) {
            vban_midi_parser_.feed(bytes, [&](unsigned char st, unsigned char d1, unsigned char d2) { on_midi(MidiMessage{st, d1, d2}, true); });
        } else if (s->serial_on && stream == s->serial_stream) {
            serial_.write(bytes);
        }
    });
    vban_.set_frame_handler([this](const std::string& stream, std::string data, const std::string& from) {
        std::lock_guard<std::mutex> lk(video_mutex_);
        if (video_in_.size() >= 8 && video_in_.count(stream) == 0) return;
        auto& f = video_in_[stream];
        f.data = std::move(data);
        f.from = from;
        ++f.count;
        f.at = std::chrono::steady_clock::now();
    });
    video_.stop();
    if (flag("vban.video.on")) {
        VideoConfig vc;
        vc.stream = as_str(store_->get("vban.video.stream"));
        vc.host = as_str(store_->get("vban.video.ip"));
        vc.fps = as_int(store_->get("vban.video.fps"), 10);
        vc.png = as_str(store_->get("vban.video.format")) == "png";
        vc.quality = as_int(store_->get("vban.video.quality"), 75);
        if (!vc.host.empty())
            video_.start(vc, [this](const std::string& stream, const std::string& host, const std::string& image) {
                vban_.send_frame(stream, host, image);
            });
    }
    std::string err;
    vban_.start(engine_rate_, max_block_, outs, ins, tc,
                [this](const std::string& text, const std::string& from) {
                    // try_lock: the engine may be stopping VBAN while holding its lock (join would deadlock).
                    for (int i = 0; i < 20; ++i) {
                        std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
                        if (lock.owns_lock()) {
                            if (control_) control_->run_script(text, "vban:" + from);
                            return;
                        }
                        if (!vban_.running()) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                },
                err);
    for (std::size_t i = 0; i < vban_.in_count(); ++i) {
        const auto s = static_cast<std::size_t>(vban_.in_strip(i));
        if (s < strip_port_.size() && strip_port_[s] == nullptr) {
            strip_port_[s] = vban_.in_port(i);
            strip_ptr_[s] = strip_buf_[s].data();
        }
    }
}

void Engine::close_devices() {
    devices_ready_.store(false);
    if (master_) master_->stop();
    video_.stop();
    vban_.stop();
    serial_.close();
    for (auto& in : inputs_)
        if (in.dev) in.dev->stop();
    for (auto& out : outputs_)
        if (out.dev) out.dev->stop();
    vasio_.close();
    insert_asio_.close();
    if (bridge_.in_dev) bridge_.in_dev->stop();
    if (bridge_.out_dev) bridge_.out_dev->stop();
    bridge_ = Bridge{};
    for (auto& e : ext_) {
        if (e.send_dev) e.send_dev->stop();
        if (e.ret_dev) e.ret_dev->stop();
        e = ExtSlot{};
    }
    master_.reset();
    inputs_.clear();
    outputs_.clear();
    std::fill(strip_port_.begin(), strip_port_.end(), nullptr);
    std::fill(bus_port_.begin(), bus_port_.end(), nullptr);
}

void Engine::patch_insert(std::size_t strip, bool after_effects, float* samples, int frames, int channels) {
    const auto& route = inserts_[strip];
    if (route.channels == 0 || route.after_effects != after_effects) return;
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < route.channels; ++c) {
            const auto mapped = static_cast<std::size_t>(i * SB_ASIO_CH + route.first + c);
            float& sample = samples[i * channels + c];
            insert_send_[mapped] = sample;
            if (insert_return_ready_) sample = insert_return_[mapped];
        }
}

void Engine::mix_cycle(float* master_out, int frames, int channels) {
    if (!devices_ready_.load(std::memory_order_acquire)) {
        std::memset(master_out, 0, static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels) * sizeof(float));
        return;
    }
    const MixerLayout& layout = mixer_.layout();
    int done = 0;
    while (done < frames) {
        const int n = std::min(frames - done, max_block_);
        for (std::size_t s = 0; s < strip_port_.size(); ++s)
            if (strip_port_[s] != nullptr) strip_port_[s]->pull(strip_buf_[s].data(), n, layout.strip_channels[s]);
        if (dj_strip_ >= 0) {
            const auto s = static_cast<std::size_t>(dj_strip_);
            const int count = layout.strip_channels[s];
            std::fill_n(strip_buf_[s].data(), n * count, 0.0f);
            dj_.render(strip_buf_[s].data(), n, count, engine_rate_);
        }
        if (vasio_.is_open() && vasio_strip_ >= 0) {
            const auto vs = static_cast<std::size_t>(vasio_strip_);
            if (strip_port_[vs] == nullptr) std::fill(strip_buf_[vs].begin(), strip_buf_[vs].begin() + n * layout.strip_channels[vs], 0.0f);
            vasio_.read_add(strip_buf_[vs].data(), n, layout.strip_channels[vs]);
        }
        for (int x = 0; x < 2; ++x) {
            ExtSlot& e = ext_[static_cast<std::size_t>(x)];
            if (!e.ret) {
                mixer_.set_ext_return(x, nullptr, n);
                continue;
            }
            e.ret->pull(e.ret_buf.data(), n, e.ret_ch);
            const int r = std::min(e.ret_first + 1, e.ret_ch - 1);
            for (int i = 0; i < n; ++i) {
                e.ret_stereo[static_cast<std::size_t>(2 * i)] = e.ret_buf[static_cast<std::size_t>(i * e.ret_ch + e.ret_first)];
                e.ret_stereo[static_cast<std::size_t>(2 * i + 1)] = e.ret_buf[static_cast<std::size_t>(i * e.ret_ch + r)];
            }
            mixer_.set_ext_return(x, e.ret_stereo.data(), n);
        }
        if (soundboard_strip_ >= 0) {
            const auto ss = static_cast<std::size_t>(soundboard_strip_);
            const bool carried = strip_port_[ss] != nullptr || (vasio_.is_open() && vasio_strip_ == soundboard_strip_);
            if (!carried) std::fill(strip_buf_[ss].begin(), strip_buf_[ss].begin() + n * layout.strip_channels[ss], 0.0f);
            if (soundboard_.active()) soundboard_.mix_add(strip_buf_[ss].data(), n, layout.strip_channels[ss]);
        }
        if (insert_asio_.daw_active()) {
            std::fill_n(insert_send_.data(), n * SB_ASIO_CH, 0.0f);
            std::fill_n(insert_return_.data(), n * SB_ASIO_CH, 0.0f);
            insert_return_ready_ = insert_asio_.read_add(insert_return_.data(), n, SB_ASIO_CH, true) == n;
            const StripInsert hook{this, [](void* context, std::size_t strip, bool post, float* samples, int frames, int ch) {
                static_cast<Engine*>(context)->patch_insert(strip, post, samples, frames, ch);
            }};
            mixer_.process(strip_ptr_.data(), bus_ptr_.data(), n, &hook);
            insert_asio_.write(insert_send_.data(), n, SB_ASIO_CH);
        } else mixer_.process(strip_ptr_.data(), bus_ptr_.data(), n);
        for (int x = 0; x < 2; ++x) {
            ExtSlot& e = ext_[static_cast<std::size_t>(x)];
            const float* s = mixer_.ext_send(x);
            if (!e.send || s == nullptr) continue;
            std::fill(e.send_buf.begin(), e.send_buf.begin() + n * e.send_ch, 0.0f);
            const int r = std::min(e.send_first + 1, e.send_ch - 1);
            for (int i = 0; i < n; ++i) {
                e.send_buf[static_cast<std::size_t>(i * e.send_ch + e.send_first)] += s[2 * i];
                e.send_buf[static_cast<std::size_t>(i * e.send_ch + r)] += s[2 * i + 1];
            }
            e.send->push(e.send_buf.data(), n, e.send_ch);
        }
        map_channels(bus_buf_[0].data(), layout.bus_channels[0], master_out + static_cast<std::ptrdiff_t>(done) * channels, channels, n);
        for (std::size_t b = 1; b < bus_port_.size(); ++b)
            if (bus_port_[b] != nullptr) bus_port_[b]->push(bus_buf_[b].data(), n, layout.bus_channels[b]);
        if (bridge_.in && bridge_.out) {
            bridge_.in->pull(bridge_.buf.data(), n, bridge_.in_ch);
            std::fill(bridge_.mapped.begin(), bridge_.mapped.begin() + n * bridge_.out_ch, 0.0f);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < bridge_.in_ch && bridge_.first + c < bridge_.out_ch; ++c)
                    bridge_.mapped[static_cast<std::size_t>(i * bridge_.out_ch + bridge_.first + c)] = bridge_.buf[static_cast<std::size_t>(i * bridge_.in_ch + c)];
            bridge_.out->push(bridge_.mapped.data(), n, bridge_.out_ch);
        }
        if (vasio_.is_open() && vasio_bus_ >= 0)
            vasio_.write(bus_buf_[static_cast<std::size_t>(vasio_bus_)].data(), n, layout.bus_channels[static_cast<std::size_t>(vasio_bus_)]);
        if (vban_.running())
            for (std::size_t b = 0; b < bus_buf_.size(); ++b) vban_.push_bus(static_cast<int>(b), bus_buf_[b].data(), n, layout.bus_channels[b]);
        {
            const long long asked = analyzer_asked_ms_.load(std::memory_order_relaxed);
            const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if (asked != 0 && now - asked < 2500)
                for (std::size_t b = 0; b < bus_buf_.size() && b < analyzer_.size(); ++b) analyzer_[b]->push(bus_buf_[b].data(), n, layout.bus_channels[b]);
        }
        if (replay_on_.load(std::memory_order_relaxed)) {
            const auto qb = static_cast<std::size_t>(replay_bus_.load(std::memory_order_relaxed));
            if (qb < bus_buf_.size() && replay_frames_ > 0) {
                const int qc = layout.bus_channels[qb];
                const float* src = bus_buf_[qb].data();
                std::size_t p = replay_pos_.load(std::memory_order_relaxed);
                for (int i = 0; i < n; ++i, ++p) {
                    const std::size_t at = (p % replay_frames_) * 2;
                    replay_data_[at].store(src[i * qc], std::memory_order_relaxed);
                    replay_data_[at + 1].store(qc > 1 ? src[i * qc + 1] : src[i * qc], std::memory_order_relaxed);
                }
                replay_pos_.store(p, std::memory_order_release);
            }
        }
        recorder_.capture(mixer_, strip_ptr_.data(), bus_ptr_.data(), n);
        done += n;
    }
    cycles_.fetch_add(1, std::memory_order_relaxed);
}

void Engine::on_param_change(const std::string& key, const nlohmann::json& value) {
    apply_to_mixer(mixer_, key, value);
    dirty_.store(true);
    if (key == "recorder.bus" || key == "recorder.channels" || key == "recorder.source" ||
        key.starts_with("recorder.arm[") || key == "recorder.multitrack" || key.starts_with("recorder.prerec"))
        recorder_config_dirty_ = true;
    if (const auto r = registry_->resolve(key)) {
        const std::string restart = r->param->spec.value("restart", std::string());
        if (restart == "device" || restart == "engine") reopen_.store(true);
    }
    if (key.rfind("vban.", 0) == 0 || key.rfind("fx.ext.", 0) == 0 || key.rfind("hifi.bridge.", 0) == 0) reopen_.store(true);
    if (key == "engine.mute_app_source") capture_set_mute_source(value.is_boolean() && value.get<bool>());
    if (key == "midi.in_device" || key == "midi.out_device") midi_reopen_.store(true);
    if (key.starts_with("soundboard.page[") && key.ends_with(".hotkey")) refresh_hotkeys();
    if (key == "volkeys.on") hotkeys_.set_volume_keys(value.is_boolean() && value.get<bool>());
    if (key.rfind("remote.mqtt.", 0) == 0) mqtt_restart_.store(true);
    else if (mqtt_) mqtt_->publish_state(key, value);
    // Controller feedback (LEDs, motor faders).
    if (as_str(store_->get("midi.feedback")) != "off")
        for (const auto& m : midi_map_.feedback(key, value, as_int(store_->get("midi.fb_on"), 127), as_int(store_->get("midi.fb_off"), 0)))
            midi_io_.send(m);
    saver_cv_.notify_all();
}

std::string Engine::command(const std::string& name, const nlohmann::json&) {
    if (name == "shutdown") {
        shutdown_.store(true);
        shutdown_cv_.notify_all();
        return {};
    }
    if (name == "save") {
        save_state();
        return {};
    }
    if (name == "restart") {
        reopen_.store(true);
        saver_cv_.notify_all();
        return {};
    }
    if (name == "record" || name == "stop") {
        const auto r = recorder(name == "record" ? "start" : "stop");
        return r.value("ok", false) ? std::string() : r.value("error", std::string("recorder error"));
    }
    if (name == "reset") {
        store_->clear();
        sync_mixer(mixer_, *store_);
        recorder_config_dirty_ = true;
        dirty_.store(true);
        return {};
    }
    return "unknown command: " + name;
}

bool Engine::track_removed(bool output, int index) const {
    if (output && index == 0) return false;
    return as_bool(store_->get(std::string(output ? "bus[" : "strip[") + std::to_string(index) + "].removed"), false);
}

nlohmann::json Engine::edit_track(const nlohmann::json& request, const std::string& client) {
    const auto kind = request.value("kind", std::string());
    const auto action = request.value("action", std::string());
    const bool output = kind == "bus";
    const auto index = request.value("index", -1);
    const auto counts = store_->counts();
    if ((kind != "bus" && kind != "strip") || index < 0 || index >= (output ? counts.buses : counts.strips))
        return {{"ok", false}, {"error", "unknown track"}};
    const auto prefix = kind + "[" + std::to_string(index) + "].";
    if (recorder_.recording()) return {{"ok", false}, {"error", "stop recording before editing tracks"}};
    if (action == "remove" || action == "restore") {
        if (output && index == 0) return {{"ok", false}, {"error", "the main output cannot be removed"}};
        control_->set(prefix + "removed", action == "remove", client);
        return {{"ok", true}, {"kind", kind}, {"index", index}};
    }
    if (action != "duplicate" || track_removed(output, index)) return {{"ok", false}, {"error", "unknown track edit"}};
    if (!output && index == configured_dj_strip()) return {{"ok", false}, {"error", "the DJ source cannot be duplicated"}};

    const auto type = as_str(store_->get(prefix + "type"));
    const std::string destination_kind = output ? (type == "virtual" ? "virtual_output" : "output") :
                                                  (type == "virtual" ? "virtual_input" : "input");
    const auto created = add_track({{"kind", destination_kind}, {"device", ""}}, client);
    if (!created.value("ok", false)) return created;
    const auto target_index = created.at("index").get<int>();
    const auto target = kind + "[" + std::to_string(target_index) + "].";
    std::vector<std::pair<std::string, nlohmann::json>> copy;
    for (auto it = store_->values().lower_bound(prefix); it != store_->values().end() && it->first.starts_with(prefix); ++it) {
        const auto key = it->first.substr(prefix.size());
        if (key == "in.device" || key == "out.device" || key == "mute" || key == "solo" ||
            key == "removed" || key == "visible" || key == "asio_insert" || key == "label") continue;
        copy.emplace_back(target + key, it->second);
    }
    for (const auto& [key, value] : copy) control_->set(key, value, client);
    control_->set(target + "type", type, client);
    const auto label = as_str(store_->get(prefix + "label"));
    if (!label.empty()) control_->set(target + "label", label + " (2)", client);
    control_->set(target + "mute", true, client);
    if (output) {
        for (int s = 0; s < counts.strips; ++s) {
            const auto strip = "strip[" + std::to_string(s) + "].";
            for (const char* field : {"route", "layer", "layer_post"}) {
                const auto key = strip + field + "[";
                if (const auto value = store_->get(key + std::to_string(index) + "]"))
                    control_->set(key + std::to_string(target_index) + "]", *value, client);
            }
        }
    }
    return created;
}

nlohmann::json Engine::add_track(const nlohmann::json& request, const std::string& client) {
    const std::string kind = request.value("kind", std::string());
    const std::string id = request.value("device", std::string());
    const bool output = kind == "output" || kind == "virtual_output";
    const bool is_virtual = kind == "virtual_input" || kind == "virtual_output";
    if (!output && !is_virtual && kind != "input" && kind != "app")
        return {{"ok", false}, {"error", "unknown track type"}};
    const auto device = std::find_if(device_snapshot_.begin(), device_snapshot_.end(), [&](const auto& d) {
        return d.id == id && d.dir == (output ? Direction::output : Direction::input);
    });
    if (!id.empty() && (device == device_snapshot_.end() || (kind == "app") != (device->kind == "program")))
        return {{"ok", false}, {"error", "the selected audio device is unavailable"}};
    if (kind == "app" && id.empty()) return {{"ok", false}, {"error", "select an application first"}};
    if (is_virtual && !id.empty() && !looks_virtual(*device))
        return {{"ok", false}, {"error", "the selected endpoint is not a virtual audio device"}};

    auto counts = store_->counts();
    int& count = output ? counts.buses : counts.strips;
    const std::string prefix = output ? "bus[" : "strip[";
    const std::string endpoint = output ? ".out.device" : ".in.device";
    const auto base = [&](int index) { return prefix + std::to_string(index) + "]"; };
    const auto token = [&](int index) { return std::string(output ? "bus:" : "strip:") + std::to_string(index) + ","; };
    std::string pinned = as_str(store_->get("ui.pinned_tracks"));
    const char* type = is_virtual ? "virtual" : kind == "app" ? "app" : "hardware";
    int available = count, assigned = count;
    const auto& values = store_->values();
    for (int i = 0; i < count; ++i) {
        if (track_removed(output, i)) continue;
        const auto key = base(i);
        const auto current_device = as_str(store_->get(key + endpoint));
        const auto current_type = as_str(store_->get(key + ".type"));
        if (!id.empty() && id == current_device && type == current_type)
            return {{"ok", true}, {"kind", output ? "bus" : "strip"}, {"index", i}};
        if ((output && i == 0) || !current_device.empty()) continue;
        if (output && is_virtual && current_type == "virtual") {
            const auto open_bus = std::find_if(outputs_.begin(), outputs_.end(), [i](const auto& dev) { return dev.bus == i; });
            if (open_bus != outputs_.end()) {
                if (open_bus->dev->info().id == id) assigned = i;
                continue;
            }
        }
        if (available < count || ("," + pinned).find("," + token(i)) != std::string::npos ||
            (current_type != type && (output || kind != "app" || current_type != "hardware"))) continue;
        const auto parameter_prefix = key + ".";
        auto param = values.lower_bound(parameter_prefix);
        while (param != values.end() && param->first.starts_with(parameter_prefix) &&
               (param->first == key + ".type" || param->first == key + endpoint)) ++param;
        if (param == values.end() || !param->first.starts_with(parameter_prefix)) available = i;
    }
    const int index = assigned < count ? assigned : available;
    if (index == count) {
        const char* layout_key = output ? (is_virtual ? "layout.b_buses" : "layout.a_buses") :
                                         (is_virtual ? "layout.virtual_inputs" : "layout.hw_inputs");
        if (count >= 256 || (output ? opt_.buses : opt_.strips) > 0)
            return {{"ok", false}, {"error", "the track limit has been reached"}};
        if (recorder_.recording())
            return {{"ok", false}, {"error", "stop recording before adding more tracks"}};
        // Append a stable ID. Keep the existing split and all existing strip/bus addresses.
        for (int i = 0; i < count; ++i) {
            const auto key = base(i) + ".type";
            if (!store_->values().contains(key)) store_->set(key, as_str(store_->get(key)));
        }
        // The layout group's per-type UI range is advisory; the model's hard bounds protect startup.
        const auto bigger = store_->set(layout_key, as_int(store_->get(layout_key), 0) + 1, true);
        if (!bigger.ok || !bigger.changed) return {{"ok", false}, {"error", "the track limit has been reached"}};
        ++count;
        store_->set_counts(counts);
    }
    const auto key = base(index);
    control_->set(key + ".type", type, client);
    control_->set(key + endpoint, id, client);
    control_->set(key + ".visible", true, client);
    // A user-added blank strip occupies its slot as well.
    pinned += token(index);
    control_->set("ui.pinned_tracks", pinned, client);
    if (!output) control_->set(key + ".route[0]", true, client);
    reopen_.store(true);
    dirty_.store(true);
    saver_cv_.notify_all();
    return {{"ok", true}, {"kind", output ? "bus" : "strip"}, {"index", index}};
}

int Engine::configured_dj_strip() const {
    for (int i = 0; i < store_->counts().strips; ++i)
        if (as_str(store_->get("strip[" + std::to_string(i) + "].in.source")) == "soundbar:dj") return i;
    return -1;
}

std::optional<std::string> Engine::dj_view() {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    return apps_ ? apps_->ui_script("sb.dj") : std::nullopt;
}

nlohmann::json Engine::dj(const nlohmann::json& req, const std::string& client) {
    if (!apps_ || !apps_->running("sb.dj")) return {{"ok", false}, {"error", "app_required"}};
    const auto action = req.value("action", std::string("status"));
    int strip = configured_dj_strip();
    int bus = -1;
    const auto counts = store_->counts();
    if (strip >= 0 && !track_removed(false, strip)) {
        const auto prefix = "strip[" + std::to_string(strip) + "].route[";
        for (int b = 0; b < counts.buses && bus < 0; ++b)
            if (!track_removed(true, b) && as_bool(store_->get(prefix + std::to_string(b) + "]"), false)) bus = b;
    }

    const bool missing_track = strip < 0 || track_removed(false, strip);
    if (action == "route" || (action == "begin" && missing_track)) {
        bus = req.value("bus", bus < 0 ? 0 : bus);
        if (bus < 0 || bus >= counts.buses || track_removed(true, bus)) return {{"ok", false}, {"error", "output_unavailable"}};
        if (missing_track && recorder_.recording()) return {{"ok", false}, {"error", "recording_active"}};
        if (strip < 0) {
            const auto created = add_track({{"kind", "input"}, {"device", ""}}, client);
            if (!created.value("ok", false)) return {{"ok", false}, {"error", "track_limit"}};
            strip = created.at("index").get<int>();
            const auto base = "strip[" + std::to_string(strip) + "].";
            control_->set(base + "type", "player", client);
            control_->set(base + "label", "DJ", client);
            control_->set(base + "in.source", "soundbar:dj", client);
        }
        const auto base = "strip[" + std::to_string(strip) + "].";
        control_->set(base + "removed", false, client);
        for (int b = 0; b < counts.buses; ++b)
            control_->set(base + "route[" + std::to_string(b) + "]", b == bus, client);
    }

    try {
        auto reply = action == "route" ? dj_.status() : dj_.command(req);
        reply["strip"] = strip;
        reply["bus"] = bus;
        return reply;
    } catch (const std::bad_alloc&) {
        return {{"ok", false}, {"error", "file_limit"}};
    }
}

bool Engine::extra_op(const nlohmann::json& req, nlohmann::json& reply, ControlClient& client) {
    const std::string op = req.value("op", std::string());
    nlohmann::json r;
    if (op == "meters") r = meters();
    else if (op == "devices") r = devices();
    else if (op == "track_add") r = add_track(req, client.name);
    else if (op == "track_edit") r = edit_track(req, client.name);
    else if (op == "dj") r = dj(req, client.name);
    else if (op == "app_icon") r = {{"ok", true}, {"icon", capture_app_icon(req.value("device", std::string()))}};
    else if (op == "autoeq") r = autoeq(req);
    else if (op == "spectrum") r = spectrum(req);
    else if (op == "replay") r = replay(req);
    else if (op == "auto_latency") r = auto_latency(req);
    else if (op == "soundboard") r = soundboard(req);
    else if (op == "soundboard_import") r = import_pad(req, client.name);
    else if (op == "now_playing") {
        now_playing_.start();  // the thread only runs once an interface asks what is playing
        r = now_playing_.json(req.value("thumb", false), req.value("track", std::string()), req.value("sessions", false));
    }
    else if (op == "update") {
        if (!updater_) {
            r = {{"ok", false}, {"error", "updates are not enabled"}, {"current", opt_.version}};
        } else {
            const std::string action = req.value("action", std::string("status"));
            if (action == "check") updater_->check_async();
            else if (action == "install") updater_->install_async();
            else if (action == "skip") {
                const auto s = updater_->status();
                if (s.value("available", false)) store_->set("update.skip", s.value("latest", std::string()));
            }
            r = updater_->status();
        }
    }
    else if (op == "status") r = status();
    else if (op == "i18n") r = strings(req.value("language", std::string()));
    else if (op == "recorder") r = recorder(req.value("action", std::string("status")));
    else if (op == "midi") r = midi(req);
    else if (op == "schema") r = schema(req.value("paths", nlohmann::json::array()));
    else if (op == "profiles") r = profiles(req);
    else if (op == "macro") r = macro(req);
    else if (op == "device_test") r = device_test(req);
    else if (op == "vban_video") r = vban_video(req);
    else if (op.rfind("app", 0) == 0) {
        if (!apps_) {
            r = {{"ok", false}, {"error", "the App Manager is not enabled"}, {"apps", nlohmann::json::array()}};
        } else if (op == "apps") {
            r = apps_->list();
        } else if (op == "apps_refresh") {
            const std::string err = apps_->refresh();
            r = {{"ok", err.empty()}};
            if (!err.empty()) r["error"] = err;
        } else if (op == "app_install" || op == "app_remove" || op == "app_enable") {
            const std::string id = req.value("app", std::string());
            const bool keep_settings = op == "app_remove" && req.value("keep_settings", false);
            if (id == "sb.soundboard" && op == "app_remove") pad_upload_.reset();
            const std::string err = op == "app_install" ? apps_->install(id)
                                    : op == "app_remove" ? apps_->remove(id, keep_settings)
                                                         : apps_->enable(id, req.value("enabled", true));
            if (err.empty() && (op == "app_remove" || (op == "app_enable" && !req.value("enabled", true)))) {
                if (id == "sb.replay") replay_on_.store(false);
                if (id == "sb.soundboard") {
                    if (op == "app_remove") {
                        soundboard_.forget_pads();
                        pad_loaded_.fill({});
                    } else {
                        soundboard_.stop_all();
                    }
                    pad_upload_.reset();
                }
                if (id == "sb.scenes") scene_cancel_.store(true);
                if (id == "sb.auto-latency") latency_cancel_.store(true);
                if (id == "sb.dj") {
                    dj_.clear();
                    const int strip = configured_dj_strip();
                    if (strip >= 0)
                        control_->set("strip[" + std::to_string(strip) + "].removed", true, "app-disable");
                }
                if (op == "app_remove" && !keep_settings) {
                    std::vector<std::pair<std::string, nlohmann::json>> defaults;
                    for (const auto& [key, value] : store_->values()) {
                        const auto resolved = registry_->resolve(key);
                        if (resolved && resolved->param->app == id)
                            defaults.emplace_back(key, store_->default_value(*resolved->param, resolved->index));
                    }
                    for (const auto& [key, value] : defaults) control_->set(key, value, "app-remove");
                }
            }
            if (id == "sb.soundboard") refresh_hotkeys();
            r = {{"ok", err.empty()}};
            if (!err.empty()) r["error"] = err;
        } else {
            return false;
        }
    } else return false;
    for (auto it = r.begin(); it != r.end(); ++it) reply[it.key()] = it.value();
    return true;
}

nlohmann::json Engine::handle(const nlohmann::json& request, ControlClient& client) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    if (!control_) return {{"ok", false}, {"error", "engine not started"}};
    return control_->handle(request, client);
}

Control::ListenerId Engine::on_change(Control::ChangeListener listener) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    return control_ ? control_->on_change(std::move(listener)) : 0;
}

void Engine::off_change(Control::ListenerId id) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    if (control_) control_->off_change(id);
}

void Engine::wait_for_shutdown() {
    std::unique_lock<std::mutex> lk(shutdown_mutex_);
    shutdown_cv_.wait(lk, [this] { return shutdown_.load(); });
}

nlohmann::json Engine::meters() {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    nlohmann::json strips = nlohmann::json::array(), buses = nlohmann::json::array();
    nlohmann::json inputs = nlohmann::json::array(), pre_fader = nlohmann::json::array();
    const MixerLayout& l = mixer_.layout();
    for (int s = 0; s < mixer_.strips(); ++s) {
        nlohmann::json ch = nlohmann::json::array();
        for (int c = 0; c < l.strip_channels[static_cast<std::size_t>(s)]; ++c) ch.push_back(round1(gain_to_db(mixer_.take_strip_peak(s, c))));
        strips.push_back(ch);
        inputs.push_back(round1(gain_to_db(mixer_.take_strip_input_peak(s))));
        pre_fader.push_back(round1(gain_to_db(mixer_.take_strip_pre_fader_peak(s))));
    }
    for (int b = 0; b < mixer_.buses(); ++b) {
        nlohmann::json ch = nlohmann::json::array();
        for (int c = 0; c < l.bus_channels[static_cast<std::size_t>(b)]; ++c) ch.push_back(round1(gain_to_db(mixer_.take_bus_peak(b, c))));
        buses.push_back(ch);
    }
    nlohmann::json comp = nlohmann::json::array();
    for (int s = 0; s < mixer_.strips(); ++s) comp.push_back(round1(mixer_.strip_gain_reduction_db(s)));
    nlohmann::json ls = nlohmann::json::array(), lb = nlohmann::json::array();
    for (int s = 0; s < mixer_.strips(); ++s) ls.push_back(round1(mixer_.strip_lufs(s, false)));
    for (int b = 0; b < mixer_.buses(); ++b) lb.push_back(round1(mixer_.bus_lufs(b, false)));
    nlohmann::json reply = {{"ok", true}, {"strips", strips}, {"buses", buses}, {"input_peaks", inputs}, {"pre_fader_peaks", pre_fader},
                            {"gain_reduction", comp}, {"lufs", {{"strips", ls}, {"buses", lb}}},
                            {"recorder", {{"recording", recorder_.recording()}, {"seconds", round1(recorder_.primary().seconds())},
                                          {"preview", recording_preview_ && recording_preview_->ready.load() ? recording_preview_->id : ""}}}};
    if (dj_strip_ >= 0) {
        reply["dj"] = dj_.status();
        reply["dj"]["strip"] = dj_strip_;
    }
    return reply;
}

std::filesystem::path default_recordings_dir(const std::filesystem::path& install_dir) {
#ifdef _WIN32
    if (!install_dir.empty()) {
        // The installer makes <install dir>\Recordings writable for every user; if it is not (portable or
        // restricted installs), fall back to the Documents folder.
        std::error_code ec;
        const auto dir = install_dir / "Recordings";
        std::filesystem::create_directories(dir, ec);
        const auto probe = dir / ".sb-write-test";
        {
            std::ofstream f(probe, std::ios::binary);
            if (f) {
                f.close();
                std::filesystem::remove(probe, ec);
                return dir;
            }
        }
    }
    if (const char* p = std::getenv("USERPROFILE")) return path_from_utf8(p) / "Documents" / "SoundBar" / "Recordings";
#else
    (void)install_dir;
    if (const char* h = std::getenv("HOME")) return std::filesystem::path(h) / "Documents" / "SoundBar" / "Recordings";
#endif
    return std::filesystem::temp_directory_path() / "SoundBar" / "Recordings";
}

void Engine::configure_recording() {
    RecordingConfig config;
    const auto source = as_str(store_->get("recorder.source"));
    if (source == "strips") config.source = RecordingConfig::Source::inputs;
    if (source == "composite") config.source = RecordingConfig::Source::composite;
    config.bus = as_int(store_->get("recorder.bus"), 0);
    if (track_removed(true, config.bus)) config.bus = 0;
    config.channels = as_int(store_->get("recorder.channels"), 2);
    config.multitrack = as_bool(store_->get("recorder.multitrack"), false);
    if (as_bool(store_->get("recorder.prerec"), false)) config.preroll_seconds = as_int(store_->get("recorder.prerec_s"), 20);
    for (int s = 0; s < mixer_.strips(); ++s)
        if (!track_removed(false, s) && as_bool(store_->get("recorder.arm[" + std::to_string(s) + "]"), false)) config.armed.push_back(s);
    recorder_.configure(config, mixer_.layout());
    recorder_config_dirty_ = false;
}

namespace {
bool open_recording_directory(const std::filesystem::path& directory) {
    std::error_code ec;
    const auto path = std::filesystem::absolute(directory, ec);
    if (ec) return false;
    std::filesystem::create_directories(path, ec);
    if (ec) return false;
#ifdef _WIN32
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
#ifdef __APPLE__
    char tool[] = "/usr/bin/open";
#else
    char tool[] = "xdg-open";
#endif
    std::string filename = path.string();
    char* args[] = {tool, filename.data(), nullptr};
    pid_t pid = 0;
    if (posix_spawnp(&pid, tool, nullptr, nullptr, args, environ) != 0) return false;
    std::thread([pid] { while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    return true;
#endif
}
}  // namespace

nlohmann::json Engine::recorder(const std::string& action) {
    if (action == "open_folder") {
        const auto last = recorder_.primary().file();
        const auto configured = as_str(store_->get("recorder.folder"));
        const auto directory = !last.empty() ? last.parent_path() :
            configured.empty() ? default_recordings_dir(opt_.install_dir) : path_from_utf8(configured);
        const bool ok = open_recording_directory(directory);
        return {{"ok", ok}};
    }
    if (action == "start") {
        if (recorder_.recording()) return {{"ok", true}, {"recording", true}, {"file", path_to_utf8(recorder_.primary().file())}};
        if (recorder_config_dirty_) configure_recording();
        const auto folder = as_str(store_->get("recorder.folder"));
        const auto dir = folder.empty() ? default_recordings_dir(opt_.install_dir) : path_from_utf8(folder);
        const auto format = as_str(store_->get("recorder.format"));
        const auto kbps = as_int(store_->get("recorder.mp3_kbps"), 192);
        const auto writer_for_format = [&] {
            return format == "mp3" ? make_mp3_writer(kbps) : make_audio_writer(format);
        };
        auto writer = writer_for_format();
        if (!writer) return {{"ok", false}, {"error", "the format " + format + " is not available on this system"}};
        const auto name = expand_file_pattern(as_str(store_->get("recorder.pattern")));
        const auto file = dir / path_from_utf8(name + writer->extension());
        auto preview = create_recording_preview();
        std::string err;
        if (!recorder_.start(file, preview_writer(std::move(writer), preview), writer_for_format,
                             sample_format_from(as_str(store_->get("recorder.bits"))), err))
            return {{"ok", false}, {"error", err}};
        recording_preview_ = std::move(preview);
    } else if (action == "stop") {
        recorder_.stop();
    } else if (action != "status") {
        return {{"ok", false}, {"error", "unknown recorder action: " + action}};
    }
    const bool ready = recording_preview_ && recording_preview_->ready.load();
    auto reply = nlohmann::json{{"ok", true}, {"recording", recorder_.recording()}, {"seconds", round1(recorder_.primary().seconds())},
            {"file", path_to_utf8(recorder_.primary().file())}, {"overruns", recorder_.primary().overruns()},
            {"preview", ready ? recording_preview_->id : ""}};
    reply["files"] = nlohmann::json::array();
    for (const auto& file : recorder_.files()) reply["files"].push_back(path_to_utf8(file));
    reply["preroll_seconds"] = recorder_.preroll_seconds();
    if (ready) reply["waveform"] = recording_preview_->waveform;
    return reply;
}

std::shared_ptr<const RecordingPreview> Engine::recording_preview(const std::string& id) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    if (recorder_.recording() || !recording_preview_ || recording_preview_->id != id || !recording_preview_->ready.load()) return {};
    return recording_preview_;
}

// Headphone correction from an AutoEQ / Equalizer APO file: fills the EQ cells of a bus and sets the preamp.
nlohmann::json Engine::autoeq(const nlohmann::json& req) {
    const int bus = req.value("bus", -1);
    std::string file = req.value("file", std::string());
    if (bus < 0 || bus >= mixer_.buses()) return {{"ok", false}, {"error", "unknown bus"}};
    if (file.empty()) file = as_str(store_->get("bus[" + std::to_string(bus) + "].autoeq.file"));
    if (file.empty()) return {{"ok", false}, {"error", "no file chosen"}};
    std::ifstream in(path_from_utf8(file), std::ios::binary);
    if (!in) return {{"ok", false}, {"error", "cannot read " + file}};
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const AutoEq eq = parse_autoeq(text);
    if (eq.filters.empty()) return {{"ok", false}, {"error", "no filters found in the file"}};
    const std::string base = "bus[" + std::to_string(bus) + "].";
    const std::size_t n = std::min<std::size_t>(eq.filters.size(), 16);
    for (std::size_t i = 0; i < n; ++i) {
        const std::string cell = base + "eq.ch[0].cell[" + std::to_string(i) + "].";
        const auto& f = eq.filters[i];
        control_->set(cell + "on", f.on, "autoeq");
        control_->set(cell + "type", f.type, "autoeq");
        control_->set(cell + "freq", f.freq, "autoeq");
        control_->set(cell + "gain", f.gain, "autoeq");
        control_->set(cell + "q", f.q, "autoeq");
    }
    for (std::size_t i = n; i < 6; ++i) control_->set(base + "eq.ch[0].cell[" + std::to_string(i) + "].on", false, "autoeq");
    control_->set(base + "autoeq.preamp", std::clamp(eq.preamp_db, -24.0, 6.0), "autoeq");
    control_->set(base + "eq.on", true, "autoeq");
    return {{"ok", true}, {"filters", n}, {"preamp", eq.preamp_db}};
}

nlohmann::json Engine::import_pad(const nlohmann::json& request, const std::string& client) {
    const auto failure = [] { return nlohmann::json{{"ok", false}, {"error", "soundboard_file_error"}}; };
    if (!apps_ || !apps_->running("sb.soundboard")) return failure();
    const auto action = request.value("action", std::string{});
    const auto directory = opt_.apps_root / "sb.soundboard" / "clips";
    if (action == "begin") {
        const auto count = request.value("frames", std::size_t{0});
        const int pad = request.value("pad", -1);
        if (!pad_upload_.open(directory, pad, request.value("title", std::string{}), request.value("sample_rate", 0), count))
            return failure();
        return {{"ok", true}, {"ticket", pad_upload_.ticket()}};
    }
    if (pad_upload_.ticket() == 0 || pad_upload_.ticket() != request.value("ticket", std::uint64_t{0})) return failure();
    if (action == "cancel") {
        pad_upload_.reset();
        return {{"ok", true}};
    }
    if (action == "chunk")
        return pad_upload_.write(request.value("offset", std::size_t(-1)), request.value("pcm", std::string{}))
            ? nlohmann::json{{"ok", true}} : failure();
    if (action != "commit") return failure();

    const int pad = pad_upload_.pad();
    const auto base = "soundboard.page[0].pad[" + std::to_string(pad) + "].";
    const auto previous = as_str(store_->get(base + "file"));
    const auto old_path = path_from_utf8(previous);
    const auto path = pad_upload_.finish();
    if (!path) return failure();
    std::error_code ec;
    if (!control_->set(base + "file", path_to_utf8(*path), client).ok) {
        std::filesystem::remove(*path, ec);
        return failure();
    }
    const auto label = as_str(store_->get(base + "label"));
    if (label.empty() || (old_path.parent_path() == directory && label == as_str(store_->get(base + "import_label"))))
        control_->set(base + "label", pad_upload_.title(), client);
    control_->set(base + "import_label", pad_upload_.title(), client);
    load_pad(pad);
    return {{"ok", true}};
}

std::optional<std::filesystem::path> Engine::soundboard_preview(int pad) {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    if (!apps_ || !apps_->running("sb.soundboard") || pad < 0 || pad >= Soundboard::kPads) return std::nullopt;
    const auto value = as_str(store_->get("soundboard.page[0].pad[" + std::to_string(pad) + "].file"));
    if (value.empty()) return std::nullopt;
    auto file = path_from_utf8(value);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    char header[12];
    if (!in.read(header, sizeof header) || std::string_view(header, 4) != "RIFF" ||
        std::string_view(header + 8, 4) != "WAVE") return std::nullopt;
    return file;
}

void Engine::soundboard_hotkey(int pad, bool down) {
    if (!soundboard_keys_active_ || pad < 0 || pad >= Soundboard::kPads) return;
    if (down) {
        soundboard({{"action", "play"}, {"pad", pad}});
    } else if (as_str(store_->get("soundboard.page[0].pad[" + std::to_string(pad) + "].mode")) == "hold") {
        soundboard_.stop(pad);
    }
}

// Soundboard app: decodes the sound of a pad (when it changed) and hands the pad's settings to the player.
void Engine::load_pad(int pad) {
    const std::string base = "soundboard.page[0].pad[" + std::to_string(pad) + "].";
    const std::string file = as_str(store_->get(base + "file"));
    PadSettings st;
    st.file = file;
    st.mode = as_str(store_->get(base + "mode"));
    if (st.mode.empty()) st.mode = "restart";
    if (const auto g = store_->get(base + "gain"); g && g->is_number()) st.gain_db = g->get<float>();
    st.fade_out_ms = as_int(store_->get(base + "fade_out"), 30);
    st.fade_in_ms = as_int(store_->get(base + "fade_in"), 0);
    st.choke = as_int(store_->get(base + "choke"), 0);
    std::shared_ptr<const PadSound> sound;
    auto& loaded = pad_loaded_[static_cast<std::size_t>(pad)];
    if (!file.empty()) {
        if (loaded == file) {
            soundboard_.set_pad(pad, nullptr, st, false);  // keep the decoded sound: only the settings change
            return;
        }
        const std::string norm = as_str(store_->get("soundboard.normalize"));
        double target = -3;
        if (const auto t = store_->get("soundboard.target_peak"); t && t->is_number()) target = t->get<double>();
        sound = soundboard_.load(path_from_utf8(file), norm != "off", target);
    }
    loaded = sound && sound->error.empty() ? file : std::string{};
    soundboard_.set_pad(pad, sound, st, true);
}

nlohmann::json Engine::soundboard(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("status"));
    if (action != "status" && apps_ && !apps_->running("sb.soundboard"))
        return {{"ok", false}, {"error", "soundboard_file_error"}};
    if (soundboard_strip_ < 0) return {{"ok", false}, {"error", "the soundboard needs a virtual channel"}};
    const int pad = req.value("pad", -1);
    if (const auto g = store_->get("soundboard.gain"); g && g->is_number()) soundboard_.set_master_db(g->get<float>());
    soundboard_.set_max_voices(as_int(store_->get("soundboard.voices"), 8));
    if (action == "play" || action == "reload") {
        if (pad < 0 || pad >= Soundboard::kPads) return {{"ok", false}, {"error", "unknown pad"}};
        if (action == "reload") pad_loaded_[static_cast<std::size_t>(pad)].clear();
        load_pad(pad);
        if (action == "play") soundboard_.play(pad);
    } else if (action == "stop") {
        soundboard_.stop(pad);
    } else if (action == "stop_all") {
        soundboard_.stop_all();
    } else if (action != "status") {
        return {{"ok", false}, {"error", "unknown soundboard action: " + action}};
    }
    auto result = soundboard_.status();
    result["enabled"] = apps_ && apps_->running("sb.soundboard");
    result["global_hotkeys"] = Hotkeys::supported();
    result["invalid_hotkeys"] = invalid_pad_keys_;
    return result;
}

// Replay Buffer app: "start" keeps the last seconds of a bus in memory, "save" writes them to a file, "stop" ends it.
nlohmann::json Engine::replay(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("status"));
    if (action == "start") {
        const int seconds = std::clamp(as_int(store_->get("replay.length_s"), 120), 5, 600);
        const std::size_t frames = static_cast<std::size_t>(seconds) * static_cast<std::size_t>(engine_rate_);
        int bus = 0;
        for (int b = 0; b < mixer_.buses(); ++b)
            if (const auto v = store_->get("replay.buses[" + std::to_string(b) + "]"); v && v->is_boolean() && v->get<bool>()) {
                bus = b;
                break;
            }
        if (!replay_data_ || replay_frames_ != frames) {
            replay_on_.store(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(60));  // the mix thread leaves the old buffer
            replay_data_ = std::make_unique<std::atomic<float>[]>(frames * 2);
            for (std::size_t i = 0; i < frames * 2; ++i) replay_data_[i].store(0.0f, std::memory_order_relaxed);
            replay_frames_ = frames;
            replay_pos_.store(0);
        }
        replay_bus_.store(bus);
        replay_on_.store(true);
    } else if (action == "stop") {
        replay_on_.store(false);
    } else if (action == "save") {
        if (!replay_data_ || replay_frames_ == 0 || replay_pos_.load(std::memory_order_acquire) == 0)
            return {{"ok", false}, {"error", "the replay buffer is empty"}};
        const std::string format = as_str(store_->get("replay.format"));
        std::unique_ptr<AudioFileWriter> writer =
            format == "mp3" ? make_mp3_writer(as_int(store_->get("recorder.mp3_kbps"), 192)) : make_audio_writer(format.empty() ? "flac" : format);
        if (!writer) return {{"ok", false}, {"error", "the format " + format + " is not available on this system"}};
        std::string folder = as_str(store_->get("recorder.folder"));
        const std::filesystem::path dir = folder.empty() ? default_recordings_dir(opt_.install_dir) : path_from_utf8(folder);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string name = "Replay_" + expand_file_pattern("{date}_{time}") + writer->extension();
        const std::filesystem::path file = dir / path_from_utf8(name);
        std::string err;
        if (!writer->open(file, engine_rate_, 2, SampleFormat::pcm24, err)) return {{"ok", false}, {"error", err}};
        const std::size_t end = replay_pos_.load(std::memory_order_acquire);
        const std::size_t have = std::min(end, replay_frames_);
        std::vector<float> chunk(8192 * 2);
        for (std::size_t done = 0; done < have;) {
            const std::size_t n = std::min<std::size_t>(8192, have - done);
            for (std::size_t i = 0; i < n; ++i) {
                const std::size_t at = ((end - have + done + i) % replay_frames_) * 2;
                chunk[i * 2] = replay_data_[at].load(std::memory_order_relaxed);
                chunk[i * 2 + 1] = replay_data_[at + 1].load(std::memory_order_relaxed);
            }
            writer->write(chunk.data(), n);
            done += n;
        }
        writer->close();
        return {{"ok", true}, {"file", path_to_utf8(file)}, {"seconds", round1(static_cast<double>(have) / engine_rate_)}};
    } else if (action != "status") {
        return {{"ok", false}, {"error", "unknown replay action: " + action}};
    }
    return {{"ok", true}, {"on", replay_on_.load()},
            {"seconds", round1(replay_frames_ ? static_cast<double>(std::min(replay_pos_.load(), replay_frames_)) / engine_rate_ : 0.0)}};
}

// Spectrum of one bus for the Analyzer app: log-spaced bands in dBFS from the newest samples.
nlohmann::json Engine::spectrum(const nlohmann::json& req) {
    const int bus = req.value("bus", 0);
    if (bus < 0 || bus >= mixer_.buses() || bus >= static_cast<int>(analyzer_.size())) return {{"ok", false}, {"error", "unknown bus"}};
    analyzer_asked_ms_.store(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(),
                             std::memory_order_relaxed);
    std::size_t n = 4096;
    const int want = req.value("size", 4096);
    for (std::size_t s : {512u, 1024u, 2048u, 4096u, 8192u, 16384u, 32768u}) if (static_cast<int>(s) == want) n = s;
    std::vector<float> x(n);
    analyzer_[static_cast<std::size_t>(bus)]->newest(x.data(), n);
    const auto db = spectrum_bands_db(x.data(), n, engine_rate_, std::clamp(req.value("bands", 96), 8, 512));
    nlohmann::json bands = nlohmann::json::array();
    for (float v : db) bands.push_back(std::round(v * 10.0f) / 10.0f);
    return {{"ok", true}, {"bands", bands}, {"sample_rate", engine_rate_}};
}

nlohmann::json Engine::devices() {
    std::lock_guard<std::recursive_mutex> lock(lock_);
    nlohmann::json list = nlohmann::json::array();
    for (const auto& d : device_snapshot_)
        list.push_back({{"id", d.id}, {"name", d.name}, {"api", d.api}, {"dir", d.dir == Direction::input ? "in" : "out"},
                        {"channels", d.channels}, {"sample_rate", d.sample_rate}, {"default", d.is_default}, {"kind", d.kind}, {"bus", d.bus},
                        {"virtual", looks_virtual(d)}});
    return {{"ok", true}, {"devices", std::move(list)}, {"master", master_status()}, {"sample_rate", engine_rate_},
            {"strips", store_->counts().strips}, {"buses", store_->counts().buses}, {"audio_paths", audio_paths()}};
}

nlohmann::json Engine::audio_paths() const {
    auto inputs = nlohmann::json::array(), outputs = nlohmann::json::array();
    const auto endpoint = [](int index, const AudioDevice& dev) {
        return nlohmann::json{{"index", index}, {"name", dev.info().name}, {"active", dev.running()}, {"id", dev.info().id},
                              {"api", dev.info().api}, {"sample_rate", dev.sample_rate()}, {"channels", dev.channels()}};
    };
    for (const auto& input : inputs_) inputs.push_back(endpoint(input.strip, *input.dev));
    if (dj_strip_ >= 0) inputs.push_back({{"index", dj_strip_}, {"name", "DJ"}, {"active", true}, {"api", "internal"},
                                         {"sample_rate", engine_rate_}, {"channels", 2}});
    if (master_) outputs.push_back(endpoint(0, *master_));
    for (const auto& output : outputs_) outputs.push_back(endpoint(output.bus, *output.dev));
    return {{"inputs", std::move(inputs)}, {"outputs", std::move(outputs)},
            {"asio_input", vasio_.daw_active() ? vasio_strip_ : -1}, {"asio_output", vasio_.daw_active() ? vasio_bus_ : -1}};
}

nlohmann::json Engine::master_status() const {
    if (!master_) return nullptr;
    return {{"device", master_->info().name}, {"api", master_->info().api}, {"sample_rate", master_->sample_rate()},
            {"buffer", master_->buffer_frames()}, {"channels", master_->channels()}};
}

nlohmann::json Engine::status() {
    // Callers outside the control path (tests, the window) must not race with a device reopen.
    std::lock_guard<std::recursive_mutex> lock(lock_);
    nlohmann::json ins = nlohmann::json::array(), outs = nlohmann::json::array();
    for (const auto& in : inputs_)
        ins.push_back({{"strip", in.strip}, {"device", in.dev->info().name}, {"sample_rate", in.dev->sample_rate()},
                       {"underruns", in.port->underruns()}, {"drift_ppm", round1(in.port->drift_ppm())}});
    for (const auto& out : outputs_)
        outs.push_back({{"bus", out.bus}, {"device", out.dev->info().name}, {"sample_rate", out.dev->sample_rate()},
                        {"underruns", out.port->underruns()}});
    nlohmann::json insert_routes = nlohmann::json::array();
    if (insert_asio_.is_open())
        for (std::size_t s = 0; s < inserts_.size(); ++s)
            if (inserts_[s].channels > 0) insert_routes.push_back({{"strip", s}, {"first", inserts_[s].first + 1}, {"channels", inserts_[s].channels}});
    auto formats = nlohmann::json::array({"wav", "bwf", "aiff", "flac"});
#ifdef _WIN32
    formats.push_back("mp3");
#endif
    if (recordings_dir_.empty()) recordings_dir_ = path_to_utf8(default_recordings_dir(opt_.install_dir));
    return {{"ok", true}, {"running", running_.load()}, {"api", api_ ? api_->name() : ""}, {"sample_rate", engine_rate_},
            {"recordings_dir", recordings_dir_}, {"recorder_formats", std::move(formats)}, {"apps", apps_ ? apps_->installed_ids() : nlohmann::json::array()},
            {"strips", store_->counts().strips}, {"buses", store_->counts().buses}, {"analyzer_buses", analyzer_.size()},
            {"cycles", cycles_.load()}, {"master", master_status()}, {"audio_paths", audio_paths()},
            {"inputs", ins}, {"outputs", outs},
            {"vban", {{"running", vban_.running()}, {"packets_in", vban_.packets_in()}, {"packets_out", vban_.packets_out()}}},
            {"driver", {{"endpoints", driver_endpoints_.load()}, {"vb_cable", cable_endpoints_.load()}}},
            {"asio", {{"available", asio_available()}, {"virtual_link", vasio_.is_open()}, {"daw_active", vasio_.daw_active()}, {"clients", vasio_.active_clients()},
                      {"insert_active", insert_asio_.daw_active()}, {"insert_routes", std::move(insert_routes)}}},
            {"mqtt", {{"on", mqtt_ != nullptr}, {"connected", mqtt_ && mqtt_->connected()}, {"error", mqtt_ ? mqtt_->last_error() : std::string()}}}};
}

std::string system_language() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
        std::string s;
        for (const wchar_t* p = name; *p != 0; ++p) s += static_cast<char>(*p < 128 ? *p : '?');
        return s;
    }
    return "en";
#else
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* v = std::getenv(var); v != nullptr && *v != 0 && std::string(v) != "C" && std::string(v) != "POSIX") {
            std::string s(v);
            s = s.substr(0, s.find_first_of(".@"));
            std::replace(s.begin(), s.end(), '_', '-');
            return s;
        }
    }
    return "en";
#endif
}

nlohmann::json Engine::strings(const std::string& language) {
    std::string lang = language;
    if (lang.empty()) lang = as_str(store_->get("app.language"));
    if (lang.empty() || lang == "system") lang = system_language();
    nlohmann::json langs = nlohmann::json::array();
    try {
        auto t = Translations::from_base_file(opt_.lang_base);
        nlohmann::json problems = nlohmann::json::array();
        std::vector<std::filesystem::path> dirs = opt_.lang_dirs;
        if (apps_)
            for (const auto& d : apps_->language_dirs()) dirs.push_back(d);
        for (const auto& dir : dirs)
            for (const auto& p : t.load_language_dir(dir)) problems.push_back(p);
        const std::string code = t.select(lang);
        for (const auto& l : t.languages()) langs.push_back({{"code", l.code}, {"name", l.name}, {"native", l.native}, {"rtl", l.rtl}});
        return {{"ok", true}, {"language", code}, {"requested", lang}, {"rtl", t.current().rtl},
                {"plural", Translations::plural_rule_name(t.current().plural)}, {"languages", langs},
                {"strings", t.export_strings()}, {"problems", problems}};
    } catch (const std::exception& e) {
        return {{"ok", false}, {"error", e.what()}, {"language", "en"}, {"strings", nlohmann::json::object()}, {"languages", langs}};
    }
}

void Engine::on_volume_key(int key) {
    // Hook dispatcher thread: same try-lock pattern as MIDI.
    for (int i = 0; i < 50; ++i) {
        std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
        if (!lock.owns_lock()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        if (!control_) return;
        const std::string bus = "bus[" + std::to_string(as_int(store_->get("volkeys.bus"), 0)) + "].";
        if (key == 0) {
            const auto m = store_->get(bus + "mute");
            control_->set(bus + "mute", !(m && m->is_boolean() && m->get<bool>()), "volume-keys");
        } else {
            const auto st = store_->get("volkeys.step");
            const double step = st && st->is_number() ? st->get<double>() : 2.0;
            const auto g = store_->get(bus + "gain");
            const double gain = g && g->is_number() ? g->get<double>() : 0.0;
            control_->set(bus + "gain", gain + key * step, "volume-keys");
        }
        return;
    }
}

void Engine::start_mqtt() {
    if (mqtt_) mqtt_->stop();
    mqtt_.reset();
    const auto on = store_->get("remote.mqtt.on");
    if (!on || !on->is_boolean() || !on->get<bool>()) return;
    MqttConfig c;
    c.host = as_str(store_->get("remote.mqtt.host"));
    c.port = as_int(store_->get("remote.mqtt.port"), 1883);
    c.user = as_str(store_->get("remote.mqtt.user"));
    c.password = as_str(store_->get("remote.mqtt.password"));
    c.prefix = as_str(store_->get("remote.mqtt.topic"));
    if (c.prefix.empty()) c.prefix = "soundbar";
    const auto ha = store_->get("remote.mqtt.ha_discovery");
    c.ha_discovery = !ha || !ha->is_boolean() || ha->get<bool>();
    c.strips = mixer_.strips();
    c.buses = mixer_.buses();
    for (int s = 0; s < c.strips; ++s) c.strip_names.push_back(as_str(store_->get("strip[" + std::to_string(s) + "].label")));
    for (int b = 0; b < c.buses; ++b) c.bus_names.push_back(as_str(store_->get("bus[" + std::to_string(b) + "].label")));
    for (auto& n : c.strip_names) if (n.empty()) n = "Input " + std::to_string(&n - c.strip_names.data() + 1);
    for (auto& n : c.bus_names) if (n.empty()) n = "Bus " + std::to_string(&n - c.bus_names.data() + 1);
    if (c.host.empty()) return;
    mqtt_ = std::make_unique<MqttClient>();
    mqtt_->start(
        c,
        [this](const std::string& key, const nlohmann::json& value) {
            for (int i = 0; i < 50; ++i) {
                std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
                if (lock.owns_lock()) {
                    if (control_) control_->set(key, value, "mqtt");
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        },
        [this]() {
            std::vector<std::pair<std::string, nlohmann::json>> out;
            for (int i = 0; i < 100; ++i) {
                std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
                if (!lock.owns_lock()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
                for (const auto& pat : {"strip[*].gain", "strip[*].mute", "bus[*].gain", "bus[*].mute"})
                    for (const auto& k : store_->expand(pat)) out.emplace_back(k, *store_->get(k));
                break;
            }
            return out;
        });
}

void Engine::open_midi() {
    midi_error_ = midi_io_.open(as_str(store_->get("midi.in_device")), as_str(store_->get("midi.out_device")),
                                [this](const MidiMessage& m) { on_midi(m); });
}

void Engine::on_midi(const MidiMessage& m, bool from_vban) {
    // Controller input is also sent over the network as VBAN MIDI (not what came from there).
    if (!from_vban)
        if (const auto s = vban_serial(); s && s->midi_on && !s->midi_ip.empty()) {
            const int len = (m.type() == 0xC0 || m.type() == 0xD0) ? 2 : 3;
            const char bytes[3] = {static_cast<char>(m.status), static_cast<char>(m.data1), static_cast<char>(m.data2)};
            vban_.send_serial(s->midi_stream, s->midi_ip, std::string_view(bytes, static_cast<std::size_t>(len)), 31250, true);
        }
    // MIDI thread: same try-lock pattern as VBAN text (the engine may be closing ports while locked).
    for (int i = 0; i < 20; ++i) {
        std::unique_lock<std::recursive_mutex> lock(lock_, std::try_to_lock);
        if (lock.owns_lock()) {
            if (!control_) return;
            const bool was_learning = midi_map_.learning();
            const auto actions = midi_map_.handle(m, [this](const std::string& key) { return store_->get(key).value_or(nlohmann::json()); });
            for (const auto& a : actions) control_->set(a.key, a.value, "midi");
            if (was_learning && !midi_map_.learning()) {
                std::ofstream out(midi_file(), std::ios::binary | std::ios::trunc);
                out << midi_map_.to_json().dump(1) << "\n";
            }
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

nlohmann::json Engine::schema(const nlohmann::json& paths) const {
    // Describes parameters for generic settings forms: type, unit, range, step, enum keys, special values.
    nlohmann::json params = nlohmann::json::object();
    if (!paths.is_array()) return {{"ok", false}, {"error", "paths must be an array"}};
    for (const auto& pat : paths) {
        if (!pat.is_string()) continue;
        for (const auto& key : store_->expand(pat.get<std::string>())) {
            const auto r = registry_->resolve(key);
            if (!r || r->param == nullptr) continue;
            const ParamInfo& p = *r->param;
            nlohmann::json d = {{"type", p.type}, {"name", p.name}, {"step", p.step}};
            if (!p.unit.empty()) d["unit"] = p.unit;
            if (p.range) d["min"] = p.range->first, d["max"] = p.range->second;
            if (p.hard) d["hard_min"] = p.hard->first, d["hard_max"] = p.hard->second;
            if (!p.values.empty()) d["values"] = p.values;
            if (!p.allowed.empty()) d["allowed"] = p.allowed;
            if (p.spec.contains("presets")) d["presets"] = p.spec["presets"];
            if (p.spec.contains("note")) d["note"] = p.spec["note"];
            if (!p.special.empty()) {
                nlohmann::json s = nlohmann::json::array();
                for (const auto& [v, label] : p.special) s.push_back({{"value", v}, {"label", label}});
                d["special"] = s;
            }
            params[key] = std::move(d);
        }
    }
    return {{"ok", true}, {"params", params}};
}

nlohmann::json Engine::midi(const nlohmann::json& req) {
    const std::string action = req.value("action", std::string("map"));
    auto save = [&] {
        if (midi_file().empty()) return;
        std::ofstream out(midi_file(), std::ios::binary | std::ios::trunc);
        out << midi_map_.to_json().dump(1) << "\n";
    };
    if (action == "devices") return {{"ok", true}, {"inputs", MidiIo::inputs()}, {"outputs", MidiIo::outputs()}, {"error", midi_error_}};
    if (action == "map") return {{"ok", true}, {"map", midi_map_.to_json()}, {"learning", midi_map_.learning()}};
    if (action == "set_map") {
        midi_map_ = MidiMap::from_json(req.value("map", nlohmann::json::object()));
        save();
        return {{"ok", true}, {"bindings", midi_map_.bindings().size()}};
    }
    if (action == "learn") {
        const std::string target = req.value("target", std::string());
        if (!registry_->resolve(target)) return {{"ok", false}, {"error", "unknown parameter: " + target}};
        const auto mode = midi_mode_from(req.value("mode", std::string("absolute"))).value_or(MidiMode::absolute);
        midi_map_.learn(target, mode, req.value("min", 0.0), req.value("max", 1.0));
        return {{"ok", true}, {"learning", true}};
    }
    if (action == "cancel") {
        midi_map_.cancel_learn();
        return {{"ok", true}};
    }
    if (action == "inject") {  // for tests and virtual controllers: process a message as if it arrived
        MidiMessage m{static_cast<std::uint8_t>(req.value("status", 0)), static_cast<std::uint8_t>(req.value("data1", 0)),
                      static_cast<std::uint8_t>(req.value("data2", 0))};
        const auto actions = midi_map_.handle(m, [this](const std::string& key) { return store_->get(key).value_or(nlohmann::json()); });
        for (const auto& a : actions) control_->set(a.key, a.value, "midi");
        if (!midi_map_.learning()) save();
        return {{"ok", true}, {"applied", actions.size()}};
    }
    return {{"ok", false}, {"error", "unknown midi action: " + action}};
}

void Engine::load_state() {
    if (opt_.state_file.empty()) return;
    std::error_code ec;
    std::filesystem::path file = opt_.state_file;
    if (!std::filesystem::exists(file, ec)) {
        if (opt_.defaults_file.empty() || !std::filesystem::exists(opt_.defaults_file, ec)) return;
        file = opt_.defaults_file;  // first start: installer choices become the first saved state
        dirty_.store(true);
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) return;
    try {
        const auto doc = nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
        if (doc.value("format", 0) != 1 || !doc.contains("values") || !doc["values"].is_object()) return;
        for (auto it = doc["values"].begin(); it != doc["values"].end(); ++it) store_->set(it.key(), it.value(), true);
    } catch (const std::exception&) {
        // A broken state file is ignored; the next save replaces it.
    }
}

void Engine::save_state() {
    if (opt_.state_file.empty() || !store_) return;
    nlohmann::json values = nlohmann::json::object();
    for (const auto& [k, v] : store_->values()) values[k] = v;
    const nlohmann::json doc = {{"format", 1}, {"product", "SoundBar"}, {"values", values}};
    std::error_code ec;
    std::filesystem::create_directories(opt_.state_file.parent_path(), ec);
    const auto tmp = opt_.state_file.parent_path() / (opt_.state_file.filename().string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << doc.dump(1) << '\n';
    }
    std::filesystem::rename(tmp, opt_.state_file, ec);
    if (!ec) dirty_.store(false);
}

void Engine::update_devices(std::vector<DeviceInfo> devices) {
    const auto contains = [](const auto& list, Direction dir, const std::string& id) {
        return std::any_of(list.begin(), list.end(), [&](const auto& d) { return d.dir == dir && d.id == id; });
    };
    const auto default_out = [](const auto& list) {
        const auto d = std::find_if(list.begin(), list.end(), [](const auto& item) {
            return item.dir == Direction::output && item.is_default;
        });
        return d == list.end() ? std::string{} : d->id;
    };
    const auto changed = [&](Direction dir, const std::string& id) {
        return !id.empty() && !id.starts_with("app:") && contains(device_snapshot_, dir, id) != contains(devices, dir, id);
    };
    const std::string a1 = as_str(store_->get("bus[0].out.device"));
    bool reopen = (!contains(devices, Direction::output, a1) || a1.empty()) && default_out(device_snapshot_) != default_out(devices);
    for (int s = 0; s < mixer_.strips() && !reopen; ++s)
        reopen = changed(Direction::input, as_str(store_->get("strip[" + std::to_string(s) + "].in.device")));
    for (int b = 0; b < mixer_.buses() && !reopen; ++b)
        reopen = changed(Direction::output, as_str(store_->get("bus[" + std::to_string(b) + "].out.device")));

    if (!reopen) {
        const auto virtual_change = [&](const auto& old_list, const auto& new_list) {
            return std::any_of(old_list.begin(), old_list.end(), [&](const auto& d) {
                return is_vb_cable_output(d) && !contains(new_list, Direction::output, d.id);
            });
        };
        reopen = virtual_change(device_snapshot_, devices) || virtual_change(devices, device_snapshot_);
    }

    const bool lost_master = master_ && (!master_->running() ||
        (contains(device_snapshot_, Direction::output, master_->info().id) && !contains(devices, Direction::output, master_->info().id)));
    if (lost_master && recorder_.recording()) recorder_.stop();
    if (reopen || lost_master) reopen_.store(true);
    device_snapshot_ = std::move(devices);
}

void Engine::saver_loop() {
    std::unique_lock<std::mutex> lk(saver_mutex_);
    auto next_scan = std::chrono::steady_clock::now();
    auto next_state_save = next_scan;
    while (running_.load()) {
        saver_cv_.wait_for(lk, std::chrono::seconds(2));
        if (!running_.load()) break;
        lk.unlock();
        std::optional<std::vector<DeviceInfo>> devices;
        if (std::chrono::steady_clock::now() >= next_scan) {
            std::string error;
            auto snapshot = api_->list(error);
            if (error.empty()) devices = std::move(snapshot);
            next_scan = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }
        if (apps_) {
            if (!catalog_fetched_ && opt_.fetch_catalog) {
                catalog_fetched_ = true;
                apps_->refresh();  // network: outside the engine lock
            }
            apps_->supervise();
        }
        {
            std::lock_guard<std::recursive_mutex> lock(lock_);
            if (apps_ && apps_->running("sb.soundboard") != soundboard_keys_active_) refresh_hotkeys();
            if (devices && running_.load()) update_devices(std::move(*devices));
            if (midi_reopen_.exchange(false)) open_midi();
            if (mqtt_restart_.exchange(false)) start_mqtt();
            if (!recorder_.recording() && reopen_.exchange(false) && running_.load()) {
                close_devices();
                std::string err;
                open_devices(err);
            }
            if (recorder_config_dirty_ && !recorder_.recording()) configure_recording();
            const auto now = std::chrono::steady_clock::now();
            if (dirty_.load() && now >= next_state_save) {
                save_state();
                next_state_save = now + std::chrono::milliseconds(350);
            }
            mixer_.collect_garbage();
            const int stop_after = as_int(store_->get("recorder.stop_after_s"), 0);
            if (stop_after > 0 && recorder_.recording() && recorder_.primary().seconds() >= stop_after) recorder_.stop();
        }
        lk.lock();
    }
}

}  // namespace sb::engine
