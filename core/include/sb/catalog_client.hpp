#pragma once
// Catalog client: downloads catalog.json + signature from the GitHub release "catalog", verifies both and
// downloads app packages with size and SHA-256 checks. Network through HttpClient (Windows: WinHTTP).

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "sb/catalog.hpp"
#include "sb/minisign.hpp"
#include "sb/platform.hpp"

namespace sb {

// https://github.com/<owner/repo>/releases/download/catalog/catalog.json
std::string catalog_url_for(std::string_view owner_repo);

class CatalogClient {
public:
    CatalogClient(HttpClient& http, MinisignPublicKey key, std::string catalog_url);

    // Downloads and verifies the catalog (signature, signed sequence, not older than last_sequence).
    Catalog fetch(std::uint64_t last_sequence);

    // Downloads the package of a version to dir/<id>-<version>.sbapp and verifies size and SHA-256.
    // On errors the file is deleted and sb::Error is thrown.
    std::filesystem::path download(const CatalogApp& app, const CatalogVersion& version,
                                   const std::filesystem::path& dir);

private:
    HttpClient& http_;
    MinisignPublicKey key_;
    std::string url_;
};

}  // namespace sb
