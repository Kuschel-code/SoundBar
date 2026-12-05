// sbtool – developer tool for SoundBar (data model, signatures, versions, catalog, updates).
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "sb/build_info.hpp"
#include "sb/catalog.hpp"
#include "sb/error.hpp"
#include "sb/features.hpp"
#include "sb/minisign.hpp"
#include "sb/model.hpp"
#include "sb/semver.hpp"
#include "sb/sha256.hpp"
#include "sb/update.hpp"
#include "sb/utf8.hpp"

namespace fs = std::filesystem;

int engine_command(const std::string& cmd, const std::vector<std::string>& pos, const std::optional<std::string>& port,
                   const std::optional<std::string>& token, const std::optional<std::string>& state_dir);

namespace {

const char* const usage = R"(sbtool – SoundBar tool

  sbtool version
  sbtool params [filter] [--model DIR]             parameters with default and range
  sbtool resolve NAME [--model DIR]                e.g. "Strip(0).A1" → strip[].route[] [0, 0]
  sbtool features [--profile M|P|S|A] [--model DIR]
  sbtool sha256 FILE
  sbtool verify FILE KEY.pub [FILE.minisig]
  sbtool semver VERSION_A VERSION_B
  sbtool satisfies VERSION RANGE
  sbtool catalog catalog.json [--sig FILE] [--pubkey FILE] [--host VERSION] [--beta]
  sbtool plan-update NEW.json [--installed OLD.json] [--updater VERSION]

Running engine (connection from <state dir>/control.json, or --port/--token/--state-dir):
  sbtool status | meters | devices
  sbtool script "Strip(0).Gain = -6; Bus(0).Mute = 0"
  sbtool send '{"op":"get","paths":["strip[*].gain"]}'
  sbtool watch [PATTERN …]                         print change events

Data model: --model, else $SOUNDBAR_MODEL_DIR, else the folder generated at build time, else ../model next to sbtool.
)";

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw sb::Error("file not readable: " + sb::path_to_utf8(p));
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct Args {
    std::vector<std::string> pos;
    std::vector<std::pair<std::string, std::string>> opt;
    std::set<std::string> flags;
    std::optional<std::string> get(const std::string& key) const {
        for (const auto& [k, v] : opt)
            if (k == key) return v;
        return std::nullopt;
    }
};

Args parse_args(int argc, char** argv, const std::set<std::string>& flag_names) {
    Args a;
    for (int i = 2; i < argc; ++i) {
        const std::string s = argv[i];
        if (s.rfind("--", 0) == 0) {
            if (flag_names.count(s) != 0) a.flags.insert(s);
            else if (i + 1 < argc) a.opt.emplace_back(s, argv[++i]);
            else throw sb::Error("value missing for " + s);
        } else {
            a.pos.push_back(s);
        }
    }
    return a;
}

fs::path model_dir(const Args& a, const char* argv0) {
    if (auto m = a.get("--model")) return sb::path_from_utf8(*m);
    if (const char* env = std::getenv("SOUNDBAR_MODEL_DIR")) return sb::path_from_utf8(env);
    const fs::path built = sb::path_from_utf8(SB_MODEL_DIR);
    if (fs::exists(built / "params.json")) return built;
    return fs::absolute(fs::path(argv0)).parent_path().parent_path() / "model";
}

sb::SemVer semver_arg(const std::string& s) {
    const auto v = sb::SemVer::parse(s);
    if (!v) throw sb::Error("not a SemVer version: " + s);
    return *v;
}

std::string show_json(const nlohmann::json& j) { return j.is_null() ? "–" : j.dump(); }

int cmd_params(const Args& a, const char* argv0) {
    const auto reg = sb::Registry::from_file(model_dir(a, argv0) / "params.json");
    const std::string filter = a.pos.empty() ? "" : a.pos[0];
    std::size_t n = 0;
    for (const auto& p : reg.params()) {
        if (!filter.empty() && p.path.find(filter) == std::string::npos) continue;
        std::cout << p.path << "  " << p.type << "  default " << show_json(p.def);
        if (p.range) std::cout << "  range " << p.range->first << " … " << p.range->second;
        if (p.hard && p.hard != p.range) std::cout << "  limit " << p.hard->first << " … " << p.hard->second;
        if (!p.unit.empty()) std::cout << " " << p.unit;
        if (!p.app.empty()) std::cout << "  [app " << p.app << "]";
        std::cout << "\n";
        ++n;
    }
    std::cout << n << " of " << reg.size() << " parameters\n";
    return 0;
}

int cmd_resolve(const Args& a, const char* argv0) {
    if (a.pos.empty()) throw sb::Error("NAME is missing");
    const auto reg = sb::Registry::from_file(model_dir(a, argv0) / "params.json");
    const auto r = reg.resolve(a.pos[0]);
    if (!r) {
        std::cout << "unknown: " << a.pos[0] << "\n";
        return 1;
    }
    std::cout << r->param->path << "  indices [";
    for (std::size_t i = 0; i < r->index.size(); ++i) std::cout << (i ? ", " : "") << r->index[i];
    std::cout << "]";
    if (r->enum_value) std::cout << "  enum value " << *r->enum_value;
    std::cout << "  (" << r->param->name << ")\n";
    return 0;
}

int cmd_features(const Args& a, const char* argv0) {
    const auto fs_ = sb::FeatureSet::from_file(model_dir(a, argv0) / "features.json");
    const std::string prof = a.get("--profile").value_or("P");
    const auto on = fs_.profile(prof.empty() ? 'P' : prof[0]);
    for (const auto& f : fs_.all())
        std::cout << (on.count(f.id) ? "[on]  " : "[off] ") << f.id << "  " << f.name
                  << (f.app.empty() ? "" : "  (app " + f.app + ")") << "\n";
    const auto apps = fs_.required_apps(on);
    std::cout << on.size() << " on; required apps: " << apps.size() << "\n";
    return 0;
}

int cmd_verify(const Args& a) {
    if (a.pos.size() < 2) throw sb::Error("FILE and KEY are missing");
    const fs::path file = sb::path_from_utf8(a.pos[0]);
    const fs::path sigfile = a.pos.size() > 2 ? sb::path_from_utf8(a.pos[2]) : fs::path(file.string() + ".minisig");
    const auto key = sb::MinisignPublicKey::parse(read_file(sb::path_from_utf8(a.pos[1])));
    const auto sig = sb::MinisignSignature::parse(read_file(sigfile));
    if (!key || !sig) throw sb::Error("key or signature unreadable");
    const auto st = sb::minisign_verify_file(*key, *sig, file);
    std::cout << sb::describe(st) << "\n";
    if (st == sb::VerifyStatus::ok) std::cout << "comment: " << sig->trusted_comment << "\n";
    return st == sb::VerifyStatus::ok ? 0 : 1;
}

int cmd_catalog(const Args& a) {
    if (a.pos.empty()) throw sb::Error("catalog.json is missing");
    const fs::path file = sb::path_from_utf8(a.pos[0]);
    const std::string json = read_file(file);
    sb::Catalog c;
    if (const auto keyfile = a.get("--pubkey")) {
        const auto key = sb::MinisignPublicKey::parse(read_file(sb::path_from_utf8(*keyfile)));
        if (!key) throw sb::Error("key unreadable");
        const fs::path sig = a.get("--sig") ? sb::path_from_utf8(*a.get("--sig")) : fs::path(file.string() + ".minisig");
        c = sb::load_verified_catalog(json, read_file(sig), *key, 0);
        std::cout << "signature valid, sequence " << c.sequence << "\n";
    } else {
        c = sb::Catalog::parse(json);
        std::cout << "(signature not verified – pass --pubkey)\n";
    }
    sb::HostInfo host;
    host.soundbar = semver_arg(a.get("--host").value_or(sb::build_info().version));
    host.allow_prerelease = a.flags.count("--beta") != 0;
    for (const auto& app : c.apps) {
        const auto* best = sb::best_version(app, host);
        std::cout << app.id << "  " << app.name << "  ";
        if (best) std::cout << best->version.str() << (app.preinstalled ? "  preinstalled" : "") << "\n";
        else std::cout << "no matching version for " << host.soundbar.str() << "\n";
    }
    return 0;
}

int cmd_plan_update(const Args& a) {
    if (a.pos.empty()) throw sb::Error("NEW.json is missing");
    const auto target = sb::ReleaseManifest::parse(read_file(sb::path_from_utf8(a.pos[0])));
    std::optional<sb::ReleaseManifest> installed;
    if (const auto old = a.get("--installed")) installed = sb::ReleaseManifest::parse(read_file(sb::path_from_utf8(*old)));
    const auto updater = semver_arg(a.get("--updater").value_or(sb::build_info().version));
    const auto plan = sb::plan_update(installed ? &*installed : nullptr, target, updater);
    std::cout << (plan.is_delta ? "delta" : "full package") << ": " << plan.package.name << " (" << plan.download_bytes
              << " bytes)\n";
    std::cout << "download " << plan.fetch.size() << ", reuse " << plan.reuse.size() << ", remove "
              << plan.removed.size() << (plan.driver_changed ? ", driver will be updated" : "") << "\n";
    return 0;
}

int run(int argc, char** argv) {
    if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") {
        std::cout << usage;
        return argc < 2 ? 1 : 0;
    }
    const std::string cmd = argv[1];
    const Args a = parse_args(argc, argv, {"--beta"});
    if (cmd == "version") {
        const auto& b = sb::build_info();
        std::cout << "SoundBar " << b.version << "  driver " << b.driver_version << "  control protocol "
                  << b.control_protocol << "  module ABI " << b.module_abi << "\n";
        const auto key = sb::MinisignPublicKey::parse(b.release_pubkey);
        std::cout << "release key: " << (key ? key->key_id_hex() : std::string("none built in")) << "\n";
        return 0;
    }
    if (cmd == "params") return cmd_params(a, argv[0]);
    if (cmd == "resolve") return cmd_resolve(a, argv[0]);
    if (cmd == "features") return cmd_features(a, argv[0]);
    if (cmd == "sha256") {
        if (a.pos.empty()) throw sb::Error("FILE is missing");
        const auto h = sb::sha256_file_hex(sb::path_from_utf8(a.pos[0]));
        if (!h) throw sb::Error("file not readable");
        std::cout << *h << "  " << a.pos[0] << "\n";
        return 0;
    }
    if (cmd == "verify") return cmd_verify(a);
    if (cmd == "semver") {
        if (a.pos.size() < 2) throw sb::Error("two versions needed");
        const int c = sb::compare(semver_arg(a.pos[0]), semver_arg(a.pos[1]));
        std::cout << a.pos[0] << (c < 0 ? " < " : (c > 0 ? " > " : " = ")) << a.pos[1] << "\n";
        return 0;
    }
    if (cmd == "satisfies") {
        if (a.pos.size() < 2) throw sb::Error("VERSION and RANGE needed");
        const auto range = sb::SemVerRange::parse(a.pos[1]);
        if (!range) throw sb::Error("invalid range: " + a.pos[1]);
        const bool ok = range->contains(semver_arg(a.pos[0]));
        std::cout << (ok ? "satisfied" : "not satisfied") << "\n";
        return ok ? 0 : 1;
    }
    if (cmd == "catalog") return cmd_catalog(a);
    if (cmd == "plan-update") return cmd_plan_update(a);
    if (cmd == "status" || cmd == "meters" || cmd == "devices" || cmd == "script" || cmd == "send" || cmd == "watch")
        return engine_command(cmd, a.pos, a.get("--port"), a.get("--token"), a.get("--state-dir"));
    std::cerr << "unknown command: " << cmd << "\n\n" << usage;
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 1;
    }
}
