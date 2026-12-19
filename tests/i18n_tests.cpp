#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace aw::spoofiq::core;

namespace {

std::vector<std::string> format_placeholders(std::string_view text) {
    std::vector<std::string> result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{') {
            if (i + 1 < text.size() && text[i + 1] == '{') {
                ++i;
                continue;
            }
            const auto end = text.find('}', i + 1);
            if (end == std::string_view::npos) {
                break;
            }
            result.emplace_back(text.substr(i, end - i + 1));
            i = end;
        } else if (text[i] == '}' && i + 1 < text.size() && text[i + 1] == '}') {
            ++i;
        }
    }
    return result;
}

} // namespace

TEST_CASE("I18n ships all required languages", "[i18n]") {
    const auto languages = I18n::available_languages();
    for (const std::string expected : {"en", "ru", "de", "zh-CN", "ja", "ko"}) {
        REQUIRE(std::find(languages.begin(), languages.end(), expected) != languages.end());
        REQUIRE(I18n::is_supported_language(expected));
    }

    const auto infos = I18n::supported_languages();
    REQUIRE_FALSE(infos.empty());
    for (const auto& info : infos) {
        REQUIRE_FALSE(info.code.empty());
        REQUIRE_FALSE(info.native_name.empty());
        REQUIRE_FALSE(info.english_name.empty());
    }
}

TEST_CASE("I18n switches active language and falls back to English", "[i18n]") {
    auto& i18n = I18n::instance();
    i18n.set_language("en");

    const std::string english = i18n.tr("tab.batch_spoofer");
    REQUIRE(english == "Batch Spoofer");

    REQUIRE(i18n.set_language("ru") == "ru");
    const std::string russian = i18n.tr("tab.batch_spoofer");
    REQUIRE_FALSE(russian.empty());
    REQUIRE(russian != english);

    REQUIRE(i18n.set_language("zh-cn") == "zh-CN");
    const std::string chinese = i18n.tr("tab.console");
    REQUIRE_FALSE(chinese.empty());
    REQUIRE(chinese != "Console");

    // Unknown codes fall back to English
    REQUIRE(i18n.set_language("not-a-locale") == "en");
    REQUIRE(i18n.tr("tab.batch_spoofer") == english);
}

TEST_CASE("I18n merges nested JSON and falls back per key", "[i18n]") {
    auto& i18n = I18n::instance();
    i18n.set_language("en");

    const std::string custom_json = R"({
        "custom": {"greeting": "Hello custom"},
        "only_local": "Local only"
    })";
    REQUIRE(i18n.load_locale_json("zz", custom_json));

    REQUIRE(i18n.set_language("zz") == "zz");
    REQUIRE(i18n.tr("custom.greeting") == "Hello custom");
    REQUIRE(i18n.tr("only_local") == "Local only");
    // Missing in zz -> falls back to English
    REQUIRE(i18n.tr("tab.appearance") == i18n.tr_for_locale("en", "tab.appearance"));
    // Missing everywhere -> returns the key itself
    REQUIRE(i18n.tr("does.not.exist") == "does.not.exist");
    REQUIRE_FALSE(i18n.has_key("only_local", "en"));
    REQUIRE(i18n.has_key("only_local", "zz"));

    // Restore the built-in locale set / default language
    i18n.clear();
    i18n.load_embedded_locales();
    REQUIRE(i18n.set_language("en") == "en");
}

TEST_CASE("All embedded locales define every English key", "[i18n]") {
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    const auto english_keys = i18n.keys("en");
    REQUIRE(english_keys.size() > 50);

    for (const auto& code : I18n::available_languages()) {
        REQUIRE(i18n.has_key("language.name", code));
        for (const auto& key : english_keys) {
            INFO("locale=" << code << " key=" << key);
            REQUIRE(i18n.has_key(key, code));
            REQUIRE_FALSE(i18n.tr_for_locale(code, key).empty());
        }
    }
}

TEST_CASE("Locales preserve format placeholders from English", "[i18n]") {
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    for (const auto& code : I18n::available_languages()) {
        for (const auto& key : i18n.keys("en")) {
            const auto expected = format_placeholders(i18n.tr_for_locale("en", key));
            const auto actual = format_placeholders(i18n.tr_for_locale(code, key));
            INFO("locale=" << code << " key=" << key);
            REQUIRE(actual == expected);
        }
    }
}

TEST_CASE("tr_format formats translations and tolerates malformed formats", "[i18n]") {
    auto& i18n = I18n::instance();
    i18n.set_language("en");
    REQUIRE(tr_format("batch.start_button", 3).find('3') != std::string::npos);

    REQUIRE(i18n.load_locale_json("zz", R"({"bad.format": "Oops {"})"));
    REQUIRE(i18n.set_language("zz") == "zz");
    REQUIRE(tr_format("bad.format") == "Oops {");

    i18n.clear();
    i18n.load_embedded_locales();
    i18n.set_language("en");
}
