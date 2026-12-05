#include "sb/semver.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>

namespace sb {
namespace {

bool is_digits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool is_ident(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
    });
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        std::size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) {
            out.push_back(s.substr(start));
            return out;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
}

std::optional<std::uint64_t> parse_number(std::string_view s) {
    if (!is_digits(s) || (s.size() > 1 && s[0] == '0')) return std::nullopt;
    std::uint64_t value = 0;
    auto res = std::from_chars(s.data(), s.data() + s.size(), value);
    if (res.ec != std::errc() || res.ptr != s.data() + s.size()) return std::nullopt;
    return value;
}

int compare_ident(const std::string& a, const std::string& b) {
    const bool da = is_digits(a);
    const bool db = is_digits(b);
    if (da && db) {  // without leading zeros: length first, then characters
        if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
        const int c = a.compare(b);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (da) return -1;  // numbers are lower than text
    if (db) return 1;
    const int c = a.compare(b);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

bool is_space(char c) { return c == ' ' || c == '\t'; }

}  // namespace

std::optional<SemVer> SemVer::parse(std::string_view text) {
    SemVer v;
    std::string_view s = text;
    const std::size_t plus = s.find('+');
    if (plus != std::string_view::npos) {
        const std::string_view build = s.substr(plus + 1);
        for (std::string_view part : split(build, '.'))
            if (!is_ident(part)) return std::nullopt;
        v.build = std::string(build);
        s = s.substr(0, plus);
    }
    const std::size_t dash = s.find('-');
    if (dash != std::string_view::npos) {
        for (std::string_view part : split(s.substr(dash + 1), '.')) {
            if (!is_ident(part)) return std::nullopt;
            if (is_digits(part) && part.size() > 1 && part[0] == '0') return std::nullopt;
            v.pre.emplace_back(part);
        }
        s = s.substr(0, dash);
    }
    const auto core = split(s, '.');
    if (core.size() != 3) return std::nullopt;
    const auto a = parse_number(core[0]);
    const auto b = parse_number(core[1]);
    const auto c = parse_number(core[2]);
    if (!a || !b || !c) return std::nullopt;
    v.major = *a;
    v.minor = *b;
    v.patch = *c;
    return v;
}

std::string SemVer::str() const {
    std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    for (std::size_t i = 0; i < pre.size(); ++i) {
        s += i == 0 ? '-' : '.';
        s += pre[i];
    }
    if (!build.empty()) {
        s += '+';
        s += build;
    }
    return s;
}

int compare(const SemVer& a, const SemVer& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.pre.empty() && b.pre.empty()) return 0;
    if (a.pre.empty()) return 1;  // release > pre-release
    if (b.pre.empty()) return -1;
    const std::size_t n = std::min(a.pre.size(), b.pre.size());
    for (std::size_t i = 0; i < n; ++i) {
        const int c = compare_ident(a.pre[i], b.pre[i]);
        if (c != 0) return c;
    }
    if (a.pre.size() == b.pre.size()) return 0;
    return a.pre.size() < b.pre.size() ? -1 : 1;
}

std::optional<SemVerRange> SemVerRange::parse(std::string_view text) {
    SemVerRange range;
    range.text_ = std::string(text);
    std::size_t start = 0;
    while (true) {
        const std::size_t bar = text.find("||", start);
        const std::string_view part =
            bar == std::string_view::npos ? text.substr(start) : text.substr(start, bar - start);

        std::vector<std::string_view> tokens;
        std::size_t i = 0;
        while (i < part.size()) {
            while (i < part.size() && is_space(part[i])) ++i;
            if (i >= part.size()) break;
            std::size_t j = i;
            while (j < part.size() && !is_space(part[j])) ++j;
            tokens.push_back(part.substr(i, j - i));
            i = j;
        }

        std::vector<Comparator> set;
        for (std::size_t t = 0; t < tokens.size(); ++t) {
            std::string_view tok = tokens[t];
            Comparator c;
            if (tok == "*" || tok == "x" || tok == "X") {
                c.op = Op::any;
                set.push_back(c);
                continue;
            }
            std::size_t skip = 0;
            c.op = Op::eq;
            if (tok.substr(0, 2) == ">=") { c.op = Op::ge; skip = 2; }
            else if (tok.substr(0, 2) == "<=") { c.op = Op::le; skip = 2; }
            else if (tok.substr(0, 1) == ">") { c.op = Op::gt; skip = 1; }
            else if (tok.substr(0, 1) == "<") { c.op = Op::lt; skip = 1; }
            else if (tok.substr(0, 1) == "=") { c.op = Op::eq; skip = 1; }
            std::string_view version = tok.substr(skip);
            if (version.empty()) {  // ">= 2.0.0": version in the next word
                if (t + 1 >= tokens.size()) return std::nullopt;
                version = tokens[++t];
            }
            if (!version.empty() && (version[0] == 'v' || version[0] == 'V')) version.remove_prefix(1);
            const auto v = SemVer::parse(version);
            if (!v) return std::nullopt;
            c.v = *v;
            set.push_back(c);
        }
        if (set.empty()) return std::nullopt;
        range.sets_.push_back(std::move(set));
        if (bar == std::string_view::npos) break;
        start = bar + 2;
    }
    return range;
}

bool SemVerRange::contains(const SemVer& v, bool include_prerelease) const {
    for (const auto& set : sets_) {
        bool ok = true;
        for (const auto& c : set) {
            if (c.op == Op::any) continue;
            const int cmp = compare(v, c.v);
            switch (c.op) {
                case Op::lt: ok = cmp < 0; break;
                case Op::le: ok = cmp <= 0; break;
                case Op::gt: ok = cmp > 0; break;
                case Op::ge: ok = cmp >= 0; break;
                case Op::eq: ok = cmp == 0; break;
                case Op::any: break;
            }
            if (!ok) break;
        }
        if (!ok) continue;
        if (v.is_prerelease() && !include_prerelease) {
            bool allowed = false;
            for (const auto& c : set) {
                if (c.op != Op::any && c.v.is_prerelease() && c.v.major == v.major && c.v.minor == v.minor &&
                    c.v.patch == v.patch)
                    allowed = true;
            }
            if (!allowed) continue;
        }
        return true;
    }
    return false;
}

}  // namespace sb
