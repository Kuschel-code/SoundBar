#pragma once
// Semantic Versioning 2.0.0 (semver.org) mit Versionsbereichen wie in npm.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kw {

struct SemVer {
    std::uint64_t major = 0;
    std::uint64_t minor = 0;
    std::uint64_t patch = 0;
    std::vector<std::string> pre;  // Vorabkennungen, z. B. {"alpha", "1"}
    std::string build;             // Build-Metadaten (zählen beim Vergleich nicht)

    static std::optional<SemVer> parse(std::string_view text);
    std::string str() const;
    bool is_prerelease() const { return !pre.empty(); }
};

// Vergleich nach semver.org §11: < 0, 0, > 0. Build-Metadaten werden ignoriert.
int compare(const SemVer& a, const SemVer& b);
inline bool operator==(const SemVer& a, const SemVer& b) { return compare(a, b) == 0; }
inline bool operator!=(const SemVer& a, const SemVer& b) { return compare(a, b) != 0; }
inline bool operator<(const SemVer& a, const SemVer& b) { return compare(a, b) < 0; }
inline bool operator<=(const SemVer& a, const SemVer& b) { return compare(a, b) <= 0; }
inline bool operator>(const SemVer& a, const SemVer& b) { return compare(a, b) > 0; }
inline bool operator>=(const SemVer& a, const SemVer& b) { return compare(a, b) >= 0; }

// Bereich: Vergleiche mit Leerzeichen = UND, "||" = ODER.
// Erlaubt: >=, >, <=, <, =, eine exakte Version und "*". Beispiel: ">=2.0.0 <3.0.0".
class SemVerRange {
public:
    static std::optional<SemVerRange> parse(std::string_view text);

    // include_prerelease = false: Eine Vorabversion passt nur, wenn ein Vergleich derselben
    // Menge dieselbe major.minor.patch mit Vorabkennung nennt (Regel von npm).
    bool contains(const SemVer& v, bool include_prerelease = false) const;
    const std::string& text() const { return text_; }

private:
    enum class Op { lt, le, gt, ge, eq, any };
    struct Comparator {
        Op op = Op::any;
        SemVer v;
    };
    std::vector<std::vector<Comparator>> sets_;
    std::string text_;
};

}  // namespace kw
