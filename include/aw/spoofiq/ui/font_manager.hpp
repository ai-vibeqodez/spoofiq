#ifndef AW_SPOOFIQ_UI_FONT_MANAGER_HPP
#define AW_SPOOFIQ_UI_FONT_MANAGER_HPP

#include <aw/spoofiq/ui/detail/embedded_fonts.hpp>

#include <cstdint>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace aw::spoofiq::ui {

/// Manages the Dear ImGui font atlas of the active language. Japanese, Korean, Simplified
/// Chinese and Russian are drawn from fonts compiled into the executable (assets/fonts/);
/// English and German from a font of the system, and from the bundled one where there is
/// none. Rebuilds the atlas lazily before the next frame so switching languages does not
/// load another script at startup.
class FontManager {
public:
    using TextureResetCallback = std::function<void()>;

    /// A font compiled into the executable (assets/fonts/, cmake/embed_fonts.cmake).
    using BundledFont = detail::EmbeddedFont;

    static FontManager& instance();

    /// Register a callback that invalidates the renderer's font texture before
    /// the atlas is rebuilt (e.g. ImGui_ImplOpenGL3_DestroyFontsTexture).
    void set_texture_reset_callback(TextureResetCallback callback);

    /// Build the initial atlas for a language. Must be called after the ImGui
    /// context exists and outside NewFrame()/Render().
    bool initialize(std::string_view language_code);

    /// Rebuild the atlas immediately. Must be called outside NewFrame()/Render().
    bool rebuild_now(std::string_view language_code);

    /// Queue a language change; applied on the next call to apply_pending().
    /// The I18n active language is not changed until the atlas is rebuilt.
    void request_language(std::string_view language_code);

    /// Rebuild a pending language atlas and activate its translations together.
    /// Call once per frame before NewFrame().
    bool apply_pending();

    [[nodiscard]] std::string language() const;

    /// The font the atlas was built from: the path of the file, `bundled:<file>` for a
    /// bundled font, both joined by " + " where two were combined; empty when ImGui's
    /// default font was used, which happens only on a machine without any font at all
    /// and in English or German.
    [[nodiscard]] std::string resolved_font_path() const;

    /// The bundled fonts: Latin and Cyrillic, Japanese, Korean, Simplified Chinese.
    [[nodiscard]] static std::span<const BundledFont> bundled_fonts();

    /// The bundled font that draws a language; nullptr for a language that has none (a
    /// locale added with SPOOFIQ_LOCALE_DIR).
    [[nodiscard]] static const BundledFont* bundled_font_for_language(std::string_view language_code);

    /// Candidate font files of the system for the Latin languages, in priority order,
    /// SPOOFIQ_FONT_PATH first (exposed for diagnostics and tests).
    [[nodiscard]] static std::vector<std::string> base_font_candidates();

    /// Inclusive/codepoint glyph range.
    struct GlyphRange {
        std::uint32_t first = 0;
        std::uint32_t last = 0;
    };

    /// Glyph codepoint ranges a font file is asked for on behalf of a language: the Latin
    /// ranges of every language and the script of its own (what SPOOFIQ_FONT_PATH and
    /// SPOOFIQ_CJK_FONT_PATH files are loaded with).
    [[nodiscard]] static std::vector<GlyphRange> glyph_ranges_for_language(std::string_view language_code);
    [[nodiscard]] static bool glyph_ranges_cover_codepoint(std::string_view language_code, std::uint32_t codepoint);
    [[nodiscard]] static bool glyph_ranges_cover_text(std::string_view language_code, std::string_view utf8_text);

private:
    FontManager() = default;

    mutable std::shared_mutex mutex_;
    TextureResetCallback reset_callback_;
    std::string language_ = "en";
    std::string resolved_font_path_;
    std::string pending_language_;
    bool has_pending_ = false;
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_FONT_MANAGER_HPP
