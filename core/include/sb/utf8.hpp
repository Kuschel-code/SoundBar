#pragma once
// Paths ↔ UTF-8 (Windows paths with non-ASCII characters in the user name must work).

#include <filesystem>
#include <string>
#include <string_view>

namespace sb {

inline std::filesystem::path path_from_utf8(std::string_view s) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s.begin(), s.end());
#endif
}

inline std::string path_to_utf8(const std::filesystem::path& p) {
#if defined(__cpp_char8_t)
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
#else
    return p.u8string();
#endif
}

}  // namespace sb
