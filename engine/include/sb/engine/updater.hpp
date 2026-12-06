#pragma once
// SoundBar updates (docs/architecture.md, updates): looks at the GitHub releases of the repository, tells the
// interface when a newer version exists, and on request downloads the installer, verifies it (signed
// SHA256SUMS + SHA-256) and starts it. Nothing is installed without the user's click.

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "sb/platform.hpp"

namespace sb::engine {

struct UpdateSettings {
    std::string repo = "Kuschel-code/SoundBar";
    std::string channel = "stable";  // stable, beta, nightly
    std::string mode = "notify";     // auto/download/notify = look regularly, off = only on request
    std::string skipped;
    int interval_h = 6;
};

class Updater {
public:
    Updater(std::string current_version, std::string release_pubkey, std::filesystem::path download_dir,
            std::function<UpdateSettings()> settings);
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    void start();                // background thread: checks at start and every interval_h hours
    void stop();
    void check_async();          // look now
    void install_async();        // download, verify, start the installer
    nlohmann::json status();     // {ok, current, checking, installing, available, latest, notes, size, error, checked_at, stage}

private:
    bool tried_before(const std::string& version) const;
    void remember_tried(const std::string& version) const;
    void loop();
    void check();
    void install();

    std::string current_;
    std::string pubkey_;
    std::filesystem::path dir_;
    std::function<UpdateSettings()> settings_;
    std::unique_ptr<HttpClient> http_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> run_{false};
    std::atomic<bool> check_now_{false};
    std::thread thread_;
    std::thread worker_;
    bool checking_ = false, installing_ = false, available_ = false;
    std::string latest_, notes_, error_, stage_, installer_url_, sums_url_, sig_url_, installer_name_;
    std::uint64_t checked_at_ = 0;
};

}  // namespace sb::engine
