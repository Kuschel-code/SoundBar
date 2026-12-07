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

TEST_CASE("Control server drains connected clients and removes its change listener") {
    if (!fs::exists(model_dir / "params.json")) return;
    const auto state = fs::temp_directory_path() / "sb-server-stop-test";
    fs::remove_all(state);
    sb::engine::EngineOptions eo;
    eo.model_dir = model_dir;
    eo.state_file = state / "state.json";
    eo.api = "null";
    auto engine = std::make_unique<sb::engine::Engine>(eo);
    std::string err;
    REQUIRE_MESSAGE(engine->start(err), err);
    sb::engine::ServerOptions so;
    so.port = 0;
    so.token = "server-stop-test";

    for (int i = 0; i < 2; ++i) {
        auto server = std::make_unique<sb::engine::Server>(*engine, so);
        REQUIRE_MESSAGE(server->start(err), err);
        Client subscriber(server->port());
        subscriber.send("SBCP/1 server-stop-test\n");
        REQUIRE(subscriber.line()["op"] == "welcome");
        REQUIRE(subscriber.request({{"op", "subscribe"}, {"paths", {"bus[0].gain"}}})["ok"] == true);

        Client pending(server->port());
        pending.send("GET / HTTP/1.1\r\n");  // still waiting for the end of the headers
        server.reset();
        CHECK(subscriber.read_until("\n").empty());
        CHECK(pending.read_until("\n").empty());

        sb::ControlClient local;
        CHECK(engine->handle({{"op", "set"}, {"path", "bus[0].gain"}, {"value", -i - 1}}, local)["ok"] == true);
    }
    engine->stop();
    fs::remove_all(state);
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
        sb::engine::Server server(engine, so);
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
        server.stop();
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
