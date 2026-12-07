#include "sb/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <utility>

#include <nlohmann/json.hpp>

#include "sb/error.hpp"
#include "sb/utf8.hpp"

namespace sb {
namespace fs = std::filesystem;
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string primary(std::string_view code) { return lower(code.substr(0, code.find('-'))); }

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw Error("file not readable: " + path_to_utf8(p));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

nlohmann::json parse_catalog_doc(std::string_view json, const char* what) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json);
    } catch (const nlohmann::json::exception& e) {
        throw Error(std::string(what) + " is not valid JSON: " + e.what());
    }
    if (!doc.is_object() || doc.value("format", 0) != 1) throw Error(std::string(what) + ": unknown format");
    if (!doc.contains("strings") || !doc["strings"].is_object()) throw Error(std::string(what) + ": strings is missing");
    return doc;
}

// Script subtags implied by regions for Chinese (CLDR likely subtags).
std::string chinese_script(std::string_view code) {
    const std::string c = lower(code);
    if (c.find("hant") != std::string::npos) return "zh-hant";
    if (c.find("hans") != std::string::npos) return "zh-hans";
    for (const char* region : {"-tw", "-hk", "-mo"})
        if (c.size() >= 3 && c.compare(c.size() - 3, 3, region) == 0) return "zh-hant";
    return "zh-hans";
}

}  // namespace

std::optional<PluralRule> parse_plural_rule(std::string_view name) {
    static const std::pair<const char*, PluralRule> rules[] = {
        {"other", PluralRule::other},       {"one", PluralRule::one},       {"zero_one", PluralRule::zero_one},
        {"filipino", PluralRule::filipino}, {"east_slavic", PluralRule::east_slavic},
        {"polish", PluralRule::polish},     {"arabic", PluralRule::arabic}};
    for (const auto& [n, r] : rules)
        if (name == n) return r;
    return std::nullopt;
}

const char* plural_category(PluralRule rule, std::uint64_t n) {
    const std::uint64_t n10 = n % 10, n100 = n % 100;
    const bool teen = n100 >= 12 && n100 <= 14;
    switch (rule) {
        case PluralRule::other: return "other";
        case PluralRule::one: return n == 1 ? "one" : "other";
        case PluralRule::zero_one: return n <= 1 ? "one" : "other";
        case PluralRule::filipino: return (n10 == 4 || n10 == 6 || n10 == 9) ? "other" : "one";
        case PluralRule::east_slavic:
            if (n10 == 1 && n100 != 11) return "one";
            if (n10 >= 2 && n10 <= 4 && !teen) return "few";
            return "many";
        case PluralRule::polish:
            if (n == 1) return "one";
            if (n10 >= 2 && n10 <= 4 && !teen) return "few";
            return "many";
        case PluralRule::arabic:
            if (n == 0) return "zero";
            if (n == 1) return "one";
            if (n == 2) return "two";
            if (n100 >= 3 && n100 <= 10) return "few";
            if (n100 >= 11) return "many";
            return "other";
    }
    return "other";
}

std::string format_text(std::string_view text, const std::map<std::string, std::string>& args) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '{') {
            const std::size_t end = text.find('}', i + 1);
            if (end != std::string_view::npos) {
                const auto it = args.find(std::string(text.substr(i + 1, end - i - 1)));
                if (it != args.end()) {
                    out += it->second;
                    i = end + 1;
                    continue;
                }
            }
        }
        out += text[i++];
    }
    return out;
}

Translations Translations::from_base_json(std::string_view en_json) {
    Translations t;
    t.languages_.push_back({"en", "English", "English", false, PluralRule::one});
    const auto doc = parse_catalog_doc(en_json, "en.json");
    if (doc.value("language", std::string()) != "en") throw Error("en.json: language must be en");
    t.add_catalog(en_json);
    return t;
}

Translations Translations::from_base_file(const fs::path& en_json) { return from_base_json(read_text(en_json)); }

void Translations::add_language(LanguageInfo info) {
    if (info.code.empty()) throw Error("language without code");
    for (auto& l : languages_) {
        if (lower(l.code) == lower(info.code)) {
            if (l.code != "en") l = std::move(info);  // English stays the built-in base
            return;
        }
    }
    languages_.push_back(std::move(info));
}

void Translations::add_catalog(std::string_view json) {
    const auto doc = parse_catalog_doc(json, "translation");
    const std::string code = doc.value("language", std::string());
    const LanguageInfo* lang = find_language(code);
    if (lang == nullptr) throw Error("translation for an unregistered language: " + code);
    Catalog cat;
    for (const auto& [key, value] : doc["strings"].items()) {
        Entry e;
        if (value.is_string()) {
            e.text = value.get<std::string>();
        } else if (value.is_object()) {
            for (const auto& [form, form_text] : value.items())
                if (form_text.is_string()) e.forms[form] = form_text.get<std::string>();
            if (e.forms.count("other") == 0) throw Error(code + ": plural string without other form: " + key);
        } else {
            throw Error(code + ": invalid value for " + key);
        }
        cat.emplace(key, std::move(e));
    }
    catalogs_[lang->code] = std::move(cat);
}

std::vector<std::string> Translations::load_language_dir(const fs::path& dir) {
    std::vector<std::string> problems;
    nlohmann::json index;
    try {
        index = nlohmann::json::parse(read_text(dir / "languages.json"));
    } catch (const std::exception& e) {
        problems.push_back(path_to_utf8(dir / "languages.json") + ": " + e.what());
        return problems;
    }
    if (!index.is_object() || !index.contains("format") || index["format"] != 1 || !index.contains("languages") || !index["languages"].is_array()) {
        problems.push_back(path_to_utf8(dir / "languages.json") + ": unknown format");
        return problems;
    }
    for (const auto& l : index["languages"]) {
        std::string code;
        try {
            code = l.at("code").get<std::string>();
            const auto rule = parse_plural_rule(l.value("plural", std::string()));
            const std::string direction = l.value("direction", std::string("ltr"));
            if (code.empty() || lower(code) == "en" || !rule || (direction != "ltr" && direction != "rtl") ||
                code.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != std::string::npos)
                throw Error("invalid language metadata");
            const std::string name = l.value("name", code);
            const std::string native = l.value("native", name);
            if (name.empty() || native.empty()) throw Error("missing language name");
            const std::string json = read_text(dir / path_from_utf8(code + ".json"));
            const auto catalog = parse_catalog_doc(json, "translation");
            if (lower(catalog.value("language", std::string())) != lower(code)) throw Error("language code does not match the index");
            const auto* old = find_language(code);
            const std::optional<LanguageInfo> previous = old ? std::optional(*old) : std::nullopt;
            add_language({code, name, native, direction == "rtl", *rule});
            try {
                add_catalog(json);
            } catch (...) {
                if (previous) add_language(*previous);
                else std::erase_if(languages_, [&](const LanguageInfo& item) { return item.code == code; });
                throw;
            }
        } catch (const std::exception& e) {
            problems.push_back((code.empty() ? std::string("languages.json") : code) + ": " + e.what());
        }
    }
    return problems;
}

const LanguageInfo* Translations::find_language(std::string_view code) const {
    const std::string c = lower(code);
    for (const auto& l : languages_)
        if (lower(l.code) == c) return &l;
    return nullptr;
}

std::string Translations::select(std::string_view requested) {
    std::vector<std::string> chain;
    auto add = [&](const LanguageInfo* l) {
        if (l != nullptr && std::find(chain.begin(), chain.end(), l->code) == chain.end()) chain.push_back(l->code);
    };
    std::string tag = lower(requested);
    std::replace(tag.begin(), tag.end(), '_', '-');
    if (primary(tag) == "zh") add(find_language(chinese_script(tag)));
    for (std::string t = tag; !t.empty();) {  // exact tag, then its parents: de-AT-x → de-AT → de
        add(find_language(t));
        const auto dash = t.rfind('-');
        t = dash == std::string::npos ? std::string() : t.substr(0, dash);
    }
    const std::string base = primary(tag);
    if (base == "fil" || base == "tl") add(find_language("fil"));
    for (const auto& l : languages_)  // siblings with the same primary language: pt-PT → pt-BR
        if (primary(l.code) == base && base != "en") add(&l);
    add(find_language("en"));
    chain_ = std::move(chain);
    return chain_.front();
}

const LanguageInfo& Translations::current() const {
    const LanguageInfo* l = find_language(chain_.front());
    return l != nullptr ? *l : languages_.front();
}

const Translations::Entry* Translations::lookup(std::string_view key, const LanguageInfo** lang) const {
    for (const auto& code : chain_) {
        const auto cat = catalogs_.find(code);
        if (cat == catalogs_.end()) continue;
        const auto it = cat->second.find(key);
        if (it == cat->second.end()) continue;
        if (lang != nullptr) *lang = find_language(code);
        return &it->second;
    }
    return nullptr;
}

std::string Translations::text(std::string_view key) const {
    const Entry* e = lookup(key, nullptr);
    if (e == nullptr) return std::string(key);
    if (!e->forms.empty()) return e->forms.at("other");
    return e->text;
}

std::string Translations::text(std::string_view key, const std::map<std::string, std::string>& args) const {
    return format_text(text(key), args);
}

std::string Translations::plural(std::string_view key, std::uint64_t n, std::map<std::string, std::string> args) const {
    const LanguageInfo* lang = nullptr;
    const Entry* e = lookup(key, &lang);
    args.emplace("n", std::to_string(n));
    if (e == nullptr) return std::string(key);
    if (e->forms.empty()) return format_text(e->text, args);
    const char* cat = plural_category(lang != nullptr ? lang->plural : PluralRule::one, n);
    const auto it = e->forms.find(cat);
    return format_text(it != e->forms.end() ? it->second : e->forms.at("other"), args);
}

nlohmann::json Translations::export_strings() const {
    nlohmann::json out = nlohmann::json::object();
    const auto base = catalogs_.find("en");
    if (base == catalogs_.end()) return out;
    for (const auto& entry : base->second) {
        const std::string& key = entry.first;
        const Entry* e = lookup(key, nullptr);
        if (e == nullptr) continue;
        if (e->forms.empty()) {
            out[key] = e->text;
        } else {
            nlohmann::json forms = nlohmann::json::object();
            for (const auto& [form, form_text] : e->forms) forms[form] = form_text;
            out[key] = forms;
        }
    }
    return out;
}

const char* Translations::plural_rule_name(PluralRule rule) {
    switch (rule) {
        case PluralRule::other: return "other";
        case PluralRule::one: return "one";
        case PluralRule::zero_one: return "zero_one";
        case PluralRule::filipino: return "filipino";
        case PluralRule::east_slavic: return "east_slavic";
        case PluralRule::polish: return "polish";
        case PluralRule::arabic: return "arabic";
    }
    return "one";
}

}  // namespace sb
