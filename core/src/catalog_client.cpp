#include "kw/catalog_client.hpp"

#include <system_error>
#include <utility>

#include "kw/error.hpp"
#include "kw/sha256.hpp"
#include "kw/utf8.hpp"

namespace kw {
namespace fs = std::filesystem;

std::string catalog_url_for(std::string_view owner_repo) {
    return "https://github.com/" + std::string(owner_repo) + "/releases/download/catalog/catalog.json";
}

CatalogClient::CatalogClient(HttpClient& http, MinisignPublicKey key, std::string catalog_url)
    : http_(http), key_(key), url_(std::move(catalog_url)) {}

Catalog CatalogClient::fetch(std::uint64_t last_sequence) {
    const HttpResponse json = http_.get(url_);
    if (json.status != 200)
        throw Error("Katalog nicht erreichbar (" + (json.status ? "HTTP " + std::to_string(json.status) : json.error) + ")");
    const HttpResponse sig = http_.get(url_ + ".minisig");
    if (sig.status != 200)
        throw Error("Katalog-Signatur nicht erreichbar (" +
                    (sig.status ? "HTTP " + std::to_string(sig.status) : sig.error) + ")");
    return load_verified_catalog(json.body, sig.body, key_, last_sequence);
}

fs::path CatalogClient::download(const CatalogApp& app, const CatalogVersion& version, const fs::path& dir) {
    fs::create_directories(dir);
    const fs::path file = dir / path_from_utf8(app.id + "-" + version.version.str() + ".kwapp");
    std::string err;
    std::error_code ec;
    if (!http_.download(version.url, file, err)) {
        fs::remove(file, ec);
        throw Error("Download von " + app.id + " fehlgeschlagen: " + err);
    }
    const auto size = fs::file_size(file, ec);
    if (ec || size != version.size) {
        fs::remove(file, ec);
        throw Error("Paket von " + app.id + " hat die falsche Größe – verworfen");
    }
    const auto hash = sha256_file_hex(file);
    if (!hash || *hash != version.sha256) {
        fs::remove(file, ec);
        throw Error("Paket von " + app.id + " hat die falsche Prüfsumme – verworfen");
    }
    return file;
}

}  // namespace kw
