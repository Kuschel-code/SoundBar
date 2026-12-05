#pragma once
// Base64 (RFC 4648, standard alphabet) for minisign keys and signatures.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sb {

std::string base64_encode(const std::uint8_t* data, std::size_t size);
// Surrounding whitespace is ignored; wrong characters or lengths → nullopt.
std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view text);

}  // namespace sb
