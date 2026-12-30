#ifndef AW_SPOOFIQ_UI_DETAIL_EMBEDDED_FONTS_HPP
#define AW_SPOOFIQ_UI_DETAIL_EMBEDDED_FONTS_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace aw::spoofiq::ui::detail {

/* A font of assets/fonts/ compiled into the executable by cmake/embed_fonts.cmake: the
   bytes of the OpenType file and the code points it has, as inclusive pairs in the order
   Dear ImGui takes them as glyph ranges. The fonts are subsets of Noto Sans CJK made by
   tools/subset_fonts.py (assets/fonts/README.md). */
struct EmbeddedFont {
    std::string_view script;               // ISO 15924, and the suffix of the file: "jpan"
    std::string_view file;                 // "spoofiq-ui-jpan.otf"
    std::span<const unsigned char> data;   // the OpenType file
    std::span<const std::uint32_t> ranges; // inclusive pairs: {0x0020, 0x007E, 0x00A0, ...}
};

extern const EmbeddedFont kEmbeddedFontLatnCyrl;
extern const EmbeddedFont kEmbeddedFontJpan;
extern const EmbeddedFont kEmbeddedFontKore;
extern const EmbeddedFont kEmbeddedFontHans;

/// The four fonts: Latin and Cyrillic, then Japanese, Korean and Simplified Chinese.
[[nodiscard]] inline std::span<const EmbeddedFont> embedded_fonts() {
    /* Built on the first call, after the four objects above are initialized. */
    static const std::array<EmbeddedFont, 4> fonts{kEmbeddedFontLatnCyrl, kEmbeddedFontJpan, kEmbeddedFontKore,
                                                   kEmbeddedFontHans};
    return fonts;
}

} // namespace aw::spoofiq::ui::detail

#endif // AW_SPOOFIQ_UI_DETAIL_EMBEDDED_FONTS_HPP
