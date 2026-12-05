// kwtool – Entwickler-Werkzeug für KlangWerk (Datenmodell, Signaturen, Versionen, Katalog, Updates).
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

#include "kw/build_info.hpp"
#include "kw/catalog.hpp"
#include "kw/error.hpp"
#include "kw/features.hpp"
#include "kw/minisign.hpp"
#include "kw/model.hpp"
#include "kw/semver.hpp"
#include "kw/sha256.hpp"
#include "kw/update.hpp"
#include "kw/utf8.hpp"

namespace fs = std::filesystem;

namespace {

const char* const usage = R"(kwtool – Werkzeug für KlangWerk

  kwtool version
  kwtool params [Filter] [--model ORDNER]          Parameter mit Standard und Bereich
  kwtool resolve NAME [--model ORDNER]             z. B. "Strip(0).A1" → strip[].route[] [0, 0]
  kwtool features [--profile M|P|S|A] [--model ORDNER]
  kwtool sha256 DATEI
  kwtool verify DATEI SCHLÜSSEL.pub [DATEI.minisig]
  kwtool semver VERSION_A VERSION_B
  kwtool satisfies VERSION BEREICH
  kwtool catalog catalog.json [--sig DATEI] [--pubkey DATEI] [--host VERSION] [--beta]
  kwtool plan-update NEU.json [--installed ALT.json] [--updater VERSION]

Datenmodell: --model, sonst $KLANGWERK_MODEL_DIR, sonst der beim Bauen erzeugte Ordner, sonst ../model neben kwtool.
)";

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw kw::Error("Datei nicht lesbar: " + kw::path_to_utf8(p));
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
            else throw kw::Error("Wert fehlt für " + s);
        } else {
            a.pos.push_back(s);
        }
    }
    return a;
}

fs::path model_dir(const Args& a, const char* argv0) {
    if (auto m = a.get("--model")) return kw::path_from_utf8(*m);
    if (const char* env = std::getenv("KLANGWERK_MODEL_DIR")) return kw::path_from_utf8(env);
    const fs::path built = kw::path_from_utf8(KW_MODEL_DIR);
    if (fs::exists(built / "params.json")) return built;
    return fs::absolute(fs::path(argv0)).parent_path().parent_path() / "model";
}

kw::SemVer semver_arg(const std::string& s) {
    const auto v = kw::SemVer::parse(s);
    if (!v) throw kw::Error("keine SemVer-Version: " + s);
    return *v;
}

std::string show_json(const nlohmann::json& j) { return j.is_null() ? "–" : j.dump(); }

int cmd_params(const Args& a, const char* argv0) {
    const auto reg = kw::Registry::from_file(model_dir(a, argv0) / "params.json");
    const std::string filter = a.pos.empty() ? "" : a.pos[0];
    std::size_t n = 0;
    for (const auto& p : reg.params()) {
        if (!filter.empty() && p.path.find(filter) == std::string::npos) continue;
        std::cout << p.path << "  " << p.type << "  Standard " << show_json(p.def);
        if (p.range) std::cout << "  Bereich " << p.range->first << " … " << p.range->second;
        if (p.hard && p.hard != p.range) std::cout << "  Grenze " << p.hard->first << " … " << p.hard->second;
        if (!p.unit.empty()) std::cout << " " << p.unit;
        if (!p.app.empty()) std::cout << "  [App " << p.app << "]";
        std::cout << "\n";
        ++n;
    }
    std::cout << n << " von " << reg.size() << " Parametern\n";
    return 0;
}

int cmd_resolve(const Args& a, const char* argv0) {
    if (a.pos.empty()) throw kw::Error("NAME fehlt");
    const auto reg = kw::Registry::from_file(model_dir(a, argv0) / "params.json");
    const auto r = reg.resolve(a.pos[0]);
    if (!r) {
        std::cout << "unbekannt: " << a.pos[0] << "\n";
        return 1;
    }
    std::cout << r->param->path << "  Indizes [";
    for (std::size_t i = 0; i < r->index.size(); ++i) std::cout << (i ? ", " : "") << r->index[i];
    std::cout << "]";
    if (r->enum_value) std::cout << "  Enum-Wert " << *r->enum_value;
    std::cout << "  (" << r->param->name << ")\n";
    return 0;
}

int cmd_features(const Args& a, const char* argv0) {
    const auto fs_ = kw::FeatureSet::from_file(model_dir(a, argv0) / "features.json");
    const std::string prof = a.get("--profile").value_or("P");
    const auto on = fs_.profile(prof.empty() ? 'P' : prof[0]);
    for (const auto& f : fs_.all())
        std::cout << (on.count(f.id) ? "[an]  " : "[aus] ") << f.id << "  " << f.name
                  << (f.app.empty() ? "" : "  (App " + f.app + ")") << "\n";
    const auto apps = fs_.required_apps(on);
    std::cout << on.size() << " an; nötige Apps: " << apps.size() << "\n";
    return 0;
}

int cmd_verify(const Args& a) {
    if (a.pos.size() < 2) throw kw::Error("DATEI und SCHLÜSSEL fehlen");
    const fs::path file = kw::path_from_utf8(a.pos[0]);
    const fs::path sigfile = a.pos.size() > 2 ? kw::path_from_utf8(a.pos[2]) : fs::path(file.string() + ".minisig");
    const auto key = kw::MinisignPublicKey::parse(read_file(kw::path_from_utf8(a.pos[1])));
    const auto sig = kw::MinisignSignature::parse(read_file(sigfile));
    if (!key || !sig) throw kw::Error("Schlüssel oder Signatur unlesbar");
    const auto st = kw::minisign_verify_file(*key, *sig, file);
    std::cout << kw::describe(st) << "\n";
    if (st == kw::VerifyStatus::ok) std::cout << "Kommentar: " << sig->trusted_comment << "\n";
    return st == kw::VerifyStatus::ok ? 0 : 1;
}

int cmd_catalog(const Args& a) {
    if (a.pos.empty()) throw kw::Error("catalog.json fehlt");
    const fs::path file = kw::path_from_utf8(a.pos[0]);
    const std::string json = read_file(file);
    kw::Catalog c;
    if (const auto keyfile = a.get("--pubkey")) {
        const auto key = kw::MinisignPublicKey::parse(read_file(kw::path_from_utf8(*keyfile)));
        if (!key) throw kw::Error("Schlüssel unlesbar");
        const fs::path sig = a.get("--sig") ? kw::path_from_utf8(*a.get("--sig")) : fs::path(file.string() + ".minisig");
        c = kw::load_verified_catalog(json, read_file(sig), *key, 0);
        std::cout << "Signatur gültig, Sequenz " << c.sequence << "\n";
    } else {
        c = kw::Catalog::parse(json);
        std::cout << "(Signatur nicht geprüft – --pubkey angeben)\n";
    }
    kw::HostInfo host;
    host.klangwerk = semver_arg(a.get("--host").value_or(kw::build_info().version));
    host.allow_prerelease = a.flags.count("--beta") != 0;
    for (const auto& app : c.apps) {
        const auto* best = kw::best_version(app, host);
        std::cout << app.id << "  " << app.name << "  ";
        if (best) std::cout << best->version.str() << (app.preinstalled ? "  vorinstalliert" : "") << "\n";
        else std::cout << "keine passende Version für " << host.klangwerk.str() << "\n";
    }
    return 0;
}

int cmd_plan_update(const Args& a) {
    if (a.pos.empty()) throw kw::Error("NEU.json fehlt");
    const auto target = kw::ReleaseManifest::parse(read_file(kw::path_from_utf8(a.pos[0])));
    std::optional<kw::ReleaseManifest> installed;
    if (const auto old = a.get("--installed")) installed = kw::ReleaseManifest::parse(read_file(kw::path_from_utf8(*old)));
    const auto updater = semver_arg(a.get("--updater").value_or(kw::build_info().version));
    const auto plan = kw::plan_update(installed ? &*installed : nullptr, target, updater);
    std::cout << (plan.is_delta ? "Delta" : "Vollpaket") << ": " << plan.package.name << " (" << plan.download_bytes
              << " Byte)\n";
    std::cout << "laden " << plan.fetch.size() << ", übernehmen " << plan.reuse.size() << ", entfernen "
              << plan.removed.size() << (plan.driver_changed ? ", Treiber wird aktualisiert" : "") << "\n";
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
        const auto& b = kw::build_info();
        std::cout << "KlangWerk " << b.version << "  Treiber " << b.driver_version << "  Steuerprotokoll "
                  << b.control_protocol << "  Modul-ABI " << b.module_abi << "\n";
        const auto key = kw::MinisignPublicKey::parse(b.release_pubkey);
        std::cout << "Release-Schlüssel: " << (key ? key->key_id_hex() : std::string("keiner eingebaut")) << "\n";
        return 0;
    }
    if (cmd == "params") return cmd_params(a, argv[0]);
    if (cmd == "resolve") return cmd_resolve(a, argv[0]);
    if (cmd == "features") return cmd_features(a, argv[0]);
    if (cmd == "sha256") {
        if (a.pos.empty()) throw kw::Error("DATEI fehlt");
        const auto h = kw::sha256_file_hex(kw::path_from_utf8(a.pos[0]));
        if (!h) throw kw::Error("Datei nicht lesbar");
        std::cout << *h << "  " << a.pos[0] << "\n";
        return 0;
    }
    if (cmd == "verify") return cmd_verify(a);
    if (cmd == "semver") {
        if (a.pos.size() < 2) throw kw::Error("zwei Versionen nötig");
        const int c = kw::compare(semver_arg(a.pos[0]), semver_arg(a.pos[1]));
        std::cout << a.pos[0] << (c < 0 ? " < " : (c > 0 ? " > " : " = ")) << a.pos[1] << "\n";
        return 0;
    }
    if (cmd == "satisfies") {
        if (a.pos.size() < 2) throw kw::Error("VERSION und BEREICH nötig");
        const auto range = kw::SemVerRange::parse(a.pos[1]);
        if (!range) throw kw::Error("Bereich ungültig: " + a.pos[1]);
        const bool ok = range->contains(semver_arg(a.pos[0]));
        std::cout << (ok ? "passt" : "passt nicht") << "\n";
        return ok ? 0 : 1;
    }
    if (cmd == "catalog") return cmd_catalog(a);
    if (cmd == "plan-update") return cmd_plan_update(a);
    std::cerr << "unbekannter Befehl: " << cmd << "\n\n" << usage;
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "FEHLER: " << e.what() << "\n";
        return 1;
    }
}
