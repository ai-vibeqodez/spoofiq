#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/core/i18n.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <shared_mutex>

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

bool file_exists(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

std::vector<FontManager::GlyphRange> glyph_range_table(const std::string& language) {
    /* Basic Latin and Latin-1, Latin Extended, the punctuation, arrow and dingbat blocks the
       translations use (the ASCII guard keeps the English locale plain; the others may not). */
    std::vector<FontManager::GlyphRange> ranges = {
        {0x0020, 0x00FF}, {0x0100, 0x024F}, {0x1E00, 0x1EFF}, {0x2000, 0x206F}, {0x2190, 0x21FF}, {0x2600, 0x27BF},
    };

    if (language == "ru") {
        ranges.push_back({0x0400, 0x04FF});
    } else if (language == "zh-CN") {
        ranges.push_back({0x3000, 0x303F});
        ranges.push_back({0x4E00, 0x9FFF});
        ranges.push_back({0xF900, 0xFAFF});
        ranges.push_back({0xFF00, 0xFFEF});
    } else if (language == "ja") {
        ranges.push_back({0x3000, 0x303F});
        ranges.push_back({0x3040, 0x30FF}); // Hiragana + Katakana
        ranges.push_back({0x31F0, 0x31FF});
        ranges.push_back({0x4E00, 0x9FFF});
        ranges.push_back({0xF900, 0xFAFF});
        ranges.push_back({0xFF00, 0xFFEF});
    } else if (language == "ko") {
        ranges.push_back({0x1100, 0x11FF}); // Hangul Jamo
        ranges.push_back({0x3000, 0x303F});
        ranges.push_back({0x3130, 0x318F}); // Hangul Compatibility Jamo
        ranges.push_back({0xA960, 0xA97F});
        ranges.push_back({0xAC00, 0xD7A3}); // Hangul Syllables
        ranges.push_back({0xFF00, 0xFFEF});
    }

    return ranges;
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

void build_glyph_ranges(ImFontAtlas& atlas, const std::string& language, ImVector<ImWchar>& out_ranges) {
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(atlas.GetGlyphRangesDefault());

    for (const auto& range : FontManager::glyph_ranges_for_language(language)) {
        const ImWchar raw[] = {static_cast<ImWchar>(range.first), static_cast<ImWchar>(range.last), 0};
        builder.AddRanges(raw);
    }

    builder.BuildRanges(&out_ranges);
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

std::string add_first_font(ImFontAtlas& atlas, const std::vector<std::string>& candidates, const ImWchar* glyph_ranges,
                           bool merge_mode, std::string_view language = {}) {
    for (const auto& candidate : candidates) {
        if (!file_exists(candidate)) {
            continue;
        }
        ImFontConfig config;
        config.SizePixels = kFontSize;
        config.MergeMode = merge_mode;
        config.FontNo = font_face_index(candidate, language);
        ImFont* font = atlas.AddFontFromFileTTF(candidate.c_str(), kFontSize, &config, glyph_ranges);
        if (font != nullptr) {
            return candidate;
        }
    }
    return {};
}

} // namespace

std::vector<FontManager::GlyphRange> FontManager::glyph_ranges_for_language(std::string_view language_code) {
    const std::string language = core::I18n::normalize_language_code(language_code);
    return glyph_range_table(language.empty() ? std::string("en") : language);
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

std::vector<std::string> FontManager::language_font_candidates(std::string_view language_code) {
    const std::string language = core::I18n::normalize_language_code(language_code);
    std::vector<std::string> candidates;

    const bool needs_cjk_font = language == "zh-CN" || language == "ja" || language == "ko";
    if (needs_cjk_font) {
        // Explicit override for systems that keep CJK fonts outside the known locations.
        if (const std::string env_font = get_env_var("SPOOFIQ_CJK_FONT_PATH"); !env_font.empty()) {
            candidates.push_back(env_font);
        }
    }

    if (language == "zh-CN") {
#if defined(_WIN32)
        candidates.insert(candidates.end(), {
                                                "C:/Windows/Fonts/msyh.ttc",
                                                "C:/Windows/Fonts/msyh.ttf",
                                                "C:/Windows/Fonts/simhei.ttf",
                                                "C:/Windows/Fonts/simsun.ttc",
                                            });
#elif defined(__APPLE__)
        candidates.insert(candidates.end(), {
                                                "/System/Library/Fonts/PingFang.ttc",
                                                "/System/Library/Fonts/STHeiti Light.ttc",
                                                "/System/Library/Fonts/Hiragino Sans GB.ttc",
                                                "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                            });
#else
        candidates.insert(candidates.end(), {
                                                "/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
                                                "/usr/share/fonts/opentype/noto/NotoSansSC-Regular.otf",
                                                "/usr/share/fonts/truetype/noto/NotoSansSC-Regular.otf",
                                                "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
                                                "/usr/share/fonts/truetype/arphic/uming.ttc",
                                            });
#endif
    } else if (language == "ja") {
#if defined(_WIN32)
        candidates.insert(candidates.end(), {
                                                "C:/Windows/Fonts/meiryo.ttc",
                                                "C:/Windows/Fonts/meiryo.ttf",
                                                "C:/Windows/Fonts/YuGothM.ttc",
                                                "C:/Windows/Fonts/msgothic.ttc",
                                                "C:/Windows/Fonts/msyh.ttc",
                                            });
#elif defined(__APPLE__)
        /* macOS is not a supported platform (no build, no CI); these are the usual
           ASCII-named files, as a starting point. */
        candidates.insert(candidates.end(), {
                                                "/System/Library/Fonts/Hiragino Sans GB.ttc",
                                                "/System/Library/Fonts/STHeiti Light.ttc",
                                                "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                            });
#else
        candidates.insert(candidates.end(), {
                                                "/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
                                                "/usr/share/fonts/truetype/noto/NotoSansJP-Regular.ttf",
                                                "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/takao-gothic/TakaoPGothic.ttf",
                                                "/usr/share/fonts/truetype/ipaexg/ipaexg.ttf",
                                            });
#endif
    } else if (language == "ko") {
#if defined(_WIN32)
        candidates.insert(candidates.end(), {
                                                "C:/Windows/Fonts/malgun.ttf",
                                                "C:/Windows/Fonts/malgun.ttc",
                                                "C:/Windows/Fonts/batang.ttc",
                                                "C:/Windows/Fonts/gulim.ttc",
                                            });
#elif defined(__APPLE__)
        candidates.insert(candidates.end(), {
                                                "/System/Library/Fonts/AppleSDGothicNeo.ttc",
                                                "/System/Library/Fonts/Supplemental/AppleGothic.ttf",
                                                "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                            });
#else
        candidates.insert(candidates.end(), {
                                                "/usr/share/fonts/opentype/noto/NotoSansCJKkr-Regular.otf",
                                                "/usr/share/fonts/truetype/noto/NotoSansKR-Regular.ttf",
                                                "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                                "/usr/share/fonts/truetype/nanum/NanumGothic.ttf",
                                            });
#endif
    }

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

    ImVector<ImWchar> ranges;
    build_glyph_ranges(*atlas, language, ranges);

    std::string primary_path = add_first_font(*atlas, base_font_candidates(), ranges.Data, false);

    const std::vector<std::string> language_candidates = language_font_candidates(language);
    if (primary_path.empty()) {
        primary_path = add_first_font(*atlas, language_candidates, ranges.Data, false, language);
    }

    if (primary_path.empty()) {
        atlas->AddFontDefault();
    } else {
        for (const auto& candidate : language_candidates) {
            if (candidate == primary_path || !file_exists(candidate)) {
                continue;
            }
            if (add_first_font(*atlas, {candidate}, ranges.Data, true, language).empty()) {
                continue;
            }
            break;
        }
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
