#pragma once
// Prüfung von minisign-Signaturen (Ed25519; "ED" = BLAKE2b-512 der Datei). Kryptografie: Monocypher.
// Format: https://jedisct1.github.io/minisign/ – Gegenstück zum Signieren in der CI.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace kw {

struct MinisignPublicKey {
    std::array<std::uint8_t, 8> key_id{};
    std::array<std::uint8_t, 32> key{};

    // Akzeptiert den Inhalt der .pub-Datei (mit Kommentarzeile) oder nur die Base64-Zeile.
    static std::optional<MinisignPublicKey> parse(std::string_view text);
    std::string key_id_hex() const;  // wie minisign: 16 Hex-Zeichen, groß
};

struct MinisignSignature {
    bool prehashed = true;  // "ED"; false = alte Form "Ed"
    std::array<std::uint8_t, 8> key_id{};
    std::array<std::uint8_t, 64> signature{};
    std::string trusted_comment;  // ohne "trusted comment: "
    std::array<std::uint8_t, 64> global_signature{};

    static std::optional<MinisignSignature> parse(std::string_view text);
};

enum class VerifyStatus { ok, wrong_key, bad_signature, bad_trusted_comment, legacy_not_allowed, unreadable };
const char* describe(VerifyStatus status);

VerifyStatus minisign_verify(const MinisignPublicKey& key, const MinisignSignature& sig, const void* data,
                             std::size_t size, bool require_prehashed = true);
VerifyStatus minisign_verify_file(const MinisignPublicKey& key, const MinisignSignature& sig,
                                  const std::filesystem::path& file, bool require_prehashed = true);

// BLAKE2b-512 (für Tests und Werkzeuge)
std::array<std::uint8_t, 64> blake2b_512(const void* data, std::size_t size);

}  // namespace kw
