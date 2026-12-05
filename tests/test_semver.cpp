#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "kw/semver.hpp"

using kw::SemVer;
using kw::SemVerRange;

namespace {
SemVer v(const char* s) {
    const auto r = SemVer::parse(s);
    REQUIRE_MESSAGE(r.has_value(), s);
    return *r;
}
}  // namespace

TEST_CASE("SemVer: gültige und ungültige Versionen") {
    const SemVer a = v("2.0.0-alpha.1+build.5");
    CHECK(a.major == 2);
    CHECK(a.pre == std::vector<std::string>{"alpha", "1"});
    CHECK(a.build == "build.5");
    CHECK(a.str() == "2.0.0-alpha.1+build.5");
    for (const char* bad : {"2.0", "2.0.0.1", "02.0.0", "2.0.0-", "2.0.0-01", "2.0.0+", "a.b.c", "2.0.0-al pha", ""})
        CHECK_MESSAGE(!SemVer::parse(bad).has_value(), bad);
}

TEST_CASE("SemVer: Rangfolge nach semver.org") {
    const std::vector<const char*> order = {"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                                            "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0",
                                            "2.0.0-alpha.1", "2.0.0", "10.0.0"};
    for (std::size_t i = 0; i + 1 < order.size(); ++i) CHECK_MESSAGE(v(order[i]) < v(order[i + 1]), order[i]);
    CHECK(v("1.0.0+a") == v("1.0.0+b"));
}

TEST_CASE("SemVerRange: Bereiche und Vorabversionen") {
    const auto r = SemVerRange::parse(">=2.0.0 <3.0.0");
    REQUIRE(r.has_value());
    CHECK(r->contains(v("2.0.0")));
    CHECK(r->contains(v("2.9.9")));
    CHECK_FALSE(r->contains(v("3.0.0")));
    CHECK_FALSE(r->contains(v("1.9.9")));
    CHECK_FALSE(r->contains(v("2.1.0-beta.1")));     // npm-Regel
    CHECK(r->contains(v("2.1.0-beta.1"), true));     // für den Host zählt die Nummer
    CHECK_FALSE(r->contains(v("2.0.0-alpha.1"), true));
    const auto pre = SemVerRange::parse(">=2.0.0-alpha.1 <3.0.0");
    REQUIRE(pre.has_value());
    CHECK(pre->contains(v("2.0.0-alpha.2")));
    const auto either = SemVerRange::parse("1.2.3 || >= 2.0.0");
    REQUIRE(either.has_value());
    CHECK(either->contains(v("1.2.3")));
    CHECK(either->contains(v("2.5.0")));
    CHECK_FALSE(either->contains(v("1.2.4")));
    CHECK(SemVerRange::parse("*")->contains(v("9.9.9")));
    CHECK_FALSE(SemVerRange::parse(">=").has_value());
    CHECK_FALSE(SemVerRange::parse("").has_value());
}
