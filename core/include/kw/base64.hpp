#pragma once
// Base64 (RFC 4648, Standardalphabet) für minisign-Schlüssel und -Signaturen.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kw {

std::string base64_encode(const std::uint8_t* data, std::size_t size);
// Leerzeichen am Rand werden ignoriert; falsche Zeichen oder Längen → nullopt.
std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view text);

}  // namespace kw
