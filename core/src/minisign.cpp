#include "kw/minisign.hpp"

#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "kw/base64.hpp"

extern "C" {
#include "monocypher-ed25519.h"
#include "monocypher.h"
}

namespace kw {
namespace {

std::vector<std::string_view> lines_of(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) out.push_back(line);
        if (end == text.size()) break;
        start = end + 1;
    }
    return out;
}

bool starts_with(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

const std::uint8_t empty_byte = 0;

const std::uint8_t* bytes(const void* data, std::size_t size) {
    return size == 0 ? &empty_byte : static_cast<const std::uint8_t*>(data);
}

VerifyStatus check_global(const MinisignPublicKey& key, const MinisignSignature& sig) {
    std::vector<std::uint8_t> g(sig.signature.begin(), sig.signature.end());
    g.insert(g.end(), sig.trusted_comment.begin(), sig.trusted_comment.end());
    if (crypto_ed25519_check(sig.global_signature.data(), key.key.data(), g.data(), g.size()) != 0)
        return VerifyStatus::bad_trusted_comment;
    return VerifyStatus::ok;
}

}  // namespace

std::optional<MinisignPublicKey> MinisignPublicKey::parse(std::string_view text) {
    for (std::string_view line : lines_of(text)) {
        if (starts_with(line, "untrusted comment:")) continue;
        const auto raw = base64_decode(line);
        if (!raw || raw->size() != 42 || (*raw)[0] != 'E' || (*raw)[1] != 'd') return std::nullopt;
        MinisignPublicKey k;
        std::memcpy(k.key_id.data(), raw->data() + 2, 8);
        std::memcpy(k.key.data(), raw->data() + 10, 32);
        return k;
    }
    return std::nullopt;
}

std::string MinisignPublicKey::key_id_hex() const {
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    for (int i = 7; i >= 0; --i) {  // Little-Endian-Zahl, wie minisign sie anzeigt
        out += digits[key_id[static_cast<std::size_t>(i)] >> 4];
        out += digits[key_id[static_cast<std::size_t>(i)] & 0x0f];
    }
    return out;
}

std::optional<MinisignSignature> MinisignSignature::parse(std::string_view text) {
    const auto lines = lines_of(text);
    if (lines.size() < 4) return std::nullopt;
    if (!starts_with(lines[0], "untrusted comment:")) return std::nullopt;
    if (!starts_with(lines[2], "trusted comment: ")) return std::nullopt;
    const auto raw = base64_decode(lines[1]);
    const auto global = base64_decode(lines[3]);
    if (!raw || raw->size() != 74 || !global || global->size() != 64) return std::nullopt;
    MinisignSignature s;
    if ((*raw)[0] == 'E' && (*raw)[1] == 'D') s.prehashed = true;
    else if ((*raw)[0] == 'E' && (*raw)[1] == 'd') s.prehashed = false;
    else return std::nullopt;
    std::memcpy(s.key_id.data(), raw->data() + 2, 8);
    std::memcpy(s.signature.data(), raw->data() + 10, 64);
    std::memcpy(s.global_signature.data(), global->data(), 64);
    s.trusted_comment = std::string(lines[2].substr(std::string_view("trusted comment: ").size()));
    return s;
}

const char* describe(VerifyStatus status) {
    switch (status) {
        case VerifyStatus::ok: return "Signatur gültig";
        case VerifyStatus::wrong_key: return "Signatur stammt von einem anderen Schlüssel";
        case VerifyStatus::bad_signature: return "Signatur ungültig – Datei verändert oder beschädigt";
        case VerifyStatus::bad_trusted_comment: return "vertrauenswürdiger Kommentar wurde verändert";
        case VerifyStatus::legacy_not_allowed: return "alte Signaturform ohne Vorab-Hash nicht erlaubt";
        case VerifyStatus::unreadable: return "Datei nicht lesbar";
    }
    return "unbekannt";
}

std::array<std::uint8_t, 64> blake2b_512(const void* data, std::size_t size) {
    std::array<std::uint8_t, 64> h{};
    crypto_blake2b(h.data(), h.size(), bytes(data, size), size);
    return h;
}

VerifyStatus minisign_verify(const MinisignPublicKey& key, const MinisignSignature& sig, const void* data,
                             std::size_t size, bool require_prehashed) {
    if (sig.key_id != key.key_id) return VerifyStatus::wrong_key;
    if (!sig.prehashed && require_prehashed) return VerifyStatus::legacy_not_allowed;
    int rc;
    if (sig.prehashed) {
        const auto h = blake2b_512(data, size);
        rc = crypto_ed25519_check(sig.signature.data(), key.key.data(), h.data(), h.size());
    } else {
        rc = crypto_ed25519_check(sig.signature.data(), key.key.data(), bytes(data, size), size);
    }
    if (rc != 0) return VerifyStatus::bad_signature;
    return check_global(key, sig);
}

VerifyStatus minisign_verify_file(const MinisignPublicKey& key, const MinisignSignature& sig,
                                  const std::filesystem::path& file, bool require_prehashed) {
    if (sig.key_id != key.key_id) return VerifyStatus::wrong_key;
    if (!sig.prehashed && require_prehashed) return VerifyStatus::legacy_not_allowed;
    std::ifstream in(file, std::ios::binary);
    if (!in) return VerifyStatus::unreadable;
    if (!sig.prehashed) {
        std::vector<char> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return minisign_verify(key, sig, all.data(), all.size(), false);
    }
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, 64);
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize n = in.gcount();
        if (n > 0)
            crypto_blake2b_update(&ctx, reinterpret_cast<const std::uint8_t*>(buf.data()), static_cast<std::size_t>(n));
    }
    if (in.bad()) return VerifyStatus::unreadable;
    std::array<std::uint8_t, 64> h{};
    crypto_blake2b_final(&ctx, h.data());
    if (crypto_ed25519_check(sig.signature.data(), key.key.data(), h.data(), h.size()) != 0)
        return VerifyStatus::bad_signature;
    return check_global(key, sig);
}

}  // namespace kw
