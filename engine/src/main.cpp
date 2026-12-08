// soundbar-engine – the background process of SoundBar (architecture.md 3.1).
//
//   soundbar-engine [--api auto|wasapi|null] [--port N] [--lan] [--model DIR] [--ui DIR] [--state-dir DIR]
//                   [--strips N] [--buses N] [--tone HZ] [--list-devices] [--version]
//
// Writes <state dir>/control.json ({"port", "token"}) so the UI shell and sbtool can connect.

#ifdef _WIN32
#include <windows.h>
#endif

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "sb/build_info.hpp"
#include "sb/engine/engine.hpp"
#include "sb/engine/server.hpp"
#include "sb/utf8.hpp"

#ifndef _WIN32
#include <fcntl.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;
using namespace sb::engine;

namespace {

std::atomic<bool> g_stop{false};

void on_signal(int) { g_stop.store(true); }

#ifdef _WIN32
BOOL WINAPI on_console(DWORD) {
    g_stop.store(true);
    return TRUE;
}
#endif

fs::path exe_dir(const char* argv0) {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return fs::path(buf).parent_path();
#endif
    return fs::absolute(fs::path(argv0)).parent_path();
}

fs::path first_existing(const std::vector<fs::path>& candidates, const char* file) {
    for (const auto& c : candidates) {
        std::error_code ec;
        if (!c.empty() && fs::exists(c / file, ec)) return c;
    }
    return {};
}

#ifndef _WIN32
pid_t open_desktop(int port, const std::string& token) {
    std::string url = "http://127.0.0.1:" + std::to_string(port) + "/?desktop=1&welcome=1&token=" + token;
#ifdef __APPLE__
    char program[] = "/usr/bin/open";
#else
    char program[] = "xdg-open";
#endif
    char* args[] = {program, url.data(), nullptr};
    pid_t child = 0;
    if (posix_spawnp(&child, program, nullptr, nullptr, args, environ) != 0) {
        std::cerr << "Could not open the desktop browser. Install or configure a default browser and try again.\n";
        return 0;
    }
    return child;
}

pid_t open_native_window(const fs::path& resources, const fs::path& state) {
    auto binary = resources / "bin" / "soundbar-window";
#ifdef __APPLE__
    if (resources.parent_path().filename() == "Contents") binary = resources.parent_path() / "MacOS" / "soundbar-window";
#endif
    std::string program = binary.string(), directory = state.string();
    char* args[] = {program.data(), directory.data(), nullptr};
    pid_t child = 0;
    return posix_spawn(&child, program.c_str(), nullptr, nullptr, args, environ) == 0 ? child : 0;
}

bool write_control(const fs::path& info, const std::string& json) {
    std::string staged = (info.parent_path() / "control.XXXXXX").string();
    const int fd = mkstemp(staged.data());
    if (fd < 0) return false;
    std::FILE* file = fdopen(fd, "wb");
    bool ok = false;
    if (file) {
        const auto written = std::fwrite(json.data(), 1, json.size(), file);
        ok = std::fclose(file) == 0 && written == json.size();
    } else {
        ::close(fd);
    }
    std::error_code ec;
    if (ok) fs::rename(staged, info, ec);
    if (ok && !ec) return true;
    fs::remove(staged, ec);
    return false;
}
#endif

int usage() {
    std::cout << "soundbar-engine [--api auto|wasapi|native|null] [--port N] [--lan] [--model DIR] [--ui DIR] [--state-dir DIR]\n"
                 "                [--strips N] [--buses N] [--tone HZ] [--list-devices] [--version]\n";
#ifndef _WIN32
    std::cout << "                [--desktop|--browser] opens a mixer window or the browser\n";
#endif
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);
#endif
    EngineOptions eo;
    ServerOptions so;
    fs::path state_dir = default_state_dir();
    fs::path model_dir, ui_dir;
    bool list_devices = false;
    bool no_catalog = false;
#ifndef _WIN32
    bool desktop = false, browser_only = false, explicit_port = false;
#endif
    const auto& bi = sb::build_info();
    eo.version = bi.version;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << a << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--api") eo.api = next();
        else if (a == "--port") {
            so.port = std::atoi(next().c_str());
#ifndef _WIN32
            explicit_port = true;
#endif
        }
#ifndef _WIN32
        else if (a == "--desktop") desktop = true;
        else if (a == "--browser") { desktop = true; browser_only = true; }
#endif
        else if (a == "--lan") so.lan = true;
        else if (a == "--model") model_dir = sb::path_from_utf8(next());
        else if (a == "--ui") ui_dir = sb::path_from_utf8(next());
        else if (a == "--state-dir") state_dir = sb::path_from_utf8(next());
        else if (a == "--strips") eo.strips = std::atoi(next().c_str());
        else if (a == "--buses") eo.buses = std::atoi(next().c_str());
        else if (a == "--tone") eo.null_tone_hz = std::atof(next().c_str());
        else if (a == "--list-devices") list_devices = true;
        else if (a == "--no-catalog") no_catalog = true;
#ifdef __APPLE__
        else if (a.starts_with("-psn_")) continue;  // Additional argument from older Launch Services.
#endif
        else if (a == "--version") {
            std::cout << "SoundBar engine " << bi.version << "\n";
            return 0;
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            std::cerr << "unknown option " << a << "\n";
            return usage();
        }
    }

    const fs::path here = exe_dir(argv[0]);
    fs::path resources = here.parent_path();
#ifdef __APPLE__
    if (here.filename() == "MacOS" && resources.filename() == "Contents") {
        resources /= "Resources";
        if (argc == 1 || (argc == 2 && std::string_view(argv[1]).starts_with("-psn_"))) desktop = true;
    }
#endif
#ifndef _WIN32
    if (desktop && !explicit_port) so.port = 0;
#endif
    if (model_dir.empty()) {
        std::vector<fs::path> c = {here / "model", resources / "model"};
        if (const char* env = std::getenv("SOUNDBAR_MODEL_DIR")) c.insert(c.begin(), sb::path_from_utf8(env));
#ifdef SB_MODEL_DIR
        c.push_back(SB_MODEL_DIR);
#endif
        model_dir = first_existing(c, "params.json");
    }
    if (ui_dir.empty()) {
        std::vector<fs::path> c = {here / "ui", resources / "ui"};
#ifdef SB_UI_DIR
        c.push_back(SB_UI_DIR);
#endif
        ui_dir = first_existing(c, "index.html");
    }
    {
        std::vector<fs::path> c = {here / "lang", resources / "lang"};
#ifdef SB_I18N_DIR
        c.push_back(SB_I18N_DIR);
#endif
        const fs::path base = first_existing(c, "en.json");
        if (!base.empty()) eo.lang_base = base / "en.json";
#ifdef SB_I18N_DIR
        // Development build: the repository's i18n/ folder acts as an installed language pack.
        if (base == fs::path(SB_I18N_DIR) && fs::exists(base / "languages.json")) eo.lang_dirs.push_back(base);
#endif
    }

    if (list_devices) {
        std::string err;
        for (const std::string_view name : {"wasapi", "native", "null"}) {
            auto api = name == "wasapi" ? make_wasapi_api() : name == "native" ? make_platform_audio_api() : make_null_api();
            if (!api) continue;
            for (const auto& d : api->list(err))
                std::cout << d.api << "  " << (d.dir == Direction::input ? "in " : "out") << "  " << d.sample_rate << " Hz  " << d.channels
                          << " ch  " << (d.is_default ? "* " : "  ") << d.name << "  [" << d.id << "]\n";
        }
        if (!err.empty()) std::cerr << "warning: " << err << "\n";
        return 0;
    }
    if (model_dir.empty()) {
        std::cerr << "ERROR: data model not found (params.json); pass --model DIR\n";
        return 1;
    }

#ifdef _WIN32
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\SoundBar.Engine");
    if (single != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        std::cerr << "ERROR: SoundBar engine is already running in this session\n";
        return 3;
    }
#endif

    std::error_code ec;
    fs::create_directories(state_dir, ec);
    if (ec) { std::cerr << "ERROR: cannot create the SoundBar state folder: " << ec.message() << '\n'; return 1; }
    const fs::path info = state_dir / "control.json";
#ifndef _WIN32
    const int lock = ::open((state_dir / "engine.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock < 0) { std::cerr << "ERROR: cannot open the SoundBar state lock\n"; return 1; }
    if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
        if (desktop) {
            for (int attempt = 0; attempt < 20; ++attempt) {
                try {
                    std::ifstream in(info);
                    const auto connection = nlohmann::json::parse(in);
                    if (!browser_only && open_native_window(resources, state_dir)) return 0;
                    if (open_desktop(connection.at("port").get<int>(), connection.at("token").get<std::string>()) != 0) return 0;
                    break;
                } catch (const nlohmann::json::exception&) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
        }
        std::cerr << "ERROR: SoundBar is already running for this state folder\n";
        return 3;
    }
    fs::remove(info, ec);
#endif
    eo.model_dir = model_dir;
    eo.apps_root = state_dir.parent_path() / "apps";
    eo.defaults_file = resources / "defaults.json";
    eo.bundled_apps = resources / "bundled-apps";
    eo.install_dir = resources;
    eo.release_pubkey = bi.release_pubkey;
    eo.fetch_catalog = !no_catalog;
#ifndef _WIN32
    eo.fetch_catalog = false;
#endif
    eo.state_file = state_dir / "state.json";
    auto engine_owner = std::make_unique<Engine>(eo);
    auto& engine = *engine_owner;
    std::string err;
    if (!engine.start(err)) {
        std::cerr << "ERROR: " << err << "\n";
        return 1;
    }
    so.token = make_token();
    so.ui_dir = ui_dir;
    {
        // Web remote (phones on the LAN) only when switched on in the settings.
        sb::ControlClient cc;
        const auto r = engine.handle({{"op", "get"}, {"paths", {"remote.web.on", "remote.web.bind", "remote.web.token_days"}}}, cc);
        const auto& v = r["values"];
        const bool web = v.value("remote.web.on", false);
        if (web) {
            so.devices_file = state_dir / "devices.json";
            so.lan = so.lan || v.value("remote.web.bind", std::string()) == "lan";
            so.token_days = v.value("remote.web.token_days", 90);
        }
    }
    Server server(engine, so);
    if (!server.start(err)) {
        std::cerr << "ERROR: " << err << "\n";
        engine.stop();
        return 1;
    }

    // Connection info for the UI shell and sbtool (readable only by this user).
    const auto json = nlohmann::json({{"port", server.port()}, {"token", so.token}}).dump() + "\n";
#ifdef _WIN32
    {
        std::ofstream out(info, std::ios::binary | std::ios::trunc);
        out << json;
    }
#else
    if (!write_control(info, json)) { std::cerr << "ERROR: cannot write the SoundBar control file\n"; return 1; }
    pid_t companion = desktop && !browser_only ? open_native_window(resources, state_dir) : 0;
    bool native_window = companion > 0;
    if (desktop && !companion) companion = open_desktop(server.port(), so.token);
    if (desktop && companion == 0) { fs::remove(info, ec); return 1; }
#endif
    const auto st = engine.status();
    std::cout << "SoundBar engine " << bi.version << " running: " << st["api"].get<std::string>() << ", " << st["sample_rate"].get<int>()
              << " Hz, " << st["strips"].get<int>() << " strips, " << st["buses"].get<int>() << " buses\n"
              << "control: http://127.0.0.1:" << server.port() << "/  (token in " << sb::path_to_utf8(info) << ")\n"
              << std::flush;

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
#ifdef _WIN32
    SetConsoleCtrlHandler(on_console, TRUE);
#endif
    while (!g_stop.load() && !engine.shutdown_requested()) {
#ifndef _WIN32
        int exit_status = 0;
        if (companion > 0 && waitpid(companion, &exit_status, WNOHANG) == companion) {
            companion = 0;
            if (native_window) {
                native_window = false;
                if (WIFEXITED(exit_status) && WEXITSTATUS(exit_status) == 0) break;
                companion = open_desktop(server.port(), so.token);
                if (companion == 0) break;
            }
        }
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    server.stop();
    engine.stop();
#ifndef _WIN32
    if (native_window && companion > 0) {
        kill(companion, SIGTERM);
        waitpid(companion, nullptr, 0);
    }
#endif
    fs::remove(info, ec);
    std::cout << "SoundBar engine stopped\n";
    return 0;
}
