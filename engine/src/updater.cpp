#include "sb/engine/updater.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "sb/error.hpp"
#include "sb/minisign.hpp"
#include "sb/semver.hpp"
#include "sb/sha256.hpp"
#include "sb/update.hpp"
#include "sb/utf8.hpp"

namespace sb::engine {
namespace fs = std::filesystem;

namespace {
std::uint64_t now_s() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

// "HH:MM-HH:MM" in local time, also over midnight ("22:00-04:00"). Empty or unreadable = any time.
bool in_window(const std::string& window, int minute_of_day) {
    int a = 0, b = 0, c = 0, d = 0;
    if (window.empty() || std::sscanf(window.c_str(), "%d:%d-%d:%d", &a, &b, &c, &d) != 4) return true;
    const int from = a * 60 + b, to = c * 60 + d;
    if (from == to) return true;
    return from < to ? (minute_of_day >= from && minute_of_day < to) : (minute_of_day >= from || minute_of_day < to);
}

int local_minute_of_day() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm.tm_hour * 60 + tm.tm_min;
}
}  // namespace

Updater::Updater(std::string current_version, std::string release_pubkey, fs::path download_dir, std::function<UpdateSettings()> settings)
    : current_(std::move(current_version)), pubkey_(std::move(release_pubkey)), dir_(std::move(download_dir)), settings_(std::move(settings)),
      http_(make_native_http_client()) {}

Updater::~Updater() {
    stop();
    if (worker_.joinable()) worker_.join();
}

void Updater::start() {
    if (run_.exchange(true)) return;
    thread_ = std::thread([this] { loop(); });
}

void Updater::stop() {
    run_.store(false);
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Updater::loop() {
    std::uint64_t last = 0;
    bool startup = true;
    for (int i = 0; i < 40 && run_.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));  // let SoundBar finish starting
    while (run_.load()) {
        const UpdateSettings s = settings_();
        const bool due = s.mode != "off" && (last == 0 || now_s() - last >= static_cast<std::uint64_t>(std::max(1, s.interval_h)) * 3600);
        if (due || check_now_.exchange(false)) {
            last = now_s();
            check();
            // At every start: when a newer version exists and the mode is "install automatically", install it right away
            // (once per version, so a failing installer does not come back at every start).
            if (startup && s.mode == "auto") {
                std::string version;
                bool available = false;
                {
                    std::lock_guard<std::mutex> lk(mutex_);
                    available = available_;
                    version = latest_;
                }
                if (available && !version.empty() && !tried_before(version)) {
                    remember_tried(version);
                    install_async();
                }
            }
            startup = false;
        }
        // Later during the session: in mode "auto" a newer version is installed inside the time window, either at once
        // ("restart = now") or when SoundBar is closed ("restart = exit": downloaded and verified now, started on exit).
        if (!startup) {
            std::string version;
            if (auto_due(settings_(), version)) {
                remember_tried(version);
                install_async(settings_().restart == "now");
            }
        }
        std::unique_lock<std::mutex> lk(mutex_);
        cv_.wait_for(lk, std::chrono::seconds(30), [this] { return !run_.load() || check_now_.load(); });
    }
}

bool Updater::auto_due(const UpdateSettings& s, std::string& version) {
    if (s.mode != "auto" || !in_window(s.window, local_minute_of_day())) return false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (!available_ || installing_ || checking_ || latest_.empty()) return false;
        version = latest_;
    }
    return !tried_before(version);
}

bool Updater::tried_before(const std::string& version) const {
    std::ifstream in(dir_ / "auto-update-tried.txt");
    std::string line;
    return in && std::getline(in, line) && line == version;
}

void Updater::remember_tried(const std::string& version) const {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    std::ofstream out(dir_ / "auto-update-tried.txt", std::ios::trunc);
    out << version << "\n";
}

void Updater::check_async() {
    check_now_.store(true);
    cv_.notify_all();
}

void Updater::check() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (checking_ || installing_) return;
        checking_ = true;
        error_.clear();
    }
    std::string error;
    bool available = false;
    std::string latest, notes, installer_url, sums_url, sig_url, installer_name;
    try {
        if (!http_) throw Error("updates are not available on this platform");
        const UpdateSettings s = settings_();
        const auto current = SemVer::parse(current_);
        if (!current) throw Error("unknown version of this build: " + current_);
        const HttpResponse r = http_->get("https://api.github.com/repos/" + s.repo + "/releases?per_page=30");
        if (r.status != 200) throw Error("releases not reachable (" + (r.status ? "HTTP " + std::to_string(r.status) : r.error) + ")");
        const auto releases = parse_github_releases(r.body);
        const auto channel = parse_channel(s.channel).value_or(Channel::stable);
        const auto pick = pick_update(releases, channel, *current, s.skipped);
        if (pick) {
            available = true;
            latest = pick->version.str();
            for (const auto& [name, url] : pick->assets) {
                if (name.rfind("SoundBar-Setup-", 0) == 0 && name.size() > 4 && name.substr(name.size() - 4) == ".exe") {
                    installer_name = name;
                    installer_url = url;
                } else if (name == "SHA256SUMS") {
                    sums_url = url;
                } else if (name == "SHA256SUMS.minisig") {
                    sig_url = url;
                }
            }
            try {  // release notes: the "body" of the release
                const auto j = nlohmann::json::parse(r.body);
                for (const auto& rel : j)
                    if (rel.value("tag_name", std::string()) == pick->tag) notes = rel.value("body", std::string()).substr(0, 1500);
            } catch (...) {
            }
            if (installer_url.empty()) {
                available = false;
                throw Error("version " + latest + " has no installer for Windows yet");
            }
        }
    } catch (const std::exception& e) {
        error = e.what();
    }
    std::lock_guard<std::mutex> lk(mutex_);
    checking_ = false;
    error_ = error;
    available_ = available;
    latest_ = latest;
    notes_ = notes;
    installer_url_ = installer_url;
    sums_url_ = sums_url;
    sig_url_ = sig_url;
    installer_name_ = installer_name;
    checked_at_ = now_s();
}

void Updater::install_async(bool start_now) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (installing_ || !available_) return;
        installing_ = true;
        error_.clear();
        stage_ = "download";
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this, start_now] { install(start_now); });
}

bool Updater::launch(const fs::path& file, std::string& error) {
#ifdef _WIN32
    const std::wstring w = file.wstring();
    // In-place update: the installer closes SoundBar, replaces the program files (settings live in the user profile and
    // stay), and /update=1 makes it start SoundBar again. Windows asks once for administrator approval.
    const auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", w.c_str(), L"/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /update=1", nullptr, SW_SHOWNORMAL));
    if (rc <= 32) {
        error = "the installer could not be started";
        return false;
    }
    return true;
#else
    (void)file;
    error = "installing updates works on Windows only";
    return false;
#endif
}

void Updater::run_pending_on_exit() {
    fs::path file;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        file = prepared_;
        prepared_.clear();
    }
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) return;
    std::string error;
    launch(file, error);
}

void Updater::install(bool start_now) {
    std::string error;
    try {
        std::string url, sums_url, sig_url, name;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            url = installer_url_;
            sums_url = sums_url_;
            sig_url = sig_url_;
            name = installer_name_;
        }
        if (!http_) throw Error("updates are not available on this platform");
        if (sums_url.empty() || sig_url.empty()) throw Error("the release has no signed checksum list – not installing it");
        const auto key = MinisignPublicKey::parse(pubkey_);
        if (!key) throw Error("no release key built in – the update cannot be verified");
        // 1. the signed list of checksums
        const HttpResponse sums = http_->get(sums_url);
        const HttpResponse sig = http_->get(sig_url);
        if (sums.status != 200 || sig.status != 200) throw Error("checksum list not reachable");
        const auto signature = MinisignSignature::parse(sig.body);
        if (!signature) throw Error("checksum signature is unreadable");
        const VerifyStatus st = minisign_verify(*key, *signature, sums.body.data(), sums.body.size(), true);
        if (st != VerifyStatus::ok) throw Error(std::string("update rejected: ") + describe(st));
        std::string expected;
        std::istringstream lines(sums.body);
        for (std::string line; std::getline(lines, line);) {
            const auto sp = line.find_first_of(" \t");
            if (sp == std::string::npos) continue;
            std::string file = line.substr(line.find_first_not_of(" \t*", sp));
            while (!file.empty() && (file.back() == '\r' || file.back() == ' ')) file.pop_back();
            if (file == name) expected = line.substr(0, sp);
        }
        if (expected.empty()) throw Error("the installer is not in the signed checksum list");
        // 2. the installer itself
        std::error_code ec;
        fs::create_directories(dir_, ec);
        const fs::path file = dir_ / path_from_utf8(name);
        std::string err;
        if (!http_->download(url, file, err)) throw Error("download failed: " + err);
        const auto hash = sha256_file_hex(file);
        if (!hash || *hash != expected) {
            fs::remove(file, ec);
            throw Error("the downloaded installer has the wrong checksum – discarded");
        }
        if (!start_now) {  // keep it ready: SoundBar starts it when it is closed
            std::lock_guard<std::mutex> lk(mutex_);
            prepared_ = file;
            stage_ = "ready";
            installing_ = false;
            return;
        }
        {
            std::lock_guard<std::mutex> lk(mutex_);
            stage_ = "start";
        }
        std::string launch_error;
        if (!launch(file, launch_error)) throw Error(launch_error);
    } catch (const std::exception& e) {
        error = e.what();
    }
    std::lock_guard<std::mutex> lk(mutex_);
    installing_ = false;
    error_ = error;
    stage_ = error.empty() ? "started" : "";
}

nlohmann::json Updater::status() {
    std::lock_guard<std::mutex> lk(mutex_);
    nlohmann::json r = {{"ok", true}, {"current", current_}, {"checking", checking_}, {"installing", installing_}, {"available", available_},
                        {"latest", latest_}, {"notes", notes_}, {"stage", stage_}, {"checked_at", checked_at_}};
    if (!error_.empty()) r["error"] = error_;
    return r;
}

}  // namespace sb::engine
