#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "sb/engine/engine.hpp"
#include "sb/engine/server.hpp"
#include "sb/utf8.hpp"
#include "sb/websocket.hpp"

namespace fs = std::filesystem;

namespace {
const fs::path model_dir = SB_MODEL_DIR;

#ifdef _WIN32
using sock_t = SOCKET;
void close_sock(sock_t s) { closesocket(s); }
#else
using sock_t = int;
void close_sock(sock_t s) { ::close(s); }
#endif

// Minimal blocking client for the tests.
struct Client {
    sock_t s;
    std::string buf;
    explicit Client(int port) {
        s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<unsigned short>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
    }
    ~Client() { close_sock(s); }
    void send(const std::string& t) { REQUIRE(::send(s, t.data(), static_cast<int>(t.size()), 0) == static_cast<int>(t.size())); }
    std::string read_until(const std::string& marker) {
        char chunk[4096];
        while (buf.find(marker) == std::string::npos) {
            const auto n = ::recv(s, chunk, static_cast<int>(sizeof chunk), 0);
            if (n <= 0) break;
            buf.append(chunk, static_cast<std::size_t>(n));
        }
        const std::size_t p = buf.find(marker);
        if (p == std::string::npos) return std::exchange(buf, std::string());
        std::string out = buf.substr(0, p + marker.size());
        buf.erase(0, p + marker.size());
        return out;
    }
    nlohmann::json line() { return nlohmann::json::parse(read_until("\n")); }
    nlohmann::json request(const nlohmann::json& j) {
        send(j.dump() + "\n");
        // Skip change events (they carry "ev"); return the reply.
        for (;;) {
            auto r = line();
            if (!r.contains("ev")) return r;
        }
    }
};
}  // namespace

TEST_CASE("WebSocket pieces") {
    // RFC 6455 example key.
    CHECK(sb::websocket_accept("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    const auto d = sb::sha1("abc", 3);
    CHECK(d[0] == 0xa9);
    CHECK(d[19] == 0x9d);

    const auto req = sb::parse_http_request("GET /ws?token=a%20b&x=1 HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n\r\n");
    REQUIRE(req.has_value());
    CHECK(req->path == "/ws");
    CHECK(req->query_param("token") == "a b");
    CHECK(req->header("UPGRADE") == "websocket");
    CHECK_FALSE(sb::parse_http_request("GET /incomplete HTTP/1.1\r\n").has_value());

    sb::WsDecoder dec;
    const std::string big(70000, 'x');
    const std::string frames = sb::websocket_client_frame(sb::WsOpcode::text, "hello", 0x01020304u) +
                               sb::websocket_client_frame(sb::WsOpcode::ping, "p", 7u) +
                               sb::websocket_client_frame(sb::WsOpcode::text, big, 0xdeadbeefu);
    std::vector<sb::WsMessage> got;
    for (std::size_t i = 0; i < frames.size(); i += 1000) {  // arrives in pieces
        auto part = dec.feed(std::string_view(frames).substr(i, 1000));
        got.insert(got.end(), part.begin(), part.end());
    }
    REQUIRE(got.size() == 3);
    CHECK(got[0].payload == "hello");
    CHECK(got[1].op == sb::WsOpcode::ping);
    CHECK(got[2].payload == big);
    CHECK(sb::websocket_frame(sb::WsOpcode::text, "hi") == std::string("\x81\x02hi", 4));

    sb::WsDecoder strict;
    strict.feed(sb::websocket_frame(sb::WsOpcode::text, "unmasked"));
    CHECK_FALSE(strict.error().empty());
}

TEST_CASE("Engine with null devices: control server end to end") {
    if (!fs::exists(model_dir / "params.json")) {
        MESSAGE("data model missing – skipped");
        return;
    }
    const fs::path state = fs::temp_directory_path() / "sb-engine-test";
    fs::remove_all(state);
    fs::create_directories(state);

    sb::engine::EngineOptions eo;
    eo.model_dir = model_dir;
    eo.state_file = state / "state.json";
    eo.api = "null";
    eo.null_tone_hz = 1000;
    eo.null_block = 256;
    eo.strips = 2;
    eo.buses = 2;
    std::string err;
    {
        auto engine_owner = std::make_unique<sb::engine::Engine>(eo);
        auto& engine = *engine_owner;
        REQUIRE_MESSAGE(engine.start(err), err);
        sb::engine::ServerOptions so;
        so.port = 0;  // any free port
        so.token = "test-token";
        so.ui_dir = state;
        so.devices_file = state / "devices.json";
        {
            std::ofstream(state / "index.html") << "<!doctype html><title>SoundBar</title>";
        }
        auto server_owner = std::make_unique<sb::engine::Server>(engine, so);
        auto& server = *server_owner;
        REQUIRE_MESSAGE(server.start(err), err);
        REQUIRE(server.port() > 0);

        // Line protocol.
        {
            Client c(server.port());
            c.send("SBCP/1 wrong\n");
            CHECK(c.line()["ok"] == false);
        }
        Client c(server.port());
        c.send("SBCP/1 test-token\n");
        CHECK(c.line()["op"] == "welcome");
        auto r = c.request({{"op", "hello"}, {"client", "test"}});
        CHECK(r["ok"] == true);
        CHECK(r["server"]["product"] == "SoundBar");
        r = c.request({{"op", "status"}});
        CHECK(r["api"] == "null");
        CHECK(r["strips"] == 2);

        // A test tone on strip 0 through the default route to A1.
        r = c.request({{"op", "set"}, {"path", "strip[0].in.device"}, {"value", "null:in:0"}});
        CHECK(r["ok"] == true);
        for (int i = 0; i < 100 && engine.status()["inputs"].empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        c.request({{"op", "meters"}});  // reset peaks
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        r = c.request({{"op", "meters"}});
        REQUIRE(r["strips"].size() == 2);
        CHECK(r["strips"][0][0].get<double>() > -20.0);   // tone at about −12 dBFS
        CHECK(r["buses"][0][0].get<double>() > -20.0);    // routed to A1 by default
        CHECK(r["strips"][1][0].get<double>() < -100.0);  // strip 1 has no device

        r = c.request({{"op", "script"}, {"text", "Strip(0).Mute = 1"}});
        CHECK(r["applied"] == 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        c.request({{"op", "meters"}});
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        r = c.request({{"op", "meters"}});
        CHECK(r["buses"][0][0].get<double>() < -100.0);

        // A compressed export still has playable PCM in the cassette; the next take leaves the first file intact.
        REQUIRE(c.request({{"op", "set"}, {"path", "recorder.folder"}, {"value", sb::path_to_utf8(state)}})["ok"] == true);
        REQUIRE(c.request({{"op", "set"}, {"path", "recorder.pattern"}, {"value", "fixed-take"}})["ok"] == true);
        REQUIRE(c.request({{"op", "set"}, {"path", "recorder.format"}, {"value", "flac"}})["ok"] == true);
        REQUIRE(c.request({{"op", "set"}, {"path", "strip[0].mute"}, {"value", false}})["ok"] == true);
        REQUIRE(c.request({{"op", "recorder"}, {"action", "start"}})["recording"] == true);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto saved = c.request({{"op", "recorder"}, {"action", "stop"}});
        REQUIRE(saved["ok"] == true);
        const auto preview_id = saved.at("preview").get<std::string>();
        REQUIRE_FALSE(preview_id.empty());
        REQUIRE(saved.at("waveform").is_array());
        CHECK(saved.at("waveform").size() <= 192);
        bool audible = false;
        for (const auto& peak : saved.at("waveform")) audible |= peak.get<int>() > 0;
        CHECK(audible);
        const auto first_take = sb::path_from_utf8(saved.at("file").get<std::string>());
        REQUIRE(fs::file_size(first_take) > 0);
        const std::string url = "/recording-preview?id=" + preview_id;
        {
            Client playback(server.port());
            playback.send("GET " + url + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
            CHECK(playback.read_until("\r\n").starts_with("HTTP/1.1 403"));
        }
        {
            Client playback(server.port());
            playback.send("GET " + url + "&token=test-token HTTP/1.1\r\nHost: localhost\r\nRange: bytes=0-3\r\n\r\n");
            const auto response = playback.read_until("\r\n\r\n");
            CHECK(response.starts_with("HTTP/1.1 206"));
            CHECK(response.find("Content-Type: audio/wav") != std::string::npos);
            CHECK(playback.read_until("RIFF") == "RIFF");
        }
        {
            constexpr int pcm_offset = 44;
            constexpr int pcm_bytes = 4096;
            Client playback(server.port());
            playback.send("GET " + url + "&token=test-token HTTP/1.1\r\nHost: localhost\r\nRange: bytes=" +
                          std::to_string(pcm_offset) + "-" + std::to_string(pcm_offset + pcm_bytes - 1) + "\r\n\r\n");
            CHECK(playback.read_until("\r\n\r\n").starts_with("HTTP/1.1 206"));
            const auto pcm = playback.read_until(std::string(pcm_bytes + 1, '\0'));  // read to EOF
            CHECK(pcm.size() == pcm_bytes);
            CHECK(pcm.find_first_not_of('\0') != std::string::npos);  // the test tone on A1
        }
        const auto next = c.request({{"op", "recorder"}, {"action", "start"}});
        REQUIRE(next["recording"] == true);
        CHECK(next["file"] != saved["file"]);
        CHECK(fs::exists(first_take));
        CHECK(c.request({{"op", "recorder"}, {"action", "stop"}})["ok"] == true);
        {
            Client playback(server.port());
            playback.send("GET " + url + "&token=test-token HTTP/1.1\r\nHost: localhost\r\n\r\n");
            CHECK(playback.read_until("\r\n").starts_with("HTTP/1.1 404"));
        }
        REQUIRE(c.request({{"op", "set"}, {"path", "strip[0].mute"}, {"value", true}})["ok"] == true);

        // Subscriptions deliver change events from other clients.
        c.request({{"op", "subscribe"}, {"paths", {"bus[*]"}}});
        {
            Client other(server.port());
            other.send("SBCP/1 test-token\n");
            other.line();
            CHECK(other.request({{"op", "set"}, {"path", "Bus(1).Mute"}, {"value", true}})["ok"] == true);
        }
        auto ev = c.line();
        CHECK(ev["ev"] == "changed");
        CHECK(ev["path"] == "bus[1].mute");

        // WebSocket with token; wrong token is refused.
        {
            Client ws(server.port());
            ws.send("GET /ws?token=nope HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
            CHECK(ws.read_until("\r\n\r\n").find("403") != std::string::npos);
        }
        {
            Client ws(server.port());
            ws.send("GET /ws?token=test-token HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
            const std::string head = ws.read_until("\r\n\r\n");
            CHECK(head.find("101") != std::string::npos);
            CHECK(head.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
            ws.send(sb::websocket_client_frame(sb::WsOpcode::text, R"({"op":"get","paths":["strip[0].mute"],"id":7})", 0x11223344u));
            // Server frame: 0x81, length, payload (unmasked, < 126 bytes here).
            std::string frame = ws.read_until("}}");
            REQUIRE(frame.size() > 2);
            const auto reply = nlohmann::json::parse(frame.substr(2));
            CHECK(reply["id"] == 7);
            CHECK(reply["values"]["strip[0].mute"] == true);
        }
        // Static UI file.
        {
            Client http(server.port());
            http.send("GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
            const std::string resp = http.read_until("</title>");
            CHECK(resp.find("200 OK") != std::string::npos);
            CHECK(resp.find("<title>SoundBar</title>") != std::string::npos);
        }
        // VBAN loopback: A1 → stream "Loop" → 127.0.0.1 → strip 1 (which has no device).
        c.request({{"op", "set"}, {"path", "strip[0].mute"}, {"value", false}});
        r = c.request({{"op", "script"}, {"text",
            "vban.out[0].ip = \"127.0.0.1\"; vban.out[0].port = 46981; vban.out[0].name = \"Loop\"; vban.out[0].route = 0; vban.out[0].on = 1;"
            "vban.in[0].port = 46981; vban.in[0].name = \"Loop\"; vban.in[0].route = 1; vban.in[0].on = 1; Strip(1).A1 = 0; vban.enable = 1"}});
        CHECK(r["applied"] == 11);
        for (int i = 0; i < 60 && !engine.status()["vban"]["running"].get<bool>(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        c.request({{"op", "meters"}});
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        r = c.request({{"op", "meters"}});
        CHECK(r["strips"][1][0].get<double>() > -30.0);  // the tone arrives over the network
        const auto st = c.request({{"op", "status"}});
        CHECK(st["vban"]["packets_in"].get<std::uint64_t>() > 10);
        c.request({{"op", "set"}, {"path", "vban.enable"}, {"value", false}});

        // Recorder: the test tone on A1 (strip 0 is muted above, so unmute first).
        c.request({{"op", "set"}, {"path", "strip[0].mute"}, {"value", false}});
        c.request({{"op", "set"}, {"path", "recorder.folder"}, {"value", sb::path_to_utf8(state / "rec")}});
        r = c.request({{"op", "recorder"}, {"action", "start"}});
        REQUIRE(r["ok"] == true);
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        r = c.request({{"op", "recorder"}, {"action", "stop"}});
        CHECK(r["recording"] == false);
        const fs::path take = sb::path_from_utf8(r["file"].get<std::string>());
        REQUIRE(fs::exists(take));
        CHECK(fs::file_size(take) > 44 + 48000 * 2 * 3 / 4);  // at least ~0.25 s of 24-bit stereo
        c.request({{"op", "set"}, {"path", "strip[0].mute"}, {"value", true}});

        // MIDI: learn a CC for bus 1 gain and drive it with an injected message.
        CHECK(c.request({{"op", "midi"}, {"action", "learn"}, {"target", "bus[1].gain"}, {"min", -60}, {"max", 12}})["ok"] == true);
        c.request({{"op", "midi"}, {"action", "inject"}, {"status", 0xB0}, {"data1", 21}, {"data2", 10}});
        r = c.request({{"op", "midi"}, {"action", "inject"}, {"status", 0xB0}, {"data1", 21}, {"data2", 127}});
        CHECK(r["applied"] == 1);
        CHECK(c.request({{"op", "get"}, {"paths", {"bus[1].gain"}}})["values"]["bus[1].gain"] == 12.0);
        CHECK(fs::exists(state / "midi.json"));

        // Pairing a phone: PIN from the window (master token), /pair over HTTP, then a device token.
        r = c.request({{"op", "pair_start"}});
        REQUIRE(r["ok"] == true);
        const std::string pin = r["pin"].get<std::string>();
        CHECK(pin.size() == 6);
        std::string device_token;
        {
            Client http(server.port());
            http.send("GET /pair?pin=" + pin + "&name=Phone HTTP/1.1\r\nHost: x\r\n\r\n");
            const std::string resp = http.read_until("}");
            CHECK(resp.find("200 OK") != std::string::npos);
            device_token = nlohmann::json::parse(resp.substr(resp.find("\r\n\r\n") + 4))["token"].get<std::string>();
        }
        {
            Client again(server.port());  // the PIN works only once
            again.send("GET /pair?pin=" + pin + " HTTP/1.1\r\nHost: x\r\n\r\n");
            CHECK(again.read_until("}").find("403") != std::string::npos);
        }
        {
            Client phone(server.port());
            phone.send("SBCP/1 " + device_token + "\n");
            CHECK(phone.line()["op"] == "welcome");
            CHECK(phone.request({{"op", "get"}, {"paths", {"bus[0].gain"}}})["ok"] == true);
            CHECK(phone.request({{"op", "pair_start"}})["ok"] == false);  // devices cannot pair others
        }
        CHECK(c.request({{"op", "pair_devices"}})["devices"].size() == 1);
        const std::string dev_id = c.request({{"op", "pair_devices"}})["devices"][0]["id"].get<std::string>();
        c.request({{"op", "pair_revoke"}, {"device", dev_id}});
        {
            Client phone(server.port());
            phone.send("SBCP/1 " + device_token + "\n");
            CHECK(phone.line()["ok"] == false);  // revoked
        }

        CHECK(c.request({{"op", "command"}, {"name", "shutdown"}})["ok"] == true);
        CHECK(engine.shutdown_requested());
        CHECK(engine.cycles() > 10);
        // Destroy the server while a subscribed client is still connected, then change a parameter on the engine.
        server_owner.reset();
        sb::ControlClient local;
        REQUIRE(engine.handle({{"op", "set"}, {"path", "strip[1].mute"}, {"value", true}}, local)["ok"] == true);
        engine.stop();
    }
    // State was saved and is loaded again.
    REQUIRE(fs::exists(state / "state.json"));
    sb::engine::Engine again(eo);
    REQUIRE(again.start(err));
    sb::ControlClient cc;
    const auto r = again.handle({{"op", "get"}, {"paths", {"strip[0].mute", "bus[1].mute"}}}, cc);
    CHECK(r["values"]["strip[0].mute"] == true);
    CHECK(r["values"]["bus[1].mute"] == true);
    again.stop();
    fs::remove_all(state);
}

TEST_CASE("A take includes synchronized preroll and separate armed inputs") {
    struct Contents {
        std::vector<float> samples;
        int channels = 0;
    };
    class MemoryWriter final : public sb::AudioFileWriter {
    public:
        explicit MemoryWriter(Contents& result) : result_(result) {}
        bool open(const fs::path&, int, int channels, sb::SampleFormat, std::string&) override {
            result_.channels = channels;
            return true;
        }
        void write(const float* data, std::size_t frames) override {
            result_.samples.insert(result_.samples.end(), data, data + frames * result_.channels);
        }
        void close() override {}
        bool is_open() const override { return true; }
        std::uint64_t frames() const override { return result_.samples.size() / static_cast<std::size_t>(result_.channels); }
        const char* extension() const override { return ".wav"; }
    private:
        Contents& result_;
    };

    sb::MixerLayout layout;
    layout.sample_rate = 32;
    layout.max_block = 16;
    layout.strip_channels = {1, 1};
    layout.bus_channels = {2};
    sb::Mixer mixer;
    mixer.configure(layout);
    sb::engine::RecordingCapture capture;
    sb::engine::RecordingConfig config;
    config.armed = {0, 1};
    config.multitrack = true;
    config.preroll_seconds = 1;
    capture.configure(config, layout);
    Contents primary, stems[2];
    int stem = 0;

    float first[]{0.1f, 0.2f}, second[]{0.3f, 0.4f}, mix[]{0.5f, 0.6f, 0.7f, 0.8f};
    const float* strips[]{first, second};
    float* buses[]{mix};
    capture.capture(mixer, strips, buses, 2);
    std::string error;
    REQUIRE_MESSAGE(capture.start(fs::temp_directory_path() / "soundbar-memory-take-test.wav",
        std::make_unique<MemoryWriter>(primary), [&]() { return std::make_unique<MemoryWriter>(stems[stem++]); },
        sb::SampleFormat::float32, error), error);
    first[0] = 0.11f;
    second[0] = 0.31f;
    mix[0] = 0.51f;
    capture.capture(mixer, strips, buses, 1);
    capture.stop();
    REQUIRE(capture.files().size() == 3);
    CHECK(capture.files()[1].stem().string().ends_with("_Track1"));
    CHECK(capture.files()[2].stem().string().ends_with("_Track2"));
    CHECK((primary.samples == std::vector<float>{0.5f, 0.6f, 0.7f, 0.8f, 0.51f, 0.6f}));
    CHECK((stems[0].samples == std::vector<float>{0.1f, 0.2f, 0.11f}));
    CHECK((stems[1].samples == std::vector<float>{0.3f, 0.4f, 0.31f}));
}

TEST_CASE("Composite patch selects individual inputs before or after their faders") {
    sb::MixerLayout layout;
    layout.smooth_ms = 0;
    layout.strip_channels = {1, 2};
    layout.bus_channels = {2};
    sb::Mixer mixer;
    mixer.configure(layout);
    auto* bus = mixer.bus_dsp(0);
    REQUIRE(bus);
    bus->mode.store(static_cast<int>(sb::dsp::BusMode::composite));
    mixer.set_composite_source(0, 3);
    mixer.set_composite_source(1, 1);
    mixer.set_strip_mute(0, true);
    const float mono[] = {0.25f, 0.35f};
    const float stereo[] = {0.11f, 0.12f, 0.21f, 0.22f};
    const float* input[] = {mono, stereo};
    float out[4]{};
    float* outputs[] = {out};
    mixer.process(input, outputs, 2);
    CHECK(out[0] == doctest::Approx(0.12));
    CHECK(out[1] == doctest::Approx(0.25));
    CHECK(out[2] == doctest::Approx(0.22));
    CHECK(out[3] == doctest::Approx(0.35));
    mixer.set_composite_post(true);
    mixer.process(input, outputs, 2);
    CHECK(out[0] == doctest::Approx(0.12));
    CHECK(out[1] == doctest::Approx(0.0));
}

TEST_CASE("Adding a track preserves existing mixer addresses after restart") {
    const auto state = fs::temp_directory_path() / ("sb-layout-" + sb::engine::make_token());
    sb::engine::EngineOptions options;
    options.state_file = state / "state.json";
    options.model_dir = model_dir;
    options.api = "null";
    sb::ControlClient client;
    std::string err;
    auto engine = std::make_unique<sb::engine::Engine>(options);
    REQUIRE_MESSAGE(engine->start(err), err);
    for (int i = 0; i < 5; ++i) {
        const auto key = "strip[" + std::to_string(i) + "].label";
        REQUIRE(engine->handle({{"op", "set"}, {"path", key}, {"value", "Reserved " + std::to_string(i)}}, client)["ok"] == true);
    }
    REQUIRE(engine->handle({{"op", "set"}, {"path", "strip[0].route[1]"}, {"value", true}}, client)["ok"] == true);
    CHECK(engine->handle({{"op", "track_add"}, {"kind", "input"}, {"device", "null:out:0"}}, client)["ok"] == false);
    const auto added = engine->handle({{"op", "track_add"}, {"kind", "input"}, {"device", "null:in:0"}}, client);
    REQUIRE(added["ok"] == true);
    CHECK(added["index"] == 8);
    CHECK(engine->handle({{"op", "status"}}, client)["strips"] == 9);
    const auto duplicate = engine->handle({{"op", "track_add"}, {"kind", "input"}, {"device", "null:in:0"}}, client);
    CHECK(duplicate["index"] == 8);
    engine->stop();
    engine = std::make_unique<sb::engine::Engine>(options);
    REQUIRE_MESSAGE(engine->start(err), err);
    CHECK(engine->handle({{"op", "status"}}, client)["strips"] == 9);
    const auto config = engine->handle({{"op", "get"}, {"paths", {"strip[0].route[1]", "strip[5].type", "strip[8].in.device"}}}, client)["values"];
    CHECK(config["strip[0].route[1]"] == true);
    CHECK(config["strip[5].type"] == "virtual");
    CHECK(config["strip[8].in.device"] == "null:in:0");
    engine->stop();
    fs::remove_all(state);
}

TEST_CASE("Track removal preserves settings and duplicate starts muted and disconnected") {
    sb::engine::EngineOptions options;
    options.model_dir = model_dir;
    options.api = "null";
    sb::ControlClient client;
    std::string err;
    auto engine = std::make_unique<sb::engine::Engine>(options);
    REQUIRE_MESSAGE(engine->start(err), err);
    auto request = [&](const nlohmann::json& j) { return engine->handle(j, client); };
    const auto set = [&](const std::string& path, const nlohmann::json& value) {
        REQUIRE(request({{"op", "set"}, {"path", path}, {"value", value}})["ok"] == true);
    };
    set("strip[0].in.device", "null:in:0");
    set("strip[0].label", "Microphone");
    set("strip[0].gain", -9);
    set("strip[0].route[1]", true);
    const auto edit = [&](const char* action, const char* kind, int index) {
        return request({{"op", "track_edit"}, {"action", action}, {"kind", kind}, {"index", index}});
    };
    const auto copy = edit("duplicate", "strip", 0);
    REQUIRE(copy["ok"] == true);
    CHECK(copy["index"] == 1);
    const auto duplicate = request({{"op", "get"}, {"paths", {"strip[1]"}}})["values"];
    CHECK(duplicate["strip[1].in.device"] == "");
    CHECK(duplicate["strip[1].label"] == "Microphone (2)");
    CHECK(duplicate["strip[1].mute"] == true);
    CHECK(duplicate["strip[1].gain"] == -9);
    CHECK(duplicate["strip[1].route[1]"] == true);

    CHECK(edit("remove", "bus", 0)["ok"] == false);
    REQUIRE(edit("remove", "strip", 0)["ok"] == true);
    const auto removed = request({{"op", "get"}, {"paths", {"strip[0].removed", "strip[0].in.device"}}})["values"];
    CHECK(removed["strip[0].removed"] == true);
    CHECK(removed["strip[0].in.device"] == "null:in:0");
    REQUIRE(edit("restore", "strip", 0)["ok"] == true);
    const auto restored = request({{"op", "get"}, {"paths", {"strip[0].removed", "strip[0].route[1]"}}})["values"];
    CHECK(restored["strip[0].removed"] == false);
    CHECK(restored["strip[0].route[1]"] == true);
}

TEST_CASE("Removed mixer tracks stay silent without suppressing the remaining solo logic") {
    sb::MixerLayout layout;
    layout.smooth_ms = 0;
    layout.strip_channels = {1, 1};
    layout.bus_channels = {1, 1};
    sb::Mixer mixer;
    mixer.configure(layout);
    for (int strip = 0; strip < 2; ++strip)
        for (int bus = 0; bus < 2; ++bus) mixer.set_route(strip, bus, true);
    mixer.set_strip_solo(0, true);
    mixer.set_strip_removed(0, true);
    mixer.set_bus_removed(1, true);
    const float a[]{0.4f}, b[]{0.2f};
    const float* input[]{a, b};
    float master[]{0.0f}, secondary[]{1.0f};
    float* output[]{master, secondary};
    mixer.process(input, output, 1);
    CHECK(master[0] == doctest::Approx(0.2));
    CHECK(secondary[0] == 0.0f);

    mixer.set_strip_removed(0, false);
    mixer.set_bus_removed(1, false);
    mixer.process(input, output, 1);
    CHECK(master[0] == doctest::Approx(0.4));
    CHECK(secondary[0] == doctest::Approx(0.4));
}

TEST_CASE("Signal diagnostics report input and pre-fader peaks independently of mute") {
    sb::MixerLayout layout;
    layout.smooth_ms = 0;
    layout.strip_channels = {2};
    layout.bus_channels = {2};
    sb::Mixer mixer;
    mixer.configure(layout);
    mixer.set_strip_mute(0, true);
    const float samples[]{-0.1f, 0.6f};
    const float* input[]{samples};
    mixer.process(input, nullptr, 1);
    CHECK(mixer.take_strip_input_peak(0) == doctest::Approx(0.6));
    CHECK(mixer.take_strip_pre_fader_peak(0) == doctest::Approx(0.6));
    CHECK(mixer.take_strip_peak(0, 0) == 0.0f);
    CHECK(mixer.take_strip_peak(0, 1) == 0.0f);
    CHECK(mixer.take_strip_input_peak(0) == 0.0f);
}
