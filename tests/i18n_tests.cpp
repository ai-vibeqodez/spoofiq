/* Every case starts with the locales and the language as at startup and leaves them so,
   whatever way it ended (tests/ui_test_support.hpp): by hand, at the end of the case, a failed
   assertion would skip that. */
#include <catch2/catch_test_macros.hpp>
#include "ui_test_support.hpp"
#include <aw/spoofiq/core/i18n.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

using namespace aw::spoofiq::core;
using aw::spoofiq::tests::support::SharedStateScope;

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
    const SharedStateScope state;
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
    const SharedStateScope state;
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
    const SharedStateScope state;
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
    const SharedStateScope state;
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
    const SharedStateScope state;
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

/* Every format key renders with its arguments: a translation with a brace in the wrong place
   would otherwise come back as the raw text (tr_format never throws). The numbers stand for
   the arguments the interface passes: counts, indices and strings all format with "{}". */
TEST_CASE("tr_format fills the placeholders of every formatted key", "[i18n]") {
    const SharedStateScope state;
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    for (const auto& code : I18n::available_languages()) {
        i18n.set_language(code);
        for (const auto& key : i18n.keys("en")) {
            INFO("locale=" << code << " key=" << key);
            const std::string raw = i18n.tr_for_locale(code, key);
            const auto placeholders = format_placeholders(raw);
            for (const auto& placeholder : placeholders) {
                CHECK(placeholder == "{}");
            }

            std::string formatted;
            switch (placeholders.size()) {
            case 0:
                break;
            case 1:
                formatted = tr_format(key, 1);
                break;
            case 2:
                formatted = tr_format(key, 1, 2);
                break;
            case 3:
                formatted = tr_format(key, 1, 2, 3);
                break;
            case 4:
                formatted = tr_format(key, 1, 2, 3, 4);
                break;
            default:
                FAIL("more placeholders than this test knows how to fill: " << key);
            }
            if (!placeholders.empty()) {
                CHECK(formatted != raw);
                CHECK(formatted.find("1") != std::string::npos);
            }
        }
    }
    i18n.set_language("en");
}

/* The English interface was ASCII before there were fonts (#15, tests/ui_ascii_tests.cpp) and
   stays so: it is the fallback of every other locale and what ImGui's default font draws on a
   machine without a font of its own (a locale of SPOOFIQ_LOCALE_DIR has no bundled font). The
   other locales may use their script; tests/font_manager_tests.cpp builds the atlas of every
   language from the bundled fonts and checks that their glyphs are there. */
TEST_CASE("The English locale is printable ASCII, so the default font can draw it", "[i18n]") {
    const SharedStateScope state;
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    std::size_t checked = 0;
    for (const auto& key : i18n.keys("en")) {
        const std::string text = i18n.tr_for_locale("en", key);
        INFO("key=" << key);
        bool printable = true;
        for (const char c : text) {
            const auto byte = static_cast<unsigned char>(c);
            printable = printable && ((byte >= 0x20 && byte <= 0x7E) || c == '\n');
        }
        CHECK(printable);
        ++checked;
    }
    CHECK(checked > 50);
}

TEST_CASE("tr_format formats translations and tolerates malformed formats", "[i18n]") {
    const SharedStateScope state;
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

/* The "Metadata variation" block of the Batch Spoofer tab (F-1, F-2): its keys exist in every
   language, and say something else than the English, since the block is in front of the user
   in every run. The glyphs are checked by tests/font_manager_tests.cpp. */
TEST_CASE("The metadata variation keys are translated in every language", "[i18n][variation]") {
    const SharedStateScope state;
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    for (const auto& code : I18n::available_languages()) {
        int same_as_english = 0;
        for (const char* const key : {"batch.section.variation", "batch.variation.hint", "batch.gps.vary",
                                      "batch.gps.radius", "batch.time.base", "batch.time.base_hint", "batch.time.shift",
                                      "batch.time.shift_seconds", "batch.time.jitter", "batch.variation.seed"}) {
            INFO(key << " in " << code);
            REQUIRE(i18n.has_key(key, "en"));
            REQUIRE(i18n.has_key(key, code)); // in that language, not through the fallback
            const std::string text = i18n.tr_for_locale(code, key);
            REQUIRE_FALSE(text.empty());
            /* A word that is the same in both languages ("Radius (m):" in German) is fine; a
               copied block is not. */
            same_as_english += text == i18n.tr_for_locale("en", key) ? 1 : 0;
        }
        INFO(code);
        if (code != "en") {
            CHECK(same_as_english <= 1);
        }
    }

    /* The sections of the tab are numbered in order, the new one between the settings and the run. */
    REQUIRE(i18n.tr_for_locale("en", "batch.section.quick").starts_with("2."));
    REQUIRE(i18n.tr_for_locale("en", "batch.section.variation").starts_with("3."));
    REQUIRE(i18n.tr_for_locale("en", "batch.section.execution").starts_with("4."));
    for (const auto& code : I18n::available_languages()) {
        INFO(code);
        CHECK(i18n.tr_for_locale(code, "batch.section.variation").substr(0, 2) == "3.");
        CHECK(i18n.tr_for_locale(code, "batch.section.execution").substr(0, 2) == "4.");
    }

    i18n.set_language("en");
}
