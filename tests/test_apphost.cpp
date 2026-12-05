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

#include "kw/app_package.hpp"
#include "kw/apphost.hpp"
#include "kw/error.hpp"
#include "kw/sha256.hpp"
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
        list.push_back({{"path", path}, {"size", data.size()}, {"sha256", kw::sha256_hex(data)}});
    nlohmann::json req = {{"klangwerk", range}, {"module_abi", module_abi}, {"control_protocol", 1},
                          {"platform", "windows-x64"}};
    nlohmann::json m = {{"format", 1},
                        {"id", id},
                        {"name", "Test"},
                        {"version", version},
                        {"summary", "Test-App"},
                        {"publisher", "KlangWerk"},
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
        REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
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
    Files entries{{kw::kAppManifestName, manifest}};
    entries.insert(entries.end(), files.begin(), files.end());
    return write_zip(file, entries);
}

kw::AppHost::Options options(const fs::path& root) {
    kw::AppHost::Options o;
    o.root = root;
    o.host_version = *kw::SemVer::parse("2.0.0");
    o.pipe_name = "kw-test-pipe";
    return o;
}

struct FakeState {
    bool alive = true;
    int code = 0;
};

class FakeProcess : public kw::Process {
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
    kw::EnvVars env;
    std::shared_ptr<FakeState> state;
};

class FakeLauncher : public kw::ProcessLauncher {
public:
    std::vector<StartRecord> started;
    std::unique_ptr<kw::Process> start(const fs::path& exe, const std::vector<std::string>& /*args*/,
                                       const kw::EnvVars& env, std::string& /*error*/) override {
        auto st = std::make_shared<FakeState>();
        started.push_back({exe, env, st});
        return std::make_unique<FakeProcess>(st);
    }
};

std::string env_value(const kw::EnvVars& env, const std::string& key) {
    for (const auto& [k, v] : env)
        if (k == key) return v;
    return {};
}

bool contains(const std::vector<kw::AppEvent>& ev, const std::string& text) {
    for (const auto& e : ev)
        if (e.message.find(text) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST_CASE("AppHost: Audio-Modul installieren, laden und benutzen") {
    const fs::path root = fresh_dir("kw-apphost-modul");
    const fs::path module_file = KW_TEST_MODULE;
    const std::string module_path = "engine/" + module_file.filename().string();
    const Files files{{module_path, read(module_file)}};
    const std::string manifest = make_manifest("kw.example", "1.0.0", files, module_path, "");
    const fs::path pkg = write_package(root / "kw.example-1.0.0.kwapp", manifest, files);

    auto loader = kw::make_native_module_loader();
    FakeLauncher launcher;
    {
        kw::AppHost host(options(root / "apps"), *loader, launcher);
        const kw::InstalledApp& app = host.install(pkg, kw::sha256_hex(manifest));
        CHECK(app.id == "kw.example");
        CHECK(fs::exists(root / "apps" / "kw.example" / "1.0.0" / kw::kAppManifestName));

        const auto ev = host.start_all(0);
        CHECK(contains(ev, "gestartet"));
        REQUIRE(host.is_running("kw.example"));
        CHECK(host.token_for("kw.example").size() == 64);

        const auto types = host.node_types();
        REQUIRE(types.size() == 1);
        CHECK(types[0].app_id == "kw.example");
        CHECK(types[0].id == "example_gain");
        CHECK(types[0].slot == KW_SLOT_STRIP);
        CHECK(types[0].params_scope == "strip[].example");

        const kw_node_type* t = types[0].type;
        kw_host h{KW_MODULE_ABI, nullptr, nullptr};
        void* node = t->create(&h);
        REQUIRE(node != nullptr);
        CHECK(t->prepare(node, 48000.0, 64, 2) == 0);
        float in0[4] = {1, 2, 3, 4}, in1[4] = {-1, -2, -3, -4}, out0[4] = {}, out1[4] = {};
        const float* ins[2] = {in0, in1};
        float* outs[2] = {out0, out1};
        const float gain = 0.5f;
        const kw_process_ctx ctx{ins, outs, 4, 2, &gain, 0};
        t->process(node, &ctx);
        CHECK(out0[3] == doctest::Approx(2.0));
        CHECK(out1[0] == doctest::Approx(-0.5));
        t->destroy(node);

        host.stop_all();
        CHECK_FALSE(host.is_running("kw.example"));
    }
    kw::AppHost again(options(root / "apps"), *loader, launcher);
    CHECK(again.load_state().empty());
    REQUIRE(again.installed().count("kw.example") == 1);
    again.remove("kw.example", false);
    CHECK_FALSE(fs::exists(root / "apps" / "kw.example"));
    fs::remove_all(root);
}

TEST_CASE("App-Pakete: Manipulationen werden abgelehnt") {
    const fs::path root = fresh_dir("kw-apphost-pruefung");
    const Files files{{"ui/index.js", "export function mount() {}\n"}};
    const std::string manifest = make_manifest("kw.test", "1.0.0", files, "", "");
    const std::string sha = kw::sha256_hex(manifest);
    const fs::path dest = root / "ziel";

    const fs::path good = write_package(root / "gut.kwapp", manifest, files);
    CHECK_THROWS_AS(kw::extract_kwapp(good, dest, std::string(64, '0')), kw::Error);  // Manifest passt nicht zum Katalog

    const fs::path extra = write_zip(root / "extra.kwapp", {{kw::kAppManifestName, manifest}, files[0], {"ui/boese.js", "x"}});
    CHECK_THROWS_WITH_AS(kw::extract_kwapp(extra, dest, sha), doctest::Contains("nicht im Manifest"), kw::Error);

    const fs::path escape = write_zip(root / "escape.kwapp", {{kw::kAppManifestName, manifest}, files[0], {"../boese.js", "x"}});
    CHECK_THROWS_WITH_AS(kw::extract_kwapp(escape, dest, sha), doctest::Contains("unzulässiger Pfad"), kw::Error);

    Files changed = files;
    changed[0].second[0] = 'E';  // gleiche Größe, anderer Inhalt
    const fs::path tampered = write_package(root / "anders.kwapp", manifest, changed);
    CHECK_THROWS_WITH_AS(kw::extract_kwapp(tampered, dest, sha), doctest::Contains("Prüfsumme"), kw::Error);

    const fs::path missing = write_zip(root / "fehlt.kwapp", {{kw::kAppManifestName, manifest}});
    CHECK_THROWS_WITH_AS(kw::extract_kwapp(missing, dest, sha), doctest::Contains("fehlt"), kw::Error);

    CHECK_FALSE(fs::exists(dest));
    CHECK_FALSE(fs::exists(root / "ziel.part"));
    const auto m = kw::extract_kwapp(good, dest, sha);
    CHECK(m.id == "kw.test");
    CHECK(kw::verify_app_files(m, dest).empty());
    std::ofstream(dest / "ui" / "index.js", std::ios::app) << "// verändert\n";
    CHECK(kw::verify_app_files(m, dest).size() == 1);
    fs::remove_all(root);
}

TEST_CASE("AppHost: Dienst wird überwacht und nach zwei Abstürzen ausgeschaltet") {
    const fs::path root = fresh_dir("kw-apphost-dienst");
    const Files files{{"service/dienst.exe", "kein echtes Programm"}};
    const std::string manifest = make_manifest("kw.dienst", "1.0.0", files, "", "service/dienst.exe");
    const fs::path pkg = write_package(root / "dienst.kwapp", manifest, files);
    auto loader = kw::make_native_module_loader();
    FakeLauncher launcher;
    kw::AppHost host(options(root / "apps"), *loader, launcher);
    host.install(pkg, kw::sha256_hex(manifest));
    host.start_all(0);
    REQUIRE(launcher.started.size() == 1);
    const auto& env = launcher.started[0].env;
    CHECK(env_value(env, "KLANGWERK_PIPE") == "kw-test-pipe");
    CHECK(env_value(env, "KLANGWERK_APP_ID") == "kw.dienst");
    CHECK(env_value(env, "KLANGWERK_APP_TOKEN") == host.token_for("kw.dienst"));
    CHECK(host.token_for("kw.dienst").size() == 64);

    launcher.started.back().state->alive = false;
    launcher.started.back().state->code = 3;
    auto ev = host.supervise(10);
    CHECK(contains(ev, "neu gestartet"));
    CHECK(launcher.started.size() == 2);
    CHECK(host.supervise(11).empty());  // läuft wieder

    launcher.started.back().state->alive = false;
    ev = host.supervise(20);
    CHECK(contains(ev, "ausgeschaltet"));
    CHECK_FALSE(host.is_running("kw.dienst"));
    CHECK_FALSE(host.installed().at("kw.dienst").enabled);
    fs::remove_all(root);
}

TEST_CASE("AppHost: Abhängigkeiten und Kompatibilität") {
    const fs::path root = fresh_dir("kw-apphost-regeln");
    const Files files{{"ui/index.js", "x"}};
    auto loader = kw::make_native_module_loader();
    FakeLauncher launcher;
    kw::AppHost host(options(root / "apps"), *loader, launcher);

    const std::string needs = make_manifest("kw.braucht", "1.0.0", files, "", "", ">=2.0.0 <3.0.0", {"kw.fehlt"});
    CHECK_THROWS_WITH_AS(host.install(write_package(root / "a.kwapp", needs, files), kw::sha256_hex(needs)),
                         doctest::Contains("braucht kw.fehlt"), kw::Error);
    const std::string newer = make_manifest("kw.neu", "1.0.0", files, "", "", ">=3.0.0");
    CHECK_THROWS_WITH_AS(host.install(write_package(root / "b.kwapp", newer, files), kw::sha256_hex(newer)),
                         doctest::Contains("braucht KlangWerk"), kw::Error);
    CHECK(host.installed().empty());
    for (const auto& e : fs::directory_iterator(root / "apps"))
        CHECK_MESSAGE(e.path().filename().string().rfind(".install-", 0) != 0, "Reste: " << e.path().string());

    const Files mod{{"engine/m.dll", "x"}};
    const std::string abi2 = make_manifest("kw.abi", "1.0.0", mod, "engine/m.dll", "", ">=2.0.0", {}, 2);
    CHECK(host.incompatibility(kw::AppManifest::parse(abi2)).has_value());
    fs::remove_all(root);
}

TEST_CASE("Echter Prozessstart liefert den Exitcode") {
    auto launcher = kw::make_native_process_launcher();
#ifdef _WIN32
    const char* comspec = std::getenv("ComSpec");
    const fs::path exe = comspec != nullptr ? fs::path(comspec) : fs::path("C:\\Windows\\System32\\cmd.exe");
    const std::vector<std::string> args{"/c", "exit 3"};
#else
    const fs::path exe = "/bin/sh";
    const std::vector<std::string> args{"-c", "exit 3"};
#endif
    std::string err;
    auto p = launcher->start(exe, args, {{"KLANGWERK_TEST", "1"}}, err);
    REQUIRE_MESSAGE(p != nullptr, err);
    for (int i = 0; i < 500 && p->running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(p->exit_code() == 3);
}
