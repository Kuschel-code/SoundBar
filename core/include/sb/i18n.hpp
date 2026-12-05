#pragma once
// Interface translations (docs/i18n.md). SoundBar ships the English base strings (i18n/en.json, installed
// as lang/en.json); every other language comes from apps with a lang component, normally the language
// pack sb.language-pack. Missing strings fall back along the chain, e.g. pt-PT → pt-BR → en.

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace sb {

// CLDR plural rule families for integer counts (same names as i18n/languages.toml).
enum class PluralRule { other, one, zero_one, filipino, east_slavic, polish, arabic };

std::optional<PluralRule> parse_plural_rule(std::string_view name);
// Plural category for n: "zero", "one", "two", "few", "many" or "other".
const char* plural_category(PluralRule rule, std::uint64_t n);
// Replaces {name} with args["name"]; unknown placeholders stay as they are.
std::string format_text(std::string_view text, const std::map<std::string, std::string>& args);

struct LanguageInfo {
    std::string code;     // BCP 47, e.g. "pt-BR"
    std::string name;     // English name
    std::string native;   // name in the language itself
    bool rtl = false;
    PluralRule plural = PluralRule::one;
};

class Translations {
public:
    // English base catalog ({"format": 1, "language": "en", "strings": {...}}). Throws sb::Error.
    static Translations from_base_json(std::string_view en_json);
    static Translations from_base_file(const std::filesystem::path& en_json);

    // Adds one translation file. Its language must be registered (languages.json or add_language). Throws sb::Error.
    void add_catalog(std::string_view json);
    void add_language(LanguageInfo info);
    // Reads <dir>/languages.json and every <code>.json listed there. Returns problems (empty = all fine);
    // broken files are skipped, the rest stays usable.
    std::vector<std::string> load_language_dir(const std::filesystem::path& dir);

    // Available languages (English first, then in the order they were added).
    const std::vector<LanguageInfo>& languages() const { return languages_; }

    // Chooses the language; returns the code that is actually used ("en" if nothing matches).
    // Matching ignores case and also tries parents and siblings: "de-AT" → de, "zh-TW" → zh-Hant, "pt" → pt-BR.
    std::string select(std::string_view requested);
    const LanguageInfo& current() const;
    const std::vector<std::string>& fallback_chain() const { return chain_; }

    // Translated text; falls back along the chain and finally returns the key itself.
    std::string text(std::string_view key) const;
    std::string text(std::string_view key, const std::map<std::string, std::string>& args) const;
    // Plural text; {n} is filled with n. Uses the plural rule of the language that provides the text.
    std::string plural(std::string_view key, std::uint64_t n, std::map<std::string, std::string> args = {}) const;

    // All strings of the base catalog resolved along the fallback chain (text or plural forms), for the UI.
    nlohmann::json export_strings() const;
    static const char* plural_rule_name(PluralRule rule);

private:
    struct Entry {
        std::string text;                          // plain string
        std::map<std::string, std::string> forms;  // plural forms (empty for plain strings)
    };
    using Catalog = std::map<std::string, Entry, std::less<>>;

    const LanguageInfo* find_language(std::string_view code) const;
    const Entry* lookup(std::string_view key, const LanguageInfo** lang) const;

    std::vector<LanguageInfo> languages_;
    std::map<std::string, Catalog, std::less<>> catalogs_;  // by language code
    std::vector<std::string> chain_{"en"};
};

}  // namespace sb
