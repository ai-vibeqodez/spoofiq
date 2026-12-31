#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/core/i18n.hpp>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <shared_mutex>
#include <utility>

namespace aw::spoofiq::ui {

namespace {

constexpr float kFontSize = 16.0f;

#if defined(_WIN32)
std::string get_env_var(const char* name) {
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        std::string result(value);
        std::free(value);
        return result;
    }
    return {};
}
#else
std::string get_env_var(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
}
#endif

/* Whether a file starts like a font (the signatures stb_truetype, Dear ImGui's rasterizer,
   accepts): Dear ImGui asserts on a file that is none, and with the assertion compiled out
   the atlas would fail to build, so a file without a font's signature counts as absent and
   the bundled font takes the part. A corrupt file that has the signature still fails inside
   Dear ImGui. */
bool is_font_file(const std::string& path) {
    static constexpr std::array<std::array<unsigned char, 4>, 5> kSignatures{{
        {0x00, 0x01, 0x00, 0x00}, // TrueType
        {'O', 'T', 'T', 'O'},     // OpenType with CFF outlines
        {'t', 'r', 'u', 'e'},
        {'t', 't', 'c', 'f'}, // a collection
        {'t', 'y', 'p', '1'},
    }};
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    std::array<unsigned char, 4> head{};
    if (!in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()))) {
        return false;
    }
    return std::find(kSignatures.begin(), kSignatures.end(), head) != kSignatures.end();
}

bool is_cjk_language(const std::string& language) {
    return language == "zh-CN" || language == "ja" || language == "ko";
}

/* The ranges every language loads from a font file: Basic Latin and Latin-1, Latin Extended,
   and the punctuation, arrow and dingbat blocks the translations and file names use (the
   ASCII guard keeps the English locale plain; the others may not be). */
std::vector<FontManager::GlyphRange> base_glyph_ranges() {
    return {
        {0x0020, 0x00FF}, {0x0100, 0x024F}, {0x1E00, 0x1EFF}, {0x2000, 0x206F}, {0x2190, 0x21FF}, {0x2600, 0x27BF},
    };
}

/* The script of a language: the blocks a font file is asked for on its behalf. Sorted and
   disjoint, which the partition of a bundled font's ranges below relies on. */
std::vector<FontManager::GlyphRange> script_glyph_ranges(const std::string& language) {
    if (language == "ru") {
        return {{0x0400, 0x04FF}};
    }
    if (language == "zh-CN") {
        return {{0x3000, 0x303F}, {0x4E00, 0x9FFF}, {0xF900, 0xFAFF}, {0xFF00, 0xFFEF}};
    }
    if (language == "ja") {
        return {{0x3000, 0x303F}, {0x3040, 0x30FF}, {0x31F0, 0x31FF},
                {0x4E00, 0x9FFF}, {0xF900, 0xFAFF}, {0xFF00, 0xFFEF}};
    }
    if (language == "ko") {
        return {{0x1100, 0x11FF}, {0x3000, 0x303F}, {0x3130, 0x318F},
                {0xA960, 0xA97F}, {0xAC00, 0xD7A3}, {0xFF00, 0xFFEF}};
    }
    return {};
}

bool decode_utf8(std::string_view text, std::size_t& index, std::uint32_t& codepoint) {
    if (index >= text.size()) {
        return false;
    }
    const auto byte = static_cast<unsigned char>(text[index]);
    if (byte < 0x80) {
        codepoint = byte;
        ++index;
        return true;
    }

    std::size_t extra = 0;
    std::uint32_t value = 0;
    if ((byte & 0xE0u) == 0xC0u) {
        extra = 1;
        value = byte & 0x1Fu;
    } else if ((byte & 0xF0u) == 0xE0u) {
        extra = 2;
        value = byte & 0x0Fu;
    } else if ((byte & 0xF8u) == 0xF0u) {
        extra = 3;
        value = byte & 0x07u;
    } else {
        ++index;
        return false;
    }

    if (index + extra >= text.size()) {
        index = text.size();
        return false;
    }
    for (std::size_t i = 1; i <= extra; ++i) {
        const auto continuation = static_cast<std::uint32_t>(static_cast<unsigned char>(text[index + i]));
        if ((continuation & 0xC0u) != 0x80u) {
            index += i;
            return false;
        }
        value = (value << 6) | (continuation & 0x3Fu);
    }
    index += extra + 1;
    codepoint = value;
    return true;
}

void push_range(ImVector<ImWchar>& out, std::uint32_t first, std::uint32_t last) {
    out.push_back(static_cast<ImWchar>(first));
    out.push_back(static_cast<ImWchar>(last));
}

void build_glyph_ranges(ImFontAtlas& atlas, const std::string& language, ImVector<ImWchar>& out_ranges) {
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(atlas.GetGlyphRangesDefault());

    for (const auto& range : FontManager::glyph_ranges_for_language(language)) {
        const ImWchar raw[] = {static_cast<ImWchar>(range.first), static_cast<ImWchar>(range.last), 0};
        builder.AddRanges(raw);
    }

    builder.BuildRanges(&out_ranges);
}

/* The glyph ranges Dear ImGui reads at Build() time. The add_* functions fill them in.
   They have to outlive the fonts added with them: Dear ImGui keeps the pointer in every
   ImFontConfig for as long as the font lives (imgui.h: the array data needs to persist as
   long as the font is alive) and reads it on every Build() of the atlas, so they do not
   live on the stack of rebuild_now(); see there. */
struct AtlasRanges {
    ImVector<ImWchar> base;           // what a Latin font file is asked for
    ImVector<ImWchar> script;         // what a script font file is asked for
    ImVector<ImWchar> bundled;        // the bundled font's ranges, whole or its Latin part
    ImVector<ImWchar> bundled_script; // its script part, when a file gave the Latin
};

/* The pairs of a bundled font, restricted to the code points outside of (or inside of) the
   script blocks: the Latin part of the font when a file gives the script, and the script
   part when a file gives the Latin. */
void partition_bundled_ranges(const FontManager::BundledFont& font, const std::vector<FontManager::GlyphRange>& blocks,
                              bool inside, ImVector<ImWchar>& out) {
    for (std::size_t i = 0; i + 1 < font.ranges.size(); i += 2) {
        const std::uint32_t first = font.ranges[i];
        const std::uint32_t last = font.ranges[i + 1];
        if (inside) {
            for (const auto& block : blocks) {
                const std::uint32_t start = std::max(first, block.first);
                const std::uint32_t end = std::min(last, block.last);
                if (start <= end) {
                    push_range(out, start, end);
                }
            }
            continue;
        }
        std::uint32_t start = first;
        for (const auto& block : blocks) {
            if (start > last) {
                break;
            }
            if (block.first > start) {
                push_range(out, start, std::min(block.first, last + 1) - 1);
            }
            start = std::max(start, block.last + 1);
        }
        if (start <= last) {
            push_range(out, start, last);
        }
    }
    out.push_back(0);
}

void whole_bundled_ranges(const FontManager::BundledFont& font, ImVector<ImWchar>& out) {
    for (std::size_t i = 0; i + 1 < font.ranges.size(); i += 2) {
        push_range(out, font.ranges[i], font.ranges[i + 1]);
    }
    out.push_back(0);
}

int font_face_index(std::string_view candidate, std::string_view language) {
    /* NotoSansCJK-Regular.ttc face order: 0=JP, 1=KR, 2=SC, 3=TC, 4=HK. */
    if (candidate.find("NotoSansCJK-Regular.ttc") != std::string_view::npos) {
        if (language == "ko") {
            return 1;
        }
        if (language == "zh-CN") {
            return 2;
        }
    }
    return 0;
}

std::string add_font_file(ImFontAtlas& atlas, const std::string& path, const ImWchar* glyph_ranges, bool merge_mode,
                          std::string_view language = {}) {
    if (!is_font_file(path)) {
        return {};
    }
    ImFontConfig config;
    config.SizePixels = kFontSize;
    config.MergeMode = merge_mode;
    config.FontNo = font_face_index(path, language);
    return atlas.AddFontFromFileTTF(path.c_str(), kFontSize, &config, glyph_ranges) != nullptr ? path : std::string{};
}

std::string add_first_font(ImFontAtlas& atlas, const std::vector<std::string>& candidates, const ImWchar* glyph_ranges,
                           bool merge_mode) {
    for (const auto& candidate : candidates) {
        const std::string added = add_font_file(atlas, candidate, glyph_ranges, merge_mode);
        if (!added.empty()) {
            return added;
        }
    }
    return {};
}

/* Dear ImGui reads the bytes and takes the pointer without const, like a C API. It would
   free them with the atlas unless told they are its caller's (FontDataOwnedByAtlas): they
   are in the executable. */
bool add_bundled_font(ImFontAtlas& atlas, const FontManager::BundledFont& font, const ImWchar* glyph_ranges,
                      bool merge_mode) {
    ImFontConfig config;
    config.SizePixels = kFontSize;
    config.MergeMode = merge_mode;
    config.FontDataOwnedByAtlas = false;
    return atlas.AddFontFromMemoryTTF(const_cast<unsigned char*>(font.data.data()), static_cast<int>(font.data.size()),
                                      kFontSize, &config, glyph_ranges) != nullptr;
}

std::string bundled_label(const FontManager::BundledFont& font) {
    return "bundled:" + std::string(font.file);
}

/* Japanese, Korean and Simplified Chinese are drawn from the bundled font of their language
   alone: it carries the Latin and the punctuation next to the script, so one line is one
   typeface whatever fonts the machine has, and the atlas holds a few hundred glyphs instead
   of the tens of thousands of the whole blocks. The two variables replace a part of it:
   SPOOFIQ_FONT_PATH the Latin, SPOOFIQ_CJK_FONT_PATH the script, each loaded with the
   ranges of that part (a script font of the system brings its whole blocks, every
   ideograph, which is what file names may need). A file that is missing or is no font
   leaves its part to the bundled font. */
std::string add_cjk_font(ImFontAtlas& atlas, const std::string& language, const FontManager::BundledFont& bundle,
                         const std::vector<FontManager::GlyphRange>& script, AtlasRanges& ranges) {
    const std::string latin_file = get_env_var("SPOOFIQ_FONT_PATH");
    const std::string script_file = get_env_var("SPOOFIQ_CJK_FONT_PATH");
    const bool script_file_exists = is_font_file(script_file);

    std::string used;
    bool latin_by_file = is_font_file(latin_file);
    if (latin_by_file) {
        used = add_font_file(atlas, latin_file, ranges.base.Data, false);
        latin_by_file = !used.empty();
    }
    if (!latin_by_file) {
        /* The bundled font is the one everything else merges into: the whole of it, or its
           Latin part while a file is about to give the script. */
        ranges.bundled.clear();
        if (script_file_exists) {
            partition_bundled_ranges(bundle, script, false, ranges.bundled);
        } else {
            whole_bundled_ranges(bundle, ranges.bundled);
        }
        if (!add_bundled_font(atlas, bundle, ranges.bundled.Data, false)) {
            return {};
        }
        used = bundled_label(bundle);
    }

    if (script_file_exists) {
        const std::string path = add_font_file(atlas, script_file, ranges.script.Data, true, language);
        if (!path.empty()) {
            return used + " + " + path;
        }
    }
    if (latin_by_file || script_file_exists) {
        /* No file gave the script, and the bundled font has not been asked for it (or only
           for its Latin part): its script part comes in on top. Its own buffer: the ranges
           of a font added before are still being read by Build(). */
        partition_bundled_ranges(bundle, script, true, ranges.bundled_script);
        if (add_bundled_font(atlas, bundle, ranges.bundled_script.Data, true)) {
            used += " + " + bundled_label(bundle);
        }
    }
    return used;
}

/* English and German keep the interface font of their platform, as before (Segoe UI on
   Windows, Noto Sans or DejaVu Sans on Linux); Russian is drawn from the bundled font,
   which has the Cyrillic, so that it looks the same on every machine and needs no font
   there. SPOOFIQ_FONT_PATH comes first for all three. Where no font file is found, English
   and German fall back to the bundled font as well: ImGui's default font draws neither the
   German quotation marks (U+201E, U+201C) nor a Cyrillic letter. */
std::string add_latin_font(ImFontAtlas& atlas, const std::string& language, const FontManager::BundledFont* bundle,
                           AtlasRanges& ranges) {
    std::vector<std::string> candidates;
    if (language == "ru") {
        if (const std::string env_font = get_env_var("SPOOFIQ_FONT_PATH"); !env_font.empty()) {
            candidates.push_back(env_font);
        }
    } else {
        candidates = FontManager::base_font_candidates();
    }

    std::string path = add_first_font(atlas, candidates, ranges.base.Data, false);
    if (path.empty() && bundle != nullptr) {
        whole_bundled_ranges(*bundle, ranges.bundled);
        if (add_bundled_font(atlas, *bundle, ranges.bundled.Data, false)) {
            path = bundled_label(*bundle);
        }
    }
    return path;
}

} // namespace

std::vector<FontManager::GlyphRange> FontManager::glyph_ranges_for_language(std::string_view language_code) {
    const std::string language = core::I18n::normalize_language_code(language_code);
    std::vector<GlyphRange> ranges = base_glyph_ranges();
    const std::vector<GlyphRange> script = script_glyph_ranges(language.empty() ? std::string("en") : language);
    ranges.insert(ranges.end(), script.begin(), script.end());
    return ranges;
}

bool FontManager::glyph_ranges_cover_codepoint(std::string_view language_code, std::uint32_t codepoint) {
    if (codepoint < 0x20 || codepoint == 0x7F) {
        return true;
    }
    for (const auto& range : glyph_ranges_for_language(language_code)) {
        if (codepoint >= range.first && codepoint <= range.last) {
            return true;
        }
    }
    return false;
}

bool FontManager::glyph_ranges_cover_text(std::string_view language_code, std::string_view utf8_text) {
    std::size_t index = 0;
    std::uint32_t codepoint = 0;
    while (index < utf8_text.size()) {
        if (!decode_utf8(utf8_text, index, codepoint)) {
            return false;
        }
        if (!glyph_ranges_cover_codepoint(language_code, codepoint)) {
            return false;
        }
    }
    return true;
}

std::span<const FontManager::BundledFont> FontManager::bundled_fonts() {
    return detail::embedded_fonts();
}

const FontManager::BundledFont* FontManager::bundled_font_for_language(std::string_view language_code) {
    const std::string language = core::I18n::normalize_language_code(language_code);
    std::string_view script;
    if (language == "ja") {
        script = "jpan";
    } else if (language == "ko") {
        script = "kore";
    } else if (language == "zh-CN") {
        script = "hans";
    } else if (language == "en" || language == "de" || language == "ru") {
        script = "latn-cyrl";
    } else {
        return nullptr;
    }
    for (const BundledFont& font : detail::embedded_fonts()) {
        if (font.script == script) {
            return &font;
        }
    }
    return nullptr;
}

FontManager& FontManager::instance() {
    static FontManager manager;
    return manager;
}

void FontManager::set_texture_reset_callback(TextureResetCallback callback) {
    std::unique_lock lock(mutex_);
    reset_callback_ = std::move(callback);
}

std::vector<std::string> FontManager::base_font_candidates() {
    std::vector<std::string> candidates;
    if (const std::string env_font = get_env_var("SPOOFIQ_FONT_PATH"); !env_font.empty()) {
        candidates.push_back(env_font);
    }

#if defined(_WIN32)
    candidates.insert(candidates.end(), {
                                            "C:/Windows/Fonts/segoeui.ttf",
                                            "C:/Windows/Fonts/segoeui.ttc",
                                            "C:/Windows/Fonts/tahoma.ttf",
                                            "C:/Windows/Fonts/arial.ttf",
                                            "C:/Windows/Fonts/msyh.ttc",
                                            "C:/Windows/Fonts/meiryo.ttc",
                                            "C:/Windows/Fonts/malgun.ttf",
                                        });
#elif defined(__APPLE__)
    candidates.insert(candidates.end(), {
                                            "/System/Library/Fonts/SFNS.ttf",
                                            "/System/Library/Fonts/Helvetica.ttc",
                                            "/System/Library/Fonts/Supplemental/Arial.ttf",
                                            "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                        });
#else
    candidates.insert(candidates.end(), {
                                            "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                                            "/usr/share/fonts/opentype/noto/NotoSans-Regular.otf",
                                            "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                                            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                            "/usr/share/fonts/TTF/DejaVuSans.ttf",
                                            "/usr/share/fonts/dejavu/DejaVuSans.ttf",
                                            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                                            "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
                                        });
#endif
    return candidates;
}

bool FontManager::initialize(std::string_view language_code) {
    return rebuild_now(language_code);
}

void FontManager::request_language(std::string_view language_code) {
    std::string normalized = core::I18n::normalize_language_code(language_code);
    if (normalized.empty()) {
        normalized = "en";
    }
    std::unique_lock lock(mutex_);
    pending_language_ = std::move(normalized);
    has_pending_ = true;
}

bool FontManager::apply_pending() {
    std::string pending;
    {
        std::unique_lock lock(mutex_);
        if (!has_pending_) {
            return false;
        }
        pending = pending_language_;
        has_pending_ = false;
    }
    return rebuild_now(pending);
}

bool FontManager::rebuild_now(std::string_view language_code) {
    if (ImGui::GetCurrentContext() == nullptr) {
        return false;
    }

    std::string language = core::I18n::normalize_language_code(language_code);
    if (language.empty()) {
        language = "en";
    }

    TextureResetCallback reset_callback;
    {
        std::shared_lock lock(mutex_);
        reset_callback = reset_callback_;
    }
    if (reset_callback) {
        reset_callback();
    }

    ImGuiIO& io = ImGui::GetIO();
    ImFontAtlas* atlas = io.Fonts;
    atlas->Clear();

    /* Not on this stack: Dear ImGui keeps their pointers in the atlas until its fonts are
       cleared (AtlasRanges above), so they live for as long as the program, and every
       rebuild replaces their content. */
    static AtlasRanges ranges;
    ranges.base.clear();
    ranges.script.clear();
    ranges.bundled.clear();
    ranges.bundled_script.clear();

    build_glyph_ranges(*atlas, language, ranges.base);
    for (const auto& range : script_glyph_ranges(language)) {
        push_range(ranges.script, range.first, range.last);
    }
    ranges.script.push_back(0);

    const BundledFont* bundle = bundled_font_for_language(language);
    std::string primary_path;
    if (is_cjk_language(language) && bundle != nullptr) {
        primary_path = add_cjk_font(*atlas, language, *bundle, script_glyph_ranges(language), ranges);
    } else {
        primary_path = add_latin_font(*atlas, language, bundle, ranges);
    }
    if (atlas->Fonts.Size == 0) {
        atlas->AddFontDefault();
    }

    const bool built = atlas->Build();

    if (built) {
        {
            std::unique_lock lock(mutex_);
            language_ = language;
            resolved_font_path_ = std::move(primary_path);
        }
        /* Keep the active translations in step with the glyph atlas, so that no text is ever
           drawn with the font texture of the language before. */
        core::I18n::instance().set_language(language);
    }
    return built;
}

std::string FontManager::language() const {
    std::shared_lock lock(mutex_);
    return language_;
}

std::string FontManager::resolved_font_path() const {
    std::shared_lock lock(mutex_);
    return resolved_font_path_;
}

} // namespace aw::spoofiq::ui
