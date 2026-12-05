#include "sb/app_package.hpp"

#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <system_error>

#include <nlohmann/json.hpp>

#include "sb/error.hpp"
#include "sb/sha256.hpp"
#include "sb/utf8.hpp"
#include "miniz.h"

namespace sb {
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

std::optional<std::string> component_file(const nlohmann::json& components, const char* comp, const char* key) {
    auto it = components.find(comp);
    if (it == components.end() || !it->is_object()) return std::nullopt;
    const std::string v = str_of(*it, key);
    if (v.empty()) throw Error(std::string("app manifest: ") + comp + "." + key + " is missing");
    return v;
}

// RAII for the miniz archive
struct Zip {
    mz_zip_archive a;
    bool open = false;
    Zip() { std::memset(&a, 0, sizeof a); }
    ~Zip() {
        if (open) mz_zip_reader_end(&a);
    }
    Zip(const Zip&) = delete;
    Zip& operator=(const Zip&) = delete;
};

std::string read_entry(Zip& zip, mz_uint index) {
    std::size_t size = 0;
    void* p = mz_zip_reader_extract_to_heap(&zip.a, index, &size, 0);
    if (p == nullptr) throw Error("package damaged: entry not readable");
    std::string data(static_cast<const char*>(p), size);
    mz_free(p);
    return data;
}

}  // namespace

bool safe_relative_path(std::string_view p) {
    if (p.empty() || p.front() == '/' || p.find('\\') != std::string_view::npos || p.find(':') != std::string_view::npos)
        return false;
    std::size_t start = 0;
    while (start <= p.size()) {
        std::size_t end = p.find('/', start);
        if (end == std::string_view::npos) end = p.size();
        const std::string_view part = p.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

AppManifest AppManifest::parse(std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json.begin(), json.end());
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string("app manifest is not valid JSON: ") + e.what());
    }
    if (!doc.is_object() || doc.value("format", 0) != 1) throw Error("app manifest: unknown format");
    AppManifest m;
    m.id = str_of(doc, "id");
    m.name = str_of(doc, "name");
    m.publisher = str_of(doc, "publisher");
    m.category = str_of(doc, "category");
    m.summary = str_of(doc, "summary");
    if (m.id.empty() || m.name.empty()) throw Error("app manifest: id or name is missing");
    const auto v = SemVer::parse(str_of(doc, "version"));
    if (!v) throw Error("app manifest: invalid version");
    m.version = *v;
    const auto& req = doc.value("requires", nlohmann::json::object());
    m.requires_soundbar = str_of(req, "soundbar");
    m.module_abi = req.value("module_abi", 0);
    m.control_protocol = req.value("control_protocol", 0);
    m.platform = str_of(req, "platform");
    m.depends = strings_of(doc, "depends");
    m.permissions = strings_of(doc, "permissions");
    m.features = strings_of(doc.value("provides", nlohmann::json::object()), "features");
    const auto& comps = doc.value("components", nlohmann::json::object());
    m.engine_module = component_file(comps, "engine", "module");
    m.service_exe = component_file(comps, "service", "exe");
    m.ui_entry = component_file(comps, "ui", "entry");
    m.lang_dir = component_file(comps, "lang", "dir");
    if (m.lang_dir && !safe_relative_path(*m.lang_dir)) throw Error("app manifest: invalid path " + *m.lang_dir);
    for (const auto& f : doc.value("files", nlohmann::json::array())) {
        FileEntry e{str_of(f, "path"), f.value("size", std::uint64_t{0}), str_of(f, "sha256")};
        if (!safe_relative_path(e.path) || e.path == kAppManifestName)
            throw Error("app manifest: invalid path " + e.path);
        if (e.sha256.size() != 64) throw Error("app manifest: checksum missing for " + e.path);
        m.files.push_back(std::move(e));
    }
    for (const auto* ref : {&m.engine_module, &m.service_exe, &m.ui_entry}) {
        if (!*ref) continue;
        bool listed = false;
        for (const auto& f : m.files) listed = listed || f.path == **ref;
        if (!listed) throw Error("app manifest: component file is missing from the file list: " + **ref);
    }
    if (m.lang_dir) {
        const std::string prefix = *m.lang_dir + "/";
        bool any = false;
        for (const auto& f : m.files) any = any || f.path.rfind(prefix, 0) == 0;
        if (!any) throw Error("app manifest: language folder is empty: " + *m.lang_dir);
    }
    return m;
}

std::vector<std::string> verify_app_files(const AppManifest& manifest, const std::filesystem::path& dir) {
    std::vector<std::string> problems;
    for (const auto& f : manifest.files) {
        const auto p = dir / path_from_utf8(f.path);
        std::error_code ec;
        const auto size = std::filesystem::file_size(p, ec);
        if (ec) {
            problems.push_back("missing: " + f.path);
            continue;
        }
        if (size != f.size) {
            problems.push_back("wrong size: " + f.path);
            continue;
        }
        const auto hash = sha256_file_hex(p);
        if (!hash || *hash != f.sha256) problems.push_back("wrong checksum: " + f.path);
    }
    return problems;
}

AppManifest extract_sbapp(const std::filesystem::path& package, const std::filesystem::path& dest,
                          const std::string& expected_manifest_sha256) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::exists(dest, ec)) throw Error("target folder already exists: " + dest.string());

    std::ifstream in(package, std::ios::binary);
    if (!in) throw Error("package not readable: " + package.string());
    const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    Zip zip;
    if (!mz_zip_reader_init_mem(&zip.a, data.data(), data.size(), 0)) throw Error("package is not a ZIP archive");
    zip.open = true;

    const int midx = mz_zip_reader_locate_file(&zip.a, kAppManifestName, nullptr, 0);
    if (midx < 0) throw Error("package without soundbar-app.json");
    const std::string manifest_text = read_entry(zip, static_cast<mz_uint>(midx));
    if (!expected_manifest_sha256.empty() && sha256_hex(manifest_text) != expected_manifest_sha256)
        throw Error("manifest does not match the catalog (SHA-256)");
    AppManifest m = AppManifest::parse(manifest_text);

    std::map<std::string, const FileEntry*> wanted;
    for (const auto& f : m.files) wanted[f.path] = &f;

    const fs::path tmp = dest.parent_path() / (dest.filename().string() + ".part");
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp);
    try {
        const mz_uint n = mz_zip_reader_get_num_files(&zip.a);
        for (mz_uint i = 0; i < n; ++i) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&zip.a, i, &st)) throw Error("package damaged");
            if (mz_zip_reader_is_file_a_directory(&zip.a, i)) continue;
            const std::string name = st.m_filename;
            if (name == kAppManifestName) continue;
            if (!safe_relative_path(name)) throw Error("invalid path in package: " + name);
            const auto it = wanted.find(name);
            if (it == wanted.end()) throw Error("file not in the manifest: " + name);
            if (it->second == nullptr) throw Error("file twice in the package: " + name);
            if (st.m_uncomp_size != it->second->size) throw Error("wrong size: " + name);
            const std::string content = read_entry(zip, i);
            if (sha256_hex(content) != it->second->sha256) throw Error("wrong checksum: " + name);
            const fs::path out = tmp / path_from_utf8(name);
            fs::create_directories(out.parent_path());
            std::ofstream o(out, std::ios::binary);
            o.write(content.data(), static_cast<std::streamsize>(content.size()));
            if (!o) throw Error("writing failed: " + out.string());
            it->second = nullptr;  // seen
        }
        for (const auto& [path, entry] : wanted)
            if (entry != nullptr) throw Error("file missing from the package: " + path);
        std::ofstream mo(tmp / kAppManifestName, std::ios::binary);
        mo.write(manifest_text.data(), static_cast<std::streamsize>(manifest_text.size()));
        if (!mo) throw Error("manifest could not be written");
        mo.close();
        fs::create_directories(dest.parent_path());
        fs::rename(tmp, dest);
    } catch (...) {
        fs::remove_all(tmp, ec);
        throw;
    }
    return m;
}

}  // namespace sb
