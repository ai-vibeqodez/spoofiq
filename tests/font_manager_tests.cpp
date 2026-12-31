#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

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

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

/* Sets a variable for a scope and puts back what was there. */
class ScopedEnv {
public:
    ScopedEnv(const char* name, const std::string& value)
        : name_(name),
          previous_(env_or_empty(name)) {
        set_env(name, value);
    }
    ~ScopedEnv() { set_env(name_, previous_); }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    const char* name_;
    std::string previous_;
};

/* One ImGui context for the scope it is declared in, gone at the end of it even when a
   REQUIRE throws. A context that outlives its test is more than a leak: Dear ImGui makes the
   context of before current again when the next one is created (CreateContext() restores the
   previous context), so the test after would add its fonts to the stale atlas of that one.
   Hence the context made here is made current by hand too. What a rebuild left behind, the
   language, goes back with it. */
class ScopedImGuiContext {
public:
    ScopedImGuiContext()
        : context_(ImGui::CreateContext()) {
        ImGui::SetCurrentContext(context_);
    }
    ~ScopedImGuiContext() {
        ImGui::DestroyContext(context_);
        I18n::instance().set_language("en");
    }
    ScopedImGuiContext(const ScopedImGuiContext&) = delete;
    ScopedImGuiContext& operator=(const ScopedImGuiContext&) = delete;

private:
    ImGuiContext* context_;
};

/* A font file for a variable to point at: the bytes of a bundled font, or whatever is
   given, in a file that goes away with the object. */
class TempFontFile {
public:
    explicit TempFontFile(std::string_view bytes) {
        static int counter = 0;
        path_ = std::filesystem::temp_directory_path() / ("spoofiq-font-test-" + std::to_string(counter++) + ".otf");
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    ~TempFontFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }
    TempFontFile(const TempFontFile&) = delete;
    TempFontFile& operator=(const TempFontFile&) = delete;
    [[nodiscard]] std::string path() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

const FontManager::BundledFont& bundled(std::string_view script) {
    for (const FontManager::BundledFont& font : FontManager::bundled_fonts()) {
        if (font.script == script) {
            return font;
        }
    }
    FAIL("no bundled font with the script " << script);
    static const FontManager::BundledFont none{};
    return none;
}

std::string font_bytes(const FontManager::BundledFont& font) {
    return {reinterpret_cast<const char*>(font.data.data()), font.data.size()};
}

std::vector<std::string> every_text_of(const I18n& i18n, std::string_view language) {
    /* The translations of the language, the English text every language falls back on,
       and the ASCII labels of the language selector. */
    std::vector<std::string> texts;
    for (const auto& key : i18n.keys("en")) {
        texts.push_back(i18n.tr_for_locale(language, key));
    }
    if (language != "en") {
        for (const auto& key : i18n.keys("en")) {
            texts.push_back(i18n.tr_for_locale("en", key));
        }
    }
    for (const auto& info : I18n::supported_languages()) {
        texts.push_back(info.ascii_label());
    }
    return texts;
}

/* Every non-control codepoint of the text has a glyph in the built font. FindGlyph() never
   answers null (it hands out the '?' fallback glyph), FindGlyphNoFallback() does: a
   translation drawn as "?" is what this test is here to catch. */
void require_glyphs(ImFont& font, const I18n& i18n, std::string_view language) {
    for (const auto& text : every_text_of(i18n, language)) {
        INFO("language=" << language << " text=" << text);
        std::size_t index = 0;
        std::uint32_t codepoint = 0;
        while (index < text.size()) {
            const auto lead = static_cast<unsigned char>(text[index]);
            codepoint = lead;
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
            for (std::size_t k = 1; k <= extra && index + k < text.size(); ++k) {
                codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[index + k]) & 0x3Fu);
            }
            index += extra + 1;
            /* Line breaks and other control characters are not expected to have glyphs. */
            if (codepoint < 0x20 || codepoint == 0x7F) {
                continue;
            }
            INFO("language=" << language << " U+" << std::hex << codepoint << std::dec << " text=" << text);
            REQUIRE(codepoint <= 0xFFFF);
            REQUIRE(font.FindGlyphNoFallback(static_cast<ImWchar>(codepoint)) != nullptr);
        }
    }
}

bool glyph_has_ink(const ImFontGlyph& glyph, const ImFontAtlas& atlas) {
    const auto x0 = static_cast<int>(glyph.U0 * static_cast<float>(atlas.TexWidth));
    const auto y0 = static_cast<int>(glyph.V0 * static_cast<float>(atlas.TexHeight));
    const auto x1 = std::min(static_cast<int>(glyph.U1 * static_cast<float>(atlas.TexWidth)), atlas.TexWidth - 1);
    const auto y1 = std::min(static_cast<int>(glyph.V1 * static_cast<float>(atlas.TexHeight)), atlas.TexHeight - 1);
    if (atlas.TexPixelsAlpha8 == nullptr || x1 < x0 || y1 < y0) {
        return false;
    }
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (atlas.TexPixelsAlpha8[static_cast<std::size_t>(y) * static_cast<std::size_t>(atlas.TexWidth) +
                                      static_cast<std::size_t>(x)] != 0) {
                return true;
            }
        }
    }
    return false;
}

/* A glyph that is in the atlas but blank (a font the rasterizer cannot read) would pass
   require_glyphs(); so the glyphs of the texts are looked at in the texture as well. */
void require_ink(ImFont& font, const I18n& i18n, std::string_view language) {
    const ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
    int checked = 0;
    for (const auto& text : every_text_of(i18n, language)) {
        std::size_t index = 0;
        std::uint32_t codepoint = 0;
        while (index < text.size()) {
            const auto lead = static_cast<unsigned char>(text[index]);
            codepoint = lead;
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
            for (std::size_t k = 1; k <= extra && index + k < text.size(); ++k) {
                codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[index + k]) & 0x3Fu);
            }
            index += extra + 1;
            /* Spaces (U+0020, U+3000) are blank on purpose. */
            if (codepoint < 0x21 || codepoint == 0x7F || codepoint == 0x3000) {
                continue;
            }
            const ImFontGlyph* glyph = font.FindGlyphNoFallback(static_cast<ImWchar>(codepoint));
            INFO("language=" << language << " U+" << std::hex << codepoint << std::dec << " text=" << text);
            REQUIRE(glyph != nullptr);
            REQUIRE(glyph_has_ink(*glyph, atlas));
            ++checked;
        }
    }
    REQUIRE(checked > 500);
}

} // namespace

TEST_CASE("FontManager bundles one font per script and knows which draws a language", "[fonts]") {
    const auto fonts = FontManager::bundled_fonts();
    REQUIRE(fonts.size() == 4);

    std::vector<std::string_view> scripts;
    for (const FontManager::BundledFont& font : fonts) {
        scripts.push_back(font.script);
        INFO("script=" << font.script);
        REQUIRE(font.file == "spoofiq-ui-" + std::string(font.script) + ".otf");
        /* An OpenType file with CFF outlines starts with 'OTTO'; the ranges are inclusive
           pairs in ascending order that do not overlap. */
        REQUIRE(font.data.size() > 1000);
        REQUIRE(font.data[0] == 0x4F);
        REQUIRE(font.data[1] == 0x54);
        REQUIRE(font.data[2] == 0x54);
        REQUIRE(font.data[3] == 0x4F);
        REQUIRE_FALSE(font.ranges.empty());
        REQUIRE(font.ranges.size() % 2 == 0);
        for (std::size_t i = 0; i + 1 < font.ranges.size(); i += 2) {
            REQUIRE(font.ranges[i] <= font.ranges[i + 1]);
            if (i + 2 < font.ranges.size()) {
                REQUIRE(font.ranges[i + 1] < font.ranges[i + 2]);
            }
        }
    }
    REQUIRE(scripts == std::vector<std::string_view>{"latn-cyrl", "jpan", "kore", "hans"});

    REQUIRE(FontManager::bundled_font_for_language("ja")->script == "jpan");
    REQUIRE(FontManager::bundled_font_for_language("ko")->script == "kore");
    REQUIRE(FontManager::bundled_font_for_language("zh-CN")->script == "hans");
    REQUIRE(FontManager::bundled_font_for_language("zh-cn")->script == "hans");
    REQUIRE(FontManager::bundled_font_for_language("ru")->script == "latn-cyrl");
    REQUIRE(FontManager::bundled_font_for_language("de")->script == "latn-cyrl");
    REQUIRE(FontManager::bundled_font_for_language("en")->script == "latn-cyrl");
    /* A locale of SPOOFIQ_LOCALE_DIR has no bundled font: the system is asked. */
    REQUIRE(FontManager::bundled_font_for_language("fr") == nullptr);
}

TEST_CASE("FontManager keeps a system font for the Latin languages", "[fonts]") {
    const auto base = FontManager::base_font_candidates();
    REQUIRE_FALSE(base.empty());
    for (const auto& candidate : base) {
        REQUIRE_FALSE(candidate.empty());
    }
    /* SPOOFIQ_FONT_PATH is the first candidate, whatever the platform holds. */
    ScopedEnv override_font("SPOOFIQ_FONT_PATH", "/nowhere/at-all/font.ttf");
    REQUIRE(FontManager::base_font_candidates().front() == "/nowhere/at-all/font.ttf");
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

/* The fonts the interface ships with, through FontManager as the application loads them,
   with no variable: every codepoint of every translation of every language has a glyph, and
   the glyph has ink. A translation with a character its bundled font lacks fails here
   (tools/subset_fonts.py makes the fonts). What is the bundled font's own (the characters
   Dear ImGui needs, the size of the atlas) is asserted where the atlas was built from it, so
   that no number here depends on the fonts of the machine. */
TEST_CASE("FontManager draws every language from the bundled fonts", "[fonts]") {
    const ScopedEnv no_latin("SPOOFIQ_FONT_PATH", "");
    const ScopedEnv no_cjk("SPOOFIQ_CJK_FONT_PATH", "");

    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    const ScopedImGuiContext context;
    auto& manager = FontManager::instance();
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;

    for (const auto& language : I18n::available_languages()) {
        INFO("language=" << language);
        REQUIRE(manager.rebuild_now(language));
        REQUIRE(atlas->IsBuilt());
        REQUIRE(atlas->Fonts.Size == 1);
        ImFont& font = *atlas->Fonts[0];

        /* The script of the language comes from the bundled font; English and German may
           take a font of the system instead, which is theirs to do. */
        const bool may_use_system_font = language == "en" || language == "de";
        const bool from_bundle = manager.resolved_font_path().starts_with("bundled:");
        if (!may_use_system_font) {
            REQUIRE(manager.resolved_font_path() ==
                    "bundled:" + std::string(FontManager::bundled_font_for_language(language)->file));
        }
        /* ImGui's '?' for a codepoint without a glyph. */
        REQUIRE(font.FindGlyphNoFallback('?') != nullptr);
        REQUIRE(font.FallbackGlyph != nullptr);

        require_glyphs(font, i18n, language);
        require_ink(font, i18n, language);

        /* Only of an atlas built from the bundled font. With a font of the system for English
           or German, its glyph count and texture size are that font's (the hosted CI runners'
           font has 1362 glyphs in these ranges), and whether it has the ellipsis is its own
           affair too. The bundled fonts are held to these numbers from their bytes, on every
           machine, by "Every bundled font has a glyph for every codepoint of its language". */
        if (!from_bundle) {
            continue;
        }
        /* The ellipsis it truncates with (U+2026: the font has it, so one glyph instead of
           three dots). */
        REQUIRE(font.EllipsisChar == 0x2026);
        REQUIRE(font.EllipsisCharCount == 1);

        /* A few hundred glyphs per language, not the tens of thousands of whole blocks. */
        REQUIRE(font.Glyphs.Size < 1000);
        REQUIRE(atlas->TexWidth * atlas->TexHeight <= 512 * 512);
    }
}

/* The same, straight from the embedded bytes: what a machine without any font gets in
   English and German too. Only the bytes and their ranges go in, so every number here is
   the same on every machine. */
TEST_CASE("Every bundled font has a glyph for every codepoint of its language", "[fonts]") {
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    for (const auto& language : I18n::available_languages()) {
        const FontManager::BundledFont& bundled_font = *FontManager::bundled_font_for_language(language);
        INFO("language=" << language << " font=" << bundled_font.file);
        const ScopedImGuiContext context;
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        ImVector<ImWchar> ranges;
        for (std::size_t i = 0; i + 1 < bundled_font.ranges.size(); i += 2) {
            ranges.push_back(static_cast<ImWchar>(bundled_font.ranges[i]));
            ranges.push_back(static_cast<ImWchar>(bundled_font.ranges[i + 1]));
        }
        ranges.push_back(0);
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        ImFont* font =
            atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(bundled_font.data.data()),
                                        static_cast<int>(bundled_font.data.size()), 16.0f, &config, ranges.Data);
        REQUIRE(font != nullptr);
        REQUIRE(atlas->Build());
        /* One glyph per code point of the ranges, and the tab ImGui adds when the font has none. */
        std::size_t codepoints = 0;
        for (std::size_t i = 0; i + 1 < bundled_font.ranges.size(); i += 2) {
            codepoints += bundled_font.ranges[i + 1] - bundled_font.ranges[i] + 1;
        }
        REQUIRE(font->Glyphs.Size == static_cast<int>(codepoints) + 1);

        /* ImGui's '?' for a codepoint without a glyph, and the ellipsis it truncates with
           (U+2026: the font has it, so one glyph instead of three dots). */
        REQUIRE(font->FindGlyphNoFallback('?') != nullptr);
        REQUIRE(font->FallbackGlyph != nullptr);
        REQUIRE(font->EllipsisChar == 0x2026);
        REQUIRE(font->EllipsisCharCount == 1);
        /* A few hundred glyphs per font, not the tens of thousands of whole blocks, in a
           texture of at most 512 x 512. */
        REQUIRE(font->Glyphs.Size < 1000);
        REQUIRE(atlas->TexWidth * atlas->TexHeight <= 512 * 512);

        require_glyphs(*font, i18n, language);
    }
}

TEST_CASE("FontManager defers and applies language atlas rebuilds", "[fonts]") {
    const ScopedEnv no_latin("SPOOFIQ_FONT_PATH", "");
    const ScopedEnv no_cjk("SPOOFIQ_CJK_FONT_PATH", "");

    const ScopedImGuiContext context;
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
    REQUIRE(manager.resolved_font_path() == "bundled:spoofiq-ui-latn-cyrl.otf");
    REQUIRE_FALSE(manager.apply_pending());
}

/* The two variables replace a part of the bundled font. The files here are the bundled
   fonts written to disk, and a file that is no font at all. */
TEST_CASE("The font variables replace a part of the bundled font", "[fonts]") {
    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    const TempFontFile latin(font_bytes(bundled("latn-cyrl")));
    const TempFontFile japanese(font_bytes(bundled("jpan")));
    const TempFontFile not_a_font(std::string_view("this is not a font, but it is a file"));

    const ScopedImGuiContext context;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    auto& manager = FontManager::instance();
    const auto rebuild_ja = [&] {
        REQUIRE(manager.rebuild_now("ja"));
        REQUIRE(atlas->Fonts.Size == 1);
        require_glyphs(*atlas->Fonts[0], i18n, "ja");
    };

    DYNAMIC_SECTION("no variable: the bundled font alone") {
        const ScopedEnv no_latin("SPOOFIQ_FONT_PATH", "");
        const ScopedEnv no_cjk("SPOOFIQ_CJK_FONT_PATH", "");
        rebuild_ja();
        REQUIRE(manager.resolved_font_path() == "bundled:spoofiq-ui-jpan.otf");
    }
    DYNAMIC_SECTION("SPOOFIQ_CJK_FONT_PATH gives the script, the bundle keeps the Latin") {
        const ScopedEnv no_latin("SPOOFIQ_FONT_PATH", "");
        const ScopedEnv cjk("SPOOFIQ_CJK_FONT_PATH", japanese.path());
        rebuild_ja();
        REQUIRE(manager.resolved_font_path() == "bundled:spoofiq-ui-jpan.otf + " + japanese.path());
    }
    DYNAMIC_SECTION("SPOOFIQ_FONT_PATH gives the Latin, the bundle keeps the script") {
        const ScopedEnv latin_font("SPOOFIQ_FONT_PATH", latin.path());
        const ScopedEnv no_cjk("SPOOFIQ_CJK_FONT_PATH", "");
        rebuild_ja();
        REQUIRE(manager.resolved_font_path() == latin.path() + " + bundled:spoofiq-ui-jpan.otf");
    }
    DYNAMIC_SECTION("both: the two files, as before the bundle") {
        const ScopedEnv latin_font("SPOOFIQ_FONT_PATH", latin.path());
        const ScopedEnv cjk("SPOOFIQ_CJK_FONT_PATH", japanese.path());
        rebuild_ja();
        REQUIRE(manager.resolved_font_path() == latin.path() + " + " + japanese.path());
    }
    DYNAMIC_SECTION("a file that is no font leaves its part to the bundle") {
        const ScopedEnv latin_font("SPOOFIQ_FONT_PATH", not_a_font.path());
        const ScopedEnv cjk("SPOOFIQ_CJK_FONT_PATH", not_a_font.path());
        rebuild_ja();
        REQUIRE(manager.resolved_font_path() == "bundled:spoofiq-ui-jpan.otf");
        REQUIRE(manager.rebuild_now("ru"));
        REQUIRE(manager.resolved_font_path() == "bundled:spoofiq-ui-latn-cyrl.otf");
        require_glyphs(*atlas->Fonts[0], i18n, "ru");
    }
}

/* End-to-end check with font files of your own, through the two variables: every
   translation and every language selector label must have its glyphs, whichever font each
   part of the atlas comes from. Opt-in, for a machine with fonts to point at. */
TEST_CASE("FontManager rasterizes every translation with the given font files", "[fonts][fonts-real]") {
    const std::string base_font = env_or_empty("SPOOFIQ_FONT_PATH");
    const std::string cjk_font = env_or_empty("SPOOFIQ_CJK_FONT_PATH");
    if (base_font.empty() && cjk_font.empty()) {
        SKIP("Set SPOOFIQ_FONT_PATH (a Latin font) and/or SPOOFIQ_CJK_FONT_PATH (a CJK font) to run");
    }

    auto& i18n = I18n::instance();
    i18n.clear();
    i18n.load_embedded_locales();

    const ScopedImGuiContext context;
    auto& manager = FontManager::instance();
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;

    for (const auto& language : I18n::available_languages()) {
        INFO("language=" << language);
        REQUIRE(manager.rebuild_now(language));
        REQUIRE(atlas->IsBuilt());
        REQUIRE(atlas->Fonts.Size > 0);
        INFO("fonts=" << manager.resolved_font_path());
        require_glyphs(*atlas->Fonts[0], i18n, language);
    }
}
