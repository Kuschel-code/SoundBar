#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/app_package.hpp"
#include "sb/apphost.hpp"
#include "sb/engine/app_manager.hpp"
#include "sb/error.hpp"
#include "sb/sha256.hpp"
#include "miniz.h"

namespace fs = std::filesystem;

namespace {

using Files = std::vector<std::pair<std::string, std::string>>;

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

fs::path fresh_dir(const char* name) {
    const fs::path d = fs::temp_directory_path() / name;
    fs::remove_all(d);
    fs::create_directories(d);
    return d;
}

std::string make_manifest(const std::string& id, const std::string& version, const Files& files,
                          const std::string& engine, const std::string& service,
                          const std::string& range = ">=2.0.0 <3.0.0", const std::vector<std::string>& depends = {},
                          int module_abi = 1) {
    nlohmann::json comps = {{"engine", nullptr}, {"service", nullptr}, {"ui", nullptr}};
    if (!engine.empty()) comps["engine"] = {{"module", engine}};
    if (!service.empty()) comps["service"] = {{"exe", service}};
    nlohmann::json list = nlohmann::json::array();
    for (const auto& [path, data] : files)
        list.push_back({{"path", path}, {"size", data.size()}, {"sha256", sb::sha256_hex(data)}});
    nlohmann::json req = {{"soundbar", range}, {"module_abi", module_abi}, {"control_protocol", 1},
                          {"platform", "windows-x64"}};
    nlohmann::json m = {{"format", 1},
                        {"id", id},
                        {"name", "Test"},
                        {"version", version},
                        {"summary", "Test app"},
                        {"publisher", "SoundBar"},
                        {"category", "tools"},
                        {"requires", req},
                        {"depends", depends},
                        {"provides", {{"features", nlohmann::json::array()}}},
                        {"components", comps},
                        {"permissions", nlohmann::json::array()},
                        {"files", list}};
    return m.dump(2) + "\n";
}

fs::path write_zip(const fs::path& file, const Files& entries) {
    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof zip);
    REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
    for (const auto& [name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_LEVEL));
    void* buf = nullptr;
    std::size_t size = 0;
    REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
    std::ofstream out(file, std::ios::binary);
    out.write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
    mz_free(buf);
    mz_zip_writer_end(&zip);
    return file;
}

fs::path write_package(const fs::path& file, const std::string& manifest, const Files& files) {
    Files entries{{sb::kAppManifestName, manifest}};
    entries.insert(entries.end(), files.begin(), files.end());
    return write_zip(file, entries);
}

sb::AppHost::Options options(const fs::path& root) {
    sb::AppHost::Options o;
    o.root = root;
    o.host_version = *sb::SemVer::parse("2.0.0");
    o.pipe_name = "sb-test-pipe";
    return o;
}

struct FakeState {
    bool alive = true;
    int code = 0;
};

class FakeProcess : public sb::Process {
public:
    explicit FakeProcess(std::shared_ptr<FakeState> s) : s_(std::move(s)) {}
    bool running() override { return s_->alive; }
    std::optional<int> exit_code() override {
        if (s_->alive) return std::nullopt;
        return s_->code;
    }
    void terminate() override { s_->alive = false; }

private:
    std::shared_ptr<FakeState> s_;
};

struct StartRecord {
    fs::path exe;
    sb::EnvVars env;
    std::shared_ptr<FakeState> state;
};

class FakeLauncher : public sb::ProcessLauncher {
public:
    std::vector<StartRecord> started;
    std::unique_ptr<sb::Process> start(const fs::path& exe, const std::vector<std::string>& /*args*/,
                                       const sb::EnvVars& env, std::string& /*error*/) override {
        auto st = std::make_shared<FakeState>();
        started.push_back({exe, env, st});
        return std::make_unique<FakeProcess>(st);
    }
};

std::string env_value(const sb::EnvVars& env, const std::string& key) {
    for (const auto& [k, v] : env)
        if (k == key) return v;
    return {};
}

bool contains(const std::vector<sb::AppEvent>& ev, const std::string& text) {
    for (const auto& e : ev)
        if (e.message.find(text) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST_CASE("AppHost: install, load and use an audio module") {
    const fs::path root = fresh_dir("sb-apphost-module");
    const fs::path module_file = SB_TEST_MODULE;
    const std::string module_path = "engine/" + module_file.filename().string();
    const Files files{{module_path, read(module_file)}};
    const std::string manifest = make_manifest("sb.example", "1.0.0", files, module_path, "");
    const fs::path pkg = write_package(root / "sb.example-1.0.0.sbapp", manifest, files);

    auto loader = sb::make_native_module_loader();
    FakeLauncher launcher;
    {
        sb::AppHost host(options(root / "apps"), *loader, launcher);
        const sb::InstalledApp& app = host.install(pkg, sb::sha256_hex(manifest));
        CHECK(app.id == "sb.example");
        CHECK(fs::exists(root / "apps" / "sb.example" / "1.0.0" / sb::kAppManifestName));

        const auto ev = host.start_all(0);
        CHECK(contains(ev, "started"));
        REQUIRE(host.is_running("sb.example"));
        CHECK(host.token_for("sb.example").size() == 64);

        const auto types = host.node_types();
        REQUIRE(types.size() == 1);
        CHECK(types[0].app_id == "sb.example");
        CHECK(types[0].id == "example_gain");
        CHECK(types[0].slot == SB_SLOT_STRIP);
        CHECK(types[0].params_scope == "strip[].example");

        const sb_node_type* t = types[0].type;
        sb_host h{SB_MODULE_ABI, nullptr, nullptr};
        void* node = t->create(&h);
        REQUIRE(node != nullptr);
        CHECK(t->prepare(node, 48000.0, 64, 2) == 0);
        float in0[4] = {1, 2, 3, 4}, in1[4] = {-1, -2, -3, -4}, out0[4] = {}, out1[4] = {};
        const float* ins[2] = {in0, in1};
        float* outs[2] = {out0, out1};
        const float gain = 0.5f;
        const sb_process_ctx ctx{ins, outs, 4, 2, &gain, 0};
        t->process(node, &ctx);
        CHECK(out0[3] == doctest::Approx(2.0));
        CHECK(out1[0] == doctest::Approx(-0.5));
        t->destroy(node);

        host.stop_all();
        CHECK_FALSE(host.is_running("sb.example"));
    }
    sb::AppHost again(options(root / "apps"), *loader, launcher);
    CHECK(again.load_state().empty());
    REQUIRE(again.installed().count("sb.example") == 1);
    again.remove("sb.example", false);
    CHECK_FALSE(fs::exists(root / "apps" / "sb.example"));
    fs::remove_all(root);
}

TEST_CASE("App packages: tampering is rejected") {
    const fs::path root = fresh_dir("sb-apphost-verify");
    const Files files{{"ui/index.js", "export function mount() {}\n"}};
    const std::string manifest = make_manifest("sb.test", "1.0.0", files, "", "");
    const std::string sha = sb::sha256_hex(manifest);
    const fs::path dest = root / "target";

    const fs::path good = write_package(root / "good.sbapp", manifest, files);
    CHECK_THROWS_AS(sb::extract_sbapp(good, dest, std::string(64, '0')), sb::Error);  // manifest does not match the catalog

    const fs::path extra = write_zip(root / "extra.sbapp", {{sb::kAppManifestName, manifest}, files[0], {"ui/evil.js", "x"}});
    CHECK_THROWS_WITH_AS(sb::extract_sbapp(extra, dest, sha), doctest::Contains("not in the manifest"), sb::Error);

    const fs::path escape = write_zip(root / "escape.sbapp", {{sb::kAppManifestName, manifest}, files[0], {"../evil.js", "x"}});
    CHECK_THROWS_WITH_AS(sb::extract_sbapp(escape, dest, sha), doctest::Contains("invalid path"), sb::Error);

    Files changed = files;
    changed[0].second[0] = 'E';  // same size, different content
    const fs::path tampered = write_package(root / "changed.sbapp", manifest, changed);
    CHECK_THROWS_WITH_AS(sb::extract_sbapp(tampered, dest, sha), doctest::Contains("checksum"), sb::Error);

    const fs::path missing = write_zip(root / "missing.sbapp", {{sb::kAppManifestName, manifest}});
    CHECK_THROWS_WITH_AS(sb::extract_sbapp(missing, dest, sha), doctest::Contains("missing"), sb::Error);

    CHECK_FALSE(fs::exists(dest));
    CHECK_FALSE(fs::exists(root / "target.part"));
    const auto m = sb::extract_sbapp(good, dest, sha);
    CHECK(m.id == "sb.test");
    CHECK(sb::verify_app_files(m, dest).empty());
    std::ofstream(dest / "ui" / "index.js", std::ios::app) << "// modified\n";
    CHECK(sb::verify_app_files(m, dest).size() == 1);
    fs::remove_all(root);
}

TEST_CASE("AppHost: a service is supervised and switched off after two crashes") {
    const fs::path root = fresh_dir("sb-apphost-service");
    const Files files{{"service/service.exe", "not a real program"}};
    const std::string manifest = make_manifest("sb.service", "1.0.0", files, "", "service/service.exe");
    const fs::path pkg = write_package(root / "service.sbapp", manifest, files);
    auto loader = sb::make_native_module_loader();
    FakeLauncher launcher;
    sb::AppHost host(options(root / "apps"), *loader, launcher);
    host.install(pkg, sb::sha256_hex(manifest));
    host.start_all(0);
    REQUIRE(launcher.started.size() == 1);
    const auto& env = launcher.started[0].env;
    CHECK(env_value(env, "SOUNDBAR_PIPE") == "sb-test-pipe");
    CHECK(env_value(env, "SOUNDBAR_APP_ID") == "sb.service");
    CHECK(env_value(env, "SOUNDBAR_APP_TOKEN") == host.token_for("sb.service"));
    CHECK(host.token_for("sb.service").size() == 64);

    launcher.started.back().state->alive = false;
    launcher.started.back().state->code = 3;
    auto ev = host.supervise(10);
    CHECK(contains(ev, "restarted"));
    CHECK(launcher.started.size() == 2);
    CHECK(host.supervise(11).empty());  // running again

    launcher.started.back().state->alive = false;
    ev = host.supervise(20);
    CHECK(contains(ev, "switched off"));
    CHECK_FALSE(host.is_running("sb.service"));
    CHECK_FALSE(host.installed().at("sb.service").enabled);
    fs::remove_all(root);
}

TEST_CASE("AppHost: dependencies and compatibility") {
    const fs::path root = fresh_dir("sb-apphost-rules");
    const Files files{{"ui/index.js", "x"}};
    auto loader = sb::make_native_module_loader();
    FakeLauncher launcher;
    sb::AppHost host(options(root / "apps"), *loader, launcher);

    const std::string needs = make_manifest("sb.needs", "1.0.0", files, "", "", ">=2.0.0 <3.0.0", {"sb.missing"});
    CHECK_THROWS_WITH_AS(host.install(write_package(root / "a.sbapp", needs, files), sb::sha256_hex(needs)),
                         doctest::Contains("needs sb.missing"), sb::Error);
    const std::string newer = make_manifest("sb.newer", "1.0.0", files, "", "", ">=3.0.0");
    CHECK_THROWS_WITH_AS(host.install(write_package(root / "b.sbapp", newer, files), sb::sha256_hex(newer)),
                         doctest::Contains("needs a different SoundBar version"), sb::Error);
    CHECK(host.installed().empty());
    for (const auto& e : fs::directory_iterator(root / "apps"))
        CHECK_MESSAGE(e.path().filename().string().rfind(".install-", 0) != 0, "leftovers: " << e.path().string());

    const Files mod{{"engine/m.dll", "x"}};
    const std::string abi2 = make_manifest("sb.abi", "1.0.0", mod, "engine/m.dll", "", ">=2.0.0", {}, 2);
    CHECK(host.incompatibility(sb::AppManifest::parse(abi2)).has_value());
    fs::remove_all(root);
}

TEST_CASE("App Manager offers the latest bundled language pack without a catalog") {
    const fs::path root = fresh_dir("sb-apphost-bundled-language");
    const fs::path bundled = root / "bundled-apps";
    fs::create_directories(bundled);
    const Files files{{"lang/de.json", "{}"}};
    for (const std::string version : {"1.4.0", "1.5.0"}) {
        auto manifest = nlohmann::json::parse(make_manifest("sb.language-pack", version, files, "", ""));
        manifest["requires"].erase("platform");
        manifest["components"]["lang"] = {{"dir", "lang"}};
        write_package(bundled / ("sb.language-pack-" + version + ".sbapp"), manifest.dump(), files);
    }
    sb::engine::AppManagerOptions opt;
    opt.root = root / "apps";
    opt.bundled_dir = bundled;
    opt.host_version = "2.0.0";
    sb::engine::AppManager manager(opt);
    CHECK(manager.start().empty());
    CHECK(manager.installed_ids().empty());
    const auto offers = manager.list().at("apps");
    REQUIRE(offers.size() == 1);
    CHECK(offers[0].at("state") == "available");
    CHECK(offers[0].at("latest") == "1.5.0");
    REQUIRE(manager.install("sb.language-pack").empty());
    CHECK(manager.list().at("apps")[0].at("installed") == "1.5.0");
    CHECK(manager.language_dirs().size() == 1);
    CHECK(manager.remove("sb.language-pack", false).empty());
    CHECK_FALSE(fs::exists(root / "apps" / "sb.language-pack"));
    CHECK(manager.language_dirs().empty());
    CHECK(manager.list().at("apps")[0].at("state") == "available");
    fs::remove_all(root);
}

TEST_CASE("AppHost restores the app and its settings if removal cannot save state") {
    const auto root = fresh_dir("sb-apphost-remove-rollback");
    const auto installed = root / "apps";
    const auto settings = installed / "settings" / "sb.example.json";
    const Files files{{"ui/index.js", "export default {};"}};
    const auto manifest = make_manifest("sb.example", "1.0.0", files, "", "");
    const auto package = write_package(root / "example.sbapp", manifest, files);
    auto loader = sb::make_native_module_loader();
    FakeLauncher launcher;
    sb::AppHost host(options(installed), *loader, launcher);
    host.install(package, sb::sha256_hex(manifest));
    host.start_app("sb.example", 0);
    fs::create_directories(settings.parent_path());
    std::ofstream(settings) << "{\"volume\":1}";
    fs::create_directory(installed / "apps-state.json.tmp");
    CHECK_THROWS_AS(host.remove("sb.example", false), sb::Error);
    CHECK(host.is_running("sb.example"));
    CHECK(fs::is_regular_file(settings));
    CHECK(fs::is_regular_file(installed / "sb.example/1.0.0/ui/index.js"));

    fs::remove(installed / "apps-state.json.tmp");
    host.remove("sb.example", false);
    CHECK_FALSE(fs::exists(settings));
    CHECK_FALSE(fs::exists(installed / "sb.example"));
    CHECK_FALSE(host.is_running("sb.example"));
    host.install(package, sb::sha256_hex(manifest));
    host.start_app("sb.example", 0);
    CHECK(host.is_running("sb.example"));
    fs::remove_all(root);
}

TEST_CASE("AppHost preserves the previous package if repairing its version cannot save state") {
    const fs::path root = fresh_dir("sb-apphost-repair-rollback");
    const fs::path installed = root / "apps";
    auto loader = sb::make_native_module_loader();
    FakeLauncher launcher;
    sb::AppHost host(options(installed), *loader, launcher);
    const Files old_files{{"ui/index.js", "old package"}}, new_files{{"ui/index.js", "new package"}};
    const auto old_manifest = make_manifest("sb.example", "1.0.0", old_files, "", "");
    const auto new_manifest = make_manifest("sb.example", "1.0.0", new_files, "", "");
    const auto previous = write_package(root / "old.sbapp", old_manifest, old_files);
    const auto update = write_package(root / "new.sbapp", new_manifest, new_files);
    const auto dir = host.install(previous, sb::sha256_hex(old_manifest)).dir;
    fs::create_directory(installed / "apps-state.json.tmp");
    CHECK_THROWS(host.install(update, sb::sha256_hex(new_manifest)));
    CHECK(read(dir / "ui" / "index.js") == "old package");
    fs::remove(installed / "apps-state.json.tmp");
    CHECK(host.load_state().empty());
    CHECK(host.installed().count("sb.example") == 1);
    fs::remove(dir / "ui" / "index.js");
    CHECK_FALSE(host.load_state().empty());
    CHECK(host.installed().empty());
    fs::remove_all(root);
}

TEST_CASE("A real process start returns the exit code") {
    auto launcher = sb::make_native_process_launcher();
#ifdef _WIN32
    const char* comspec = std::getenv("ComSpec");
    const fs::path exe = comspec != nullptr ? fs::path(comspec) : fs::path("C:\\Windows\\System32\\cmd.exe");
    const std::vector<std::string> args{"/c", "exit 3"};
#else
    const fs::path exe = "/bin/sh";
    const std::vector<std::string> args{"-c", "exit 3"};
#endif
    std::string err;
    auto p = launcher->start(exe, args, {{"SOUNDBAR_TEST", "1"}}, err);
    REQUIRE_MESSAGE(p != nullptr, err);
    for (int i = 0; i < 500 && p->running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(p->exit_code() == 3);
}
