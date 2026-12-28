#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

using namespace aw::spoofiq;
using namespace aw::spoofiq::core;
using namespace aw::spoofiq::ui;

namespace {

std::string env_or_empty(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        std::string result(value);
        std::free(value);
        return result;
    }
    return {};
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}

/* Every non-control codepoint of the text must have a glyph in the built font. */
bool font_renders_text(ImFont& font, std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::uint32_t codepoint = lead;
        std::size_t extra = 0;
        if ((lead & 0xE0) == 0xC0) {
            codepoint = lead & 0x1Fu;
            extra = 1;
        } else if ((lead & 0xF0) == 0xE0) {
            codepoint = lead & 0x0Fu;
            extra = 2;
        } else if ((lead & 0xF8) == 0xF0) {
            codepoint = lead & 0x07u;
            extra = 3;
        }
        for (std::size_t k = 1; k <= extra && i + k < text.size(); ++k) {
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
        }
        i += extra + 1;
        /* Line breaks and other control characters are not expected to have glyphs. */
        if (codepoint < 0x20 || codepoint == 0x7F) {
            continue;
        }
        if (codepoint > 0xFFFF || font.FindGlyph(static_cast<ImWchar>(codepoint)) == nullptr) {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("FontManager exposes font candidates for all scripts", "[fonts]") {
    const auto base = FontManager::base_font_candidates();
    REQUIRE_FALSE(base.empty());
    for (const auto& candidate : base) {
        REQUIRE_FALSE(candidate.empty());
    }

    const auto zh = FontManager::language_font_candidates("zh-CN");
    const auto ja = FontManager::language_font_candidates("ja");
    const auto ko = FontManager::language_font_candidates("ko");
    REQUIRE_FALSE(zh.empty());
    REQUIRE_FALSE(ja.empty());
    REQUIRE_FALSE(ko.empty());

    // Latin/Cyrillic languages rely on the base UI font, not a CJK fallback.
    REQUIRE(FontManager::language_font_candidates("en").empty());
    REQUIRE(FontManager::language_font_candidates("de").empty());
    REQUIRE(FontManager::language_font_candidates("ru").empty());
}

TEST_CASE("FontManager glyph ranges cover every locale's translations", "[fonts]") {
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    const auto english_keys = i18n.keys("en");
    REQUIRE_FALSE(english_keys.empty());

    for (const auto& language : I18n::available_languages()) {
        for (const auto& key : english_keys) {
            const std::string text = i18n.tr_for_locale(language, key);
            INFO("language=" << language << " key=" << key);
            REQUIRE(FontManager::glyph_ranges_cover_text(language, text));
            // Missing keys fall back to English, so base Latin must always work.
            REQUIRE(FontManager::glyph_ranges_cover_text(language, i18n.tr_for_locale("en", key)));
        }
    }

    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ru", 0x0416));    // Ж
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("de", 0x00DF));    // ß
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("zh-CN", 0x4E2D)); // 中
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ja", 0x3042));    // あ
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ko", 0xAC00));    // 가

    // Korean does not need the full CJK Unified Ideographs block.
    REQUIRE_FALSE(FontManager::glyph_ranges_cover_codepoint("ko", 0x4E2D));
    REQUIRE_FALSE(FontManager::glyph_ranges_cover_codepoint("en", 0x0416));
}

TEST_CASE("Language selector labels are ASCII and render with base font", "[fonts]") {
    for (const auto& info : I18n::supported_languages()) {
        const std::string label = info.ascii_label();
        REQUIRE_FALSE(label.empty());
        REQUIRE(label.find(info.code) != std::string::npos);
        for (const char character : label) {
            const auto c = static_cast<unsigned char>(character);
            REQUIRE(c >= 0x20);
            REQUIRE(c <= 0x7E);
        }
        REQUIRE(FontManager::glyph_ranges_cover_text("en", label));
    }
}

TEST_CASE("FontManager defers and applies language atlas rebuilds", "[fonts]") {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    auto& manager = FontManager::instance();

    REQUIRE(manager.initialize("en"));
    REQUIRE(manager.language() == "en");
    REQUIRE(io.Fonts->IsBuilt());

    manager.request_language("ru");
    // Pending until the next frame boundary, including active translations.
    REQUIRE(manager.language() == "en");
    REQUIRE(I18n::instance().language() == "en");
    REQUIRE(manager.apply_pending());
    REQUIRE(manager.language() == "ru");
    REQUIRE(I18n::instance().language() == "ru");
    REQUIRE(io.Fonts->IsBuilt());
    REQUIRE_FALSE(manager.apply_pending());

    ImGui::DestroyContext();
}

#if !defined(_WIN32) && !defined(__APPLE__)
TEST_CASE("Linux CJK font candidates prefer region-specific files over generic TTC", "[fonts]") {
    const auto index_of = [](const std::vector<std::string>& candidates, std::string_view needle) {
        const auto it = std::find_if(candidates.begin(), candidates.end(), [needle](const std::string& value) {
            return value.find(needle) != std::string::npos;
        });
        return it == candidates.end() ? candidates.size() : static_cast<std::size_t>(it - candidates.begin());
    };

    /* SPOOFIQ_CJK_FONT_PATH, when set, is the first candidate whatever it is: the user's
       choice, not the order built in, so it is left out of the comparison. */
    const std::string override_font = env_or_empty("SPOOFIQ_CJK_FONT_PATH");
    const auto built_in = [&](std::vector<std::string> candidates) {
        std::erase(candidates, override_font);
        return candidates;
    };

    const auto zh = built_in(FontManager::language_font_candidates("zh-CN"));
    REQUIRE(index_of(zh, "NotoSansCJKsc-Regular.otf") < index_of(zh, "NotoSansCJK-Regular.ttc"));

    const auto ja = built_in(FontManager::language_font_candidates("ja"));
    REQUIRE(index_of(ja, "NotoSansCJKjp-Regular.otf") < index_of(ja, "NotoSansCJK-Regular.ttc"));

    const auto ko = built_in(FontManager::language_font_candidates("ko"));
    REQUIRE(index_of(ko, "NotoSansCJKkr-Regular.otf") < index_of(ko, "NotoSansCJK-Regular.ttc"));
}
#endif

/* End-to-end check with real font files: the selected fonts plus the per-language glyph ranges
   must rasterize every translated string and every language selector label. CI machines cannot
   rely on system fonts, so the test is opt-in via environment variables. */
TEST_CASE("FontManager rasterizes every translation with real fonts", "[fonts][fonts-real]") {
    const std::string base_font = env_or_empty("SPOOFIQ_FONT_PATH");
    const std::string cjk_font = env_or_empty("SPOOFIQ_CJK_FONT_PATH");
    if (base_font.empty() || cjk_font.empty()) {
        SKIP("Set SPOOFIQ_FONT_PATH (Latin/Cyrillic font) and SPOOFIQ_CJK_FONT_PATH (CJK font) to run");
    }

    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    ImGui::CreateContext();
    auto& manager = FontManager::instance();
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;

    for (const auto& language : I18n::available_languages()) {
        INFO("language=" << language);
        REQUIRE(manager.rebuild_now(language));
        REQUIRE(atlas->IsBuilt());
        REQUIRE(atlas->Fonts.Size > 0);
        ImFont& font = *atlas->Fonts[0];

        /* Selector labels are ASCII so they render with the active language's font. */
        for (const auto& info : I18n::supported_languages()) {
            INFO("label=" << info.ascii_label());
            REQUIRE(font_renders_text(font, info.ascii_label()));
        }
        for (const auto& key : i18n.keys("en")) {
            const std::string text = i18n.tr_for_locale(language, key);
            INFO("key=" << key << " text=" << text);
            REQUIRE(font_renders_text(font, text));
        }
    }

    ImGui::DestroyContext();
    i18n.set_language("en");
}
