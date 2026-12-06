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
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "sb/build_info.hpp"
#include "sb/engine/engine.hpp"
#include "sb/engine/server.hpp"
#include "sb/utf8.hpp"

#ifndef _WIN32
#include <sys/stat.h>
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

int usage() {
    std::cout << "soundbar-engine [--api auto|wasapi|null] [--port N] [--lan] [--model DIR] [--ui DIR] [--state-dir DIR]\n"
                 "                [--strips N] [--buses N] [--tone HZ] [--list-devices] [--version]\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    EngineOptions eo;
    ServerOptions so;
    fs::path state_dir = default_state_dir();
    fs::path model_dir, ui_dir;
    bool list_devices = false;
    bool no_catalog = false;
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
        else if (a == "--port") so.port = std::atoi(next().c_str());
        else if (a == "--lan") so.lan = true;
        else if (a == "--model") model_dir = sb::path_from_utf8(next());
        else if (a == "--ui") ui_dir = sb::path_from_utf8(next());
        else if (a == "--state-dir") state_dir = sb::path_from_utf8(next());
        else if (a == "--strips") eo.strips = std::atoi(next().c_str());
        else if (a == "--buses") eo.buses = std::atoi(next().c_str());
        else if (a == "--tone") eo.null_tone_hz = std::atof(next().c_str());
        else if (a == "--list-devices") list_devices = true;
        else if (a == "--no-catalog") no_catalog = true;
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
    if (model_dir.empty()) {
        std::vector<fs::path> c = {here / "model", here.parent_path() / "model"};
        if (const char* env = std::getenv("SOUNDBAR_MODEL_DIR")) c.insert(c.begin(), sb::path_from_utf8(env));
#ifdef SB_MODEL_DIR
        c.push_back(SB_MODEL_DIR);
#endif
        model_dir = first_existing(c, "params.json");
    }
    if (ui_dir.empty()) {
        std::vector<fs::path> c = {here / "ui", here.parent_path() / "ui"};
#ifdef SB_UI_DIR
        c.push_back(SB_UI_DIR);
#endif
        ui_dir = first_existing(c, "index.html");
    }
    {
        std::vector<fs::path> c = {here / "lang", here.parent_path() / "lang"};
#ifdef SB_I18N_DIR
        c.push_back(SB_I18N_DIR);
#endif
        const fs::path base = first_existing(c, "en.json");
        if (!base.empty()) eo.lang_base = base / "en.json";
#ifdef SB_I18N_DIR
        // Development build: the repository's i18n/ folder acts as an installed language pack.
        if (fs::exists(fs::path(SB_I18N_DIR) / "languages.json")) eo.lang_dirs.push_back(SB_I18N_DIR);
#endif
    }

    if (list_devices) {
        std::string err;
        for (const char* name : {"wasapi", "null"}) {
            auto api = std::string(name) == "wasapi" ? make_wasapi_api() : make_null_api();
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
    eo.model_dir = model_dir;
    eo.apps_root = state_dir.parent_path() / "apps";
    eo.defaults_file = here.parent_path() / "defaults.json";
    eo.bundled_apps = here.parent_path() / "bundled-apps";
    eo.install_dir = here.parent_path();
    eo.release_pubkey = bi.release_pubkey;
    eo.fetch_catalog = !no_catalog;
    eo.state_file = state_dir / "state.json";
    Engine engine(eo);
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
    const fs::path info = state_dir / "control.json";
    {
        std::ofstream out(info, std::ios::binary | std::ios::trunc);
        out << nlohmann::json({{"port", server.port()}, {"token", so.token}}).dump() << "\n";
    }
#ifndef _WIN32
    chmod(info.c_str(), 0600);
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
    while (!g_stop.load() && !engine.shutdown_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(100));

    server.stop();
    engine.stop();
    fs::remove(info, ec);
    std::cout << "SoundBar engine stopped\n";
    return 0;
}
