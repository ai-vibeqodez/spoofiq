#ifndef AW_SPOOFIQ_UI_FONT_MANAGER_HPP
#define AW_SPOOFIQ_UI_FONT_MANAGER_HPP

#include <cstdint>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace aw::spoofiq::ui {

/// Manages the Dear ImGui font atlas, loading OS fallback fonts with the glyph
/// ranges required by the active language. Rebuilds the atlas lazily before the
/// next frame so switching languages does not preload CJK ranges at startup.
class FontManager {
public:
    using TextureResetCallback = std::function<void()>;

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
    [[nodiscard]] std::string resolved_font_path() const;

    /// Inclusive/codepoint glyph range.
    struct GlyphRange {
        std::uint32_t first = 0;
        std::uint32_t last = 0;
    };

    /// Candidate font paths in priority order (exposed for diagnostics/tests).
    [[nodiscard]] static std::vector<std::string> base_font_candidates();
    [[nodiscard]] static std::vector<std::string> language_font_candidates(std::string_view language_code);

    /// Glyph codepoint ranges loaded for a language.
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
