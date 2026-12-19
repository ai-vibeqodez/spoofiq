#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <imgui.h>

#include <string>

using namespace aw::spoofiq;
using namespace aw::spoofiq::core;
using namespace aw::spoofiq::ui;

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
            REQUIRE(FontManager::glyph_ranges_cover_text(
                language, i18n.tr_for_locale("en", key)));
        }
    }

    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ru", 0x0416));   // Ж
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("de", 0x00DF));   // ß
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("zh-CN", 0x4E2D)); // 中
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ja", 0x3042));   // あ
    REQUIRE(FontManager::glyph_ranges_cover_codepoint("ko", 0xAC00));   // 가

    // Korean does not need the full CJK Unified Ideographs block.
    REQUIRE_FALSE(FontManager::glyph_ranges_cover_codepoint("ko", 0x4E2D));
    REQUIRE_FALSE(FontManager::glyph_ranges_cover_codepoint("en", 0x0416));
}

TEST_CASE("Language selector labels are ASCII and render with base font", "[fonts]") {
    for (const auto& info : I18n::supported_languages()) {
        const std::string label = info.ascii_label();
        REQUIRE_FALSE(label.empty());
        REQUIRE(label.find(info.code) != std::string::npos);
        for (const unsigned char c : label) {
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
    // Pending until the next frame boundary.
    REQUIRE(manager.language() == "en");
    REQUIRE(manager.apply_pending());
    REQUIRE(manager.language() == "ru");
    REQUIRE(io.Fonts->IsBuilt());
    REQUIRE_FALSE(manager.apply_pending());

    ImGui::DestroyContext();
}
