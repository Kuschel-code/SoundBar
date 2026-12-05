#include "kw/update.hpp"

#include <algorithm>
#include <set>

#include <nlohmann/json.hpp>

#include "kw/error.hpp"

namespace kw {
namespace {

const char* const kPlatform = "windows-x64";

std::string str_of(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

SemVer version_of(const nlohmann::json& j, const char* key) {
    const auto v = SemVer::parse(str_of(j, key));
    if (!v) throw Error(std::string("Release-Manifest: Version in \"") + key + "\" ungültig");
    return *v;
}

bool is_hex64(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool safe_path(const std::string& p) {
    if (p.empty() || p.front() == '/' || p.find('\\') != std::string::npos || p.find(':') != std::string::npos)
        return false;
    std::size_t start = 0;
    while (start <= p.size()) {
        std::size_t end = p.find('/', start);
        if (end == std::string::npos) end = p.size();
        const std::string part = p.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

PackageRef package_of(const nlohmann::json& j) {
    PackageRef r;
    r.name = str_of(j, "name");
    r.size = j.value("size", std::uint64_t{0});
    r.sha256 = str_of(j, "sha256");
    if (r.name.empty() || r.name.find('/') != std::string::npos || !is_hex64(r.sha256))
        throw Error("Release-Manifest: Paketangabe ungültig");
    return r;
}

std::vector<std::string> strings_of(const nlohmann::json& j, const char* key) {
    std::vector<std::string> out;
    auto it = j.find(key);
    if (it != j.end() && it->is_array())
        for (const auto& v : *it)
            if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

}  // namespace

ReleaseManifest ReleaseManifest::parse(std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("Release-Manifest ist kein gültiges JSON: ") + e.what());
    }
    if (!doc.is_object() || doc.value("format", 0) != 1) throw Error("Release-Manifest: unbekanntes Format");
    ReleaseManifest m;
    m.product = str_of(doc, "product");
    if (m.product != "KlangWerk") throw Error("Release-Manifest gehört nicht zu KlangWerk");
    m.version = version_of(doc, "version");
    m.channel = str_of(doc, "channel");
    m.platform = str_of(doc, "platform");
    m.min_updater = version_of(doc, "min_updater");
    if (doc.contains("driver") && doc["driver"].is_object()) m.driver_version = str_of(doc["driver"], "version");
    std::set<std::string> seen;
    for (const auto& f : doc.value("files", nlohmann::json::array())) {
        FileEntry e{str_of(f, "path"), f.value("size", std::uint64_t{0}), str_of(f, "sha256")};
        if (!safe_path(e.path)) throw Error("Release-Manifest: unzulässiger Pfad " + e.path);
        if (!is_hex64(e.sha256)) throw Error("Release-Manifest: Prüfsumme ungültig bei " + e.path);
        if (!seen.insert(e.path).second) throw Error("Release-Manifest: Datei doppelt: " + e.path);
        m.files.push_back(std::move(e));
    }
    if (m.files.empty()) throw Error("Release-Manifest: keine Dateien");
    const auto& packages = doc.value("packages", nlohmann::json::object());
    if (!packages.contains("full")) throw Error("Release-Manifest: Vollpaket fehlt");
    m.full = package_of(packages["full"]);
    for (const auto& d : packages.value("delta", nlohmann::json::array())) {
        DeltaRef r;
        static_cast<PackageRef&>(r) = package_of(d);
        r.from = str_of(d, "from");
        r.files = strings_of(d, "files");
        r.removed = strings_of(d, "removed");
        for (const auto& p : r.files)
            if (seen.count(p) == 0) throw Error("Release-Manifest: Delta enthält unbekannte Datei " + p);
        m.deltas.push_back(std::move(r));
    }
    return m;
}

const FileEntry* ReleaseManifest::file(std::string_view path) const {
    for (const auto& f : files)
        if (f.path == path) return &f;
    return nullptr;
}

UpdatePlan plan_update(const ReleaseManifest* installed, const ReleaseManifest& target, const SemVer& updater_version) {
    if (target.platform != kPlatform) throw Error("Update ist für eine andere Plattform: " + target.platform);
    if (updater_version < target.min_updater)
        throw Error("Updater zu alt für " + target.version.str() + " (braucht " + target.min_updater.str() + ")");
    UpdatePlan plan;
    plan.to = target.version;
    if (installed != nullptr) plan.from = installed->version;
    plan.driver_changed = target.driver_version.has_value() &&
                          (installed == nullptr || installed->driver_version != target.driver_version);

    if (installed != nullptr) {
        for (const auto& d : target.deltas) {
            if (d.from != installed->version.str()) continue;
            const std::set<std::string> in_delta(d.files.begin(), d.files.end());
            std::vector<std::string> reuse;
            bool usable = true;
            for (const auto& f : target.files) {
                if (in_delta.count(f.path) != 0) continue;
                const FileEntry* old = installed->file(f.path);
                if (old == nullptr || old->sha256 != f.sha256) {
                    usable = false;  // Delta passt nicht zur installierten Version → Vollpaket
                    break;
                }
                reuse.push_back(f.path);
            }
            if (!usable) break;
            plan.package = d;
            plan.is_delta = true;
            plan.reuse = std::move(reuse);
            plan.fetch = d.files;
            plan.removed = d.removed;
            plan.download_bytes = d.size;
            return plan;
        }
    }
    plan.package = target.full;
    plan.is_delta = false;
    for (const auto& f : target.files) plan.fetch.push_back(f.path);
    if (installed != nullptr) {
        for (const auto& f : installed->files)
            if (target.file(f.path) == nullptr) plan.removed.push_back(f.path);
    }
    plan.download_bytes = target.full.size;
    return plan;
}

std::optional<Channel> parse_channel(std::string_view text) {
    if (text == "stable" || text == "stabil") return Channel::stable;
    if (text == "beta") return Channel::beta;
    if (text == "nightly") return Channel::nightly;
    return std::nullopt;
}

std::vector<ReleaseRef> parse_github_releases(std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("Release-Liste ist kein gültiges JSON: ") + e.what());
    }
    if (!doc.is_array()) throw Error("Release-Liste: Liste erwartet");
    std::vector<ReleaseRef> out;
    for (const auto& r : doc) {
        if (r.value("draft", false)) continue;
        const std::string tag = str_of(r, "tag_name");
        if (tag.size() < 2 || tag[0] != 'v') continue;  // App-Releases (app-…) und Katalog überspringen
        const auto v = SemVer::parse(std::string_view(tag).substr(1));
        if (!v) continue;
        ReleaseRef ref;
        ref.version = *v;
        ref.tag = tag;
        ref.prerelease = r.value("prerelease", false) || v->is_prerelease();
        for (const auto& a : r.value("assets", nlohmann::json::array()))
            ref.assets[str_of(a, "name")] = str_of(a, "browser_download_url");
        out.push_back(std::move(ref));
    }
    return out;
}

std::optional<ReleaseRef> pick_update(const std::vector<ReleaseRef>& releases, Channel channel, const SemVer& current,
                                      const std::string& skipped) {
    std::optional<ReleaseRef> best;
    for (const auto& r : releases) {
        if (!(r.version > current)) continue;
        if (!skipped.empty() && r.version.str() == skipped) continue;
        const bool nightly = r.version.is_prerelease() && r.version.pre.front() == "nightly";
        if (channel == Channel::stable && r.prerelease) continue;
        if (channel == Channel::beta && nightly) continue;
        if (r.assets.count("release-manifest.json") == 0 || r.assets.count("release-manifest.json.minisig") == 0)
            continue;  // ohne signiertes Manifest kein Update (z. B. alte KlangWerk-Version)
        if (!best || r.version > best->version) best = r;
    }
    return best;
}

}  // namespace kw
