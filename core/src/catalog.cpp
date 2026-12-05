#include "kw/catalog.hpp"

#include <algorithm>
#include <functional>
#include <map>

#include <nlohmann/json.hpp>

#include "kw/error.hpp"

namespace kw {
namespace {

std::string str_of(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::vector<std::string> strings_of(const nlohmann::json& j, const char* key) {
    std::vector<std::string> out;
    auto it = j.find(key);
    if (it != j.end() && it->is_array())
        for (const auto& v : *it)
            if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

bool is_hex64(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

}  // namespace

Catalog Catalog::parse(std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("Katalog ist kein gültiges JSON: ") + e.what());
    }
    if (!doc.is_object() || doc.value("format", 0) != 1) throw Error("Katalog: unbekanntes Format");
    Catalog c;
    c.sequence = doc.value("sequence", std::uint64_t{0});
    c.source = str_of(doc, "source");
    c.generated = str_of(doc, "generated");
    for (const auto& a : doc.value("apps", nlohmann::json::array())) {
        CatalogApp app;
        app.id = str_of(a, "id");
        if (app.id.empty()) throw Error("Katalog: App ohne ID");
        app.name = str_of(a, "name");
        app.summary = str_of(a, "summary");
        app.category = str_of(a, "category");
        app.publisher = str_of(a, "publisher");
        app.icon_url = str_of(a, "icon_url");
        app.preinstalled = a.value("preinstalled", false);
        for (const auto& v : a.value("versions", nlohmann::json::array())) {
            CatalogVersion cv;
            const auto ver = SemVer::parse(str_of(v, "version"));
            if (!ver) throw Error("Katalog: ungültige Version bei " + app.id);
            cv.version = *ver;
            cv.prerelease = v.value("prerelease", false) || ver->is_prerelease();
            const auto& req = v.value("requires", nlohmann::json::object());
            cv.requires_klangwerk = str_of(req, "klangwerk");
            cv.module_abi = req.value("module_abi", 0);
            cv.control_protocol = req.value("control_protocol", 0);
            cv.platform = str_of(req, "platform");
            cv.depends = strings_of(v, "depends");
            cv.permissions = strings_of(v, "permissions");
            const auto& pkg = v.value("package", nlohmann::json::object());
            cv.url = str_of(pkg, "url");
            cv.size = pkg.value("size", std::uint64_t{0});
            cv.sha256 = str_of(pkg, "sha256");
            cv.manifest_sha256 = str_of(v, "manifest_sha256");
            cv.changelog = str_of(v, "changelog");
            if (cv.url.rfind("https://", 0) != 0) throw Error("Katalog: Paket-URL muss https sein (" + app.id + ")");
            if (!is_hex64(cv.sha256) || !is_hex64(cv.manifest_sha256))
                throw Error("Katalog: Prüfsumme ungültig bei " + app.id + " " + cv.version.str());
            app.versions.push_back(std::move(cv));
        }
        std::sort(app.versions.begin(), app.versions.end(),
                  [](const CatalogVersion& x, const CatalogVersion& y) { return x.version > y.version; });
        c.apps.push_back(std::move(app));
    }
    return c;
}

const CatalogApp* Catalog::find(std::string_view id) const {
    for (const auto& a : apps)
        if (a.id == id) return &a;
    return nullptr;
}

Compat check_compat(const CatalogVersion& v, const HostInfo& host) {
    if (!v.platform.empty() && v.platform != host.platform) return Compat::platform;
    if (!v.requires_klangwerk.empty()) {
        const auto range = SemVerRange::parse(v.requires_klangwerk);
        // Eine Vorabversion von KlangWerk zählt mit ihrer Nummer (2.1.0-beta.1 erfüllt >=2.0.0).
        if (!range || !range->contains(host.klangwerk, true)) return Compat::klangwerk_version;
    }
    if (v.module_abi != 0 && v.module_abi != host.module_abi) return Compat::module_abi;
    if (v.control_protocol != 0 && v.control_protocol > host.control_protocol) return Compat::control_protocol;
    return Compat::ok;
}

const char* describe(Compat c) {
    switch (c) {
        case Compat::ok: return "passt";
        case Compat::klangwerk_version: return "braucht eine andere KlangWerk-Version";
        case Compat::module_abi: return "Modul-Schnittstelle passt nicht";
        case Compat::control_protocol: return "braucht ein neueres Steuerprotokoll";
        case Compat::platform: return "andere Plattform";
    }
    return "unbekannt";
}

const CatalogVersion* best_version(const CatalogApp& app, const HostInfo& host) {
    for (const auto& v : app.versions) {  // neueste zuerst
        if (v.prerelease && !host.allow_prerelease) continue;
        if (check_compat(v, host) == Compat::ok) return &v;
    }
    return nullptr;
}

std::vector<InstallStep> plan_install(const Catalog& catalog, const std::string& id, const HostInfo& host,
                                      const std::set<std::string>& installed) {
    std::vector<InstallStep> steps;
    std::set<std::string> done;
    std::vector<std::string> path;
    std::function<void(const std::string&, bool)> visit = [&](const std::string& app_id, bool dependency) {
        if (installed.count(app_id) != 0 || done.count(app_id) != 0) return;
        if (std::find(path.begin(), path.end(), app_id) != path.end())
            throw Error("Abhängigkeitskreis bei " + app_id);
        const CatalogApp* app = catalog.find(app_id);
        if (app == nullptr) throw Error("App nicht im Katalog: " + app_id);
        const CatalogVersion* v = best_version(*app, host);
        if (v == nullptr) throw Error("keine passende Version von " + app_id + " für KlangWerk " + host.klangwerk.str());
        path.push_back(app_id);
        for (const auto& d : v->depends) visit(d, true);
        path.pop_back();
        done.insert(app_id);
        steps.push_back(InstallStep{app_id, v, dependency});
    };
    visit(id, false);
    return steps;
}

Catalog load_verified_catalog(std::string_view json, std::string_view minisig, const MinisignPublicKey& key,
                              std::uint64_t last_sequence) {
    const auto sig = MinisignSignature::parse(minisig);
    if (!sig) throw Error("Katalog-Signatur ist unlesbar");
    const VerifyStatus st = minisign_verify(key, *sig, json.data(), json.size(), true);
    if (st != VerifyStatus::ok) throw Error(std::string("Katalog verworfen: ") + describe(st));
    Catalog c = Catalog::parse(json);
    const std::string expect = "sequence=" + std::to_string(c.sequence);
    const std::string& tc = sig->trusted_comment;
    const std::size_t pos = tc.find(expect);
    const bool bound = pos != std::string::npos &&
                       (pos + expect.size() == tc.size() || tc[pos + expect.size()] == ' ' || tc[pos + expect.size()] == '\t');
    if (!bound) throw Error("Katalog verworfen: Sequenz ist nicht signiert");
    if (c.sequence < last_sequence)
        throw Error("Katalog verworfen: Sequenz " + std::to_string(c.sequence) + " ist älter als " +
                    std::to_string(last_sequence));
    return c;
}

}  // namespace kw
