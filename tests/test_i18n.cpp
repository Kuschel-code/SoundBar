#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sb/error.hpp"
#include "sb/i18n.hpp"

namespace fs = std::filesystem;
using sb::PluralRule;

namespace {
const fs::path i18n_dir = SB_I18N_DIR;

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }

const char* const base_json = R"({"format": 1, "language": "en", "strings": {
  "ui.hello": "Hello {name}",
  "ui.only_en": "English only",
  "ui.count": {"one": "{n} app", "other": "{n} apps"}}})";
}  // namespace

TEST_CASE("Plural categories per rule family") {
    using sb::plural_category;
    CHECK(std::string(plural_category(PluralRule::other, 1)) == "other");
    CHECK(std::string(plural_category(PluralRule::one, 1)) == "one");
    CHECK(std::string(plural_category(PluralRule::one, 0)) == "other");
    CHECK(std::string(plural_category(PluralRule::zero_one, 0)) == "one");
    CHECK(std::string(plural_category(PluralRule::zero_one, 2)) == "other");
    CHECK(std::string(plural_category(PluralRule::filipino, 3)) == "one");
    CHECK(std::string(plural_category(PluralRule::filipino, 4)) == "other");
    CHECK(std::string(plural_category(PluralRule::filipino, 10)) == "one");
    struct Case {
        std::uint64_t n;
        const char* want;
    };
    const Case slavic[] = {{1, "one"}, {2, "few"}, {5, "many"}, {11, "many"}, {21, "one"}, {22, "few"}, {112, "many"}};
    for (const auto& c : slavic) CHECK_MESSAGE(std::string(plural_category(PluralRule::east_slavic, c.n)) == c.want, c.n);
    const Case polish[] = {{1, "one"}, {2, "few"}, {5, "many"}, {12, "many"}, {21, "many"}, {22, "few"}};
    for (const auto& c : polish) CHECK_MESSAGE(std::string(plural_category(PluralRule::polish, c.n)) == c.want, c.n);
    const Case arabic[] = {{0, "zero"}, {1, "one"}, {2, "two"}, {3, "few"}, {11, "many"}, {100, "other"}, {103, "few"}};
    for (const auto& c : arabic) CHECK_MESSAGE(std::string(plural_category(PluralRule::arabic, c.n)) == c.want, c.n);
    CHECK(sb::parse_plural_rule("east_slavic") == PluralRule::east_slavic);
    CHECK_FALSE(sb::parse_plural_rule("klingon").has_value());
}

TEST_CASE("Placeholders") {
    CHECK(sb::format_text("{n} apps for {profile}", {{"n", "3"}, {"profile", "Studio"}}) == "3 apps for Studio");
    CHECK(sb::format_text("{unknown} and {", {}) == "{unknown} and {");
}

TEST_CASE("A bad language entry leaves valid translations available") {
    auto t = sb::Translations::from_base_json(base_json);
    const auto dir = fs::temp_directory_path() / "sb-language-mixed-index";
    fs::create_directories(dir);
    write(dir / "languages.json", R"({"format":1,"languages":[7,{"code":"it","plural":"one"},{"code":"de","plural":"one"}]})");
    write(dir / "it.json", R"({"format":1,"language":"en","strings":{"ui.hello":"Wrong"}})");
    write(dir / "de.json", R"({"format":1,"language":"de","strings":{"ui.hello":"Hallo"}})");
    CHECK(t.load_language_dir(dir).size() == 2);
    CHECK(t.select("de-DE") == "de");
    CHECK(t.text("ui.hello") == "Hallo");
    CHECK(t.select("it") == "en");
    fs::remove_all(dir);
}

TEST_CASE("Translations: fallback chain and plurals") {
    auto t = sb::Translations::from_base_json(base_json);
    t.add_language({"de", "German", "Deutsch", false, PluralRule::one});
    t.add_language({"pt-BR", "Portuguese (Brazil)", "Português (Brasil)", false, PluralRule::zero_one});
    t.add_language({"zh-Hant", "Chinese (Traditional)", "繁體中文", false, PluralRule::other});
    t.add_language({"ar", "Arabic", "العربية", true, PluralRule::arabic});
    t.add_catalog(R"({"format": 1, "language": "de", "strings": {"ui.hello": "Hallo {name}",
        "ui.count": {"one": "{n} App", "other": "{n} Apps"}}})");
    t.add_catalog(R"({"format": 1, "language": "pt-BR", "strings": {"ui.count": {"one": "{n} app", "other": "{n} apps"}}})");
    t.add_catalog(R"({"format": 1, "language": "zh-Hant", "strings": {"ui.hello": "你好 {name}"}})");
    t.add_catalog(R"({"format": 1, "language": "ar", "strings": {"ui.count": {"zero": "لا تطبيقات", "one": "تطبيق واحد",
        "two": "تطبيقان", "few": "{n} تطبيقات", "many": "{n} تطبيقًا", "other": "{n} تطبيق"}}})");

    CHECK(t.select("de-AT") == "de");
    CHECK(t.fallback_chain() == std::vector<std::string>{"de", "en"});
    CHECK(t.text("ui.hello", {{"name", "Kai"}}) == "Hallo Kai");
    CHECK(t.text("ui.only_en") == "English only");
    CHECK(t.text("ui.not.there") == "ui.not.there");
    CHECK(t.plural("ui.count", 1) == "1 App");
    CHECK(t.plural("ui.count", 0) == "0 Apps");

    CHECK(t.select("pt") == "pt-BR");
    CHECK(t.select("pt_PT") == "pt-BR");
    CHECK(t.plural("ui.count", 0) == "0 app");  // zero_one: 0 takes the singular

    CHECK(t.select("zh-TW") == "zh-Hant");
    CHECK(t.text("ui.hello", {{"name", "Kai"}}) == "你好 Kai");
    CHECK(t.plural("ui.count", 2) == "2 apps");  // not translated → English with the English rule

    CHECK(t.select("ar-EG") == "ar");
    CHECK(t.current().rtl);
    CHECK(t.plural("ui.count", 2) == "تطبيقان");
    CHECK(t.plural("ui.count", 5) == "5 تطبيقات");

    CHECK(t.select("xx") == "en");
    CHECK(t.select("") == "en");
    CHECK_THROWS_AS(t.add_catalog(R"({"format": 1, "language": "ko", "strings": {}})"), sb::Error);
    CHECK_THROWS_AS(t.add_catalog(R"({"format": 1, "language": "de", "strings": {"ui.count": {"one": "x"}}})"), sb::Error);
}

TEST_CASE("Translations: real language pack files") {
    auto t = sb::Translations::from_base_file(i18n_dir / "en.json");
    const fs::path dir = fs::temp_directory_path() / "sb-test-lang";
    fs::remove_all(dir);
    fs::create_directories(dir);
    write(dir / "languages.json", R"({"format": 1, "languages": [
        {"code": "de", "name": "German", "native": "Deutsch", "direction": "ltr", "plural": "one"},
        {"code": "ru", "name": "Russian", "native": "Русский", "direction": "ltr", "plural": "east_slavic"},
        {"code": "ja", "name": "Japanese", "native": "日本語", "direction": "ltr", "plural": "other"},
        {"code": "../evil", "name": "Evil", "native": "Evil", "direction": "ltr", "plural": "one"}]})");
    write(dir / "de.json", read(i18n_dir / "de.json"));
    write(dir / "ru.json", read(i18n_dir / "ru.json"));
    write(dir / "ja.json", "{ broken");

    const auto problems = t.load_language_dir(dir);
    CHECK(problems.size() == 2);  // broken ja.json and the invalid code
    REQUIRE(t.languages().size() == 3);
    CHECK(t.languages()[0].code == "en");

    CHECK(t.select("de") == "de");
    CHECK(t.text("app.sb.language-pack") == "Sprachpaket");
    CHECK(t.text("param.strip[].gain") == "Fader");

    CHECK(t.select("ru-RU") == "ru");
    CHECK(t.plural("ui.apps.updates_count", 1).find("1 ") == 0);
    CHECK(t.plural("ui.apps.updates_count", 3) != t.plural("ui.apps.updates_count", 5));
    CHECK(t.select("ja") == "en");  // ja could not be loaded
    CHECK(t.plural("ui.apps.updates_count", 1) == "1 update");
    fs::remove_all(dir);
}
