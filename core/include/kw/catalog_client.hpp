#pragma once
// Katalog-Client: lädt catalog.json + Signatur vom GitHub-Release "catalog", prüft beides und lädt
// App-Pakete mit Größen- und SHA-256-Prüfung. Netzwerk über HttpClient (Windows: WinHTTP).

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "kw/catalog.hpp"
#include "kw/minisign.hpp"
#include "kw/platform.hpp"

namespace kw {

// https://github.com/<owner/repo>/releases/download/catalog/catalog.json
std::string catalog_url_for(std::string_view owner_repo);

class CatalogClient {
public:
    CatalogClient(HttpClient& http, MinisignPublicKey key, std::string catalog_url);

    // Lädt und prüft den Katalog (Signatur, signierte Sequenz, nicht älter als last_sequence).
    Catalog fetch(std::uint64_t last_sequence);

    // Lädt das Paket einer Version nach dir/<id>-<version>.kwapp und prüft Größe und SHA-256.
    // Bei Fehlern wird die Datei gelöscht und kw::Error geworfen.
    std::filesystem::path download(const CatalogApp& app, const CatalogVersion& version,
                                   const std::filesystem::path& dir);

private:
    HttpClient& http_;
    MinisignPublicKey key_;
    std::string url_;
};

}  // namespace kw
