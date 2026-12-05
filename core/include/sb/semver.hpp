#pragma once
// Semantic Versioning 2.0.0 (semver.org) with version ranges as in npm.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sb {

struct SemVer {
    std::uint64_t major = 0;
    std::uint64_t minor = 0;
    std::uint64_t patch = 0;
    std::vector<std::string> pre;  // pre-release identifiers, e.g. {"alpha", "1"}
    std::string build;             // build metadata (ignored when comparing)

    static std::optional<SemVer> parse(std::string_view text);
    std::string str() const;
    bool is_prerelease() const { return !pre.empty(); }
};

// Comparison per semver.org §11: < 0, 0, > 0. Build metadata is ignored.
int compare(const SemVer& a, const SemVer& b);
inline bool operator==(const SemVer& a, const SemVer& b) { return compare(a, b) == 0; }
inline bool operator!=(const SemVer& a, const SemVer& b) { return compare(a, b) != 0; }
inline bool operator<(const SemVer& a, const SemVer& b) { return compare(a, b) < 0; }
inline bool operator<=(const SemVer& a, const SemVer& b) { return compare(a, b) <= 0; }
inline bool operator>(const SemVer& a, const SemVer& b) { return compare(a, b) > 0; }
inline bool operator>=(const SemVer& a, const SemVer& b) { return compare(a, b) >= 0; }

// Range: comparators separated by spaces = AND, "||" = OR.
// Allowed: >=, >, <=, <, =, an exact version and "*". Example: ">=2.0.0 <3.0.0".
class SemVerRange {
public:
    static std::optional<SemVerRange> parse(std::string_view text);

    // include_prerelease = false: a pre-release only matches if a comparator of the same
    // set names the same major.minor.patch with a pre-release tag (npm's rule).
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

}  // namespace sb
