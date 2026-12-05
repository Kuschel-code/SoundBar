#pragma once
// SHA-256 (FIPS 180-4), eigener Code ohne Abhängigkeiten.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace kw {

using Sha256Digest = std::array<std::uint8_t, 32>;

class Sha256 {
public:
    Sha256();
    void update(const void* data, std::size_t size);
    void update(std::string_view s) { update(s.data(), s.size()); }
    Sha256Digest finish();  // setzt danach zurück

    static Sha256Digest of(const void* data, std::size_t size);
    static Sha256Digest of(std::string_view s) { return of(s.data(), s.size()); }

private:
    void block(const std::uint8_t* p);
    std::array<std::uint32_t, 8> h_;
    std::array<std::uint8_t, 64> buf_;
    std::size_t buf_len_ = 0;
    std::uint64_t total_ = 0;
};

std::string to_hex(const std::uint8_t* data, std::size_t size);
inline std::string to_hex(const Sha256Digest& d) { return to_hex(d.data(), d.size()); }

// SHA-256 als Hex (klein); nullopt, wenn die Datei nicht lesbar ist.
std::optional<std::string> sha256_file_hex(const std::filesystem::path& path);
inline std::string sha256_hex(std::string_view s) { return to_hex(Sha256::of(s)); }

}  // namespace kw
