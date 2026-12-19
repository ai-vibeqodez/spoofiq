#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/core/i18n.hpp>

#include <imgui.h>

#include <algorithm>
#include <array>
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

void add_range(ImFontGlyphRangesBuilder& builder, ImWchar first, ImWchar last) {
    const ImWchar ranges[] = {first, last, 0};
    builder.AddRanges(ranges);
}

void build_glyph_ranges(ImFontAtlas& atlas,
                        const std::string& language,
                        ImVector<ImWchar>& out_ranges) {
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(atlas.GetGlyphRangesDefault());

    // Latin Extended, punctuation, arrows and dingbats used across translations.
    add_range(builder, 0x0100, 0x024F);
    add_range(builder, 0x1E00, 0x1EFF);
    add_range(builder, 0x2000, 0x206F);
    add_range(builder, 0x2190, 0x21FF);
    add_range(builder, 0x2600, 0x27BF);

    if (language == "ru") {
        add_range(builder, 0x0400, 0x04FF);
    } else if (language == "zh-CN") {
        add_range(builder, 0x3000, 0x303F);
        add_range(builder, 0x4E00, 0x9FFF);
        add_range(builder, 0xF900, 0xFAFF);
        add_range(builder, 0xFF00, 0xFFEF);
    } else if (language == "ja") {
        add_range(builder, 0x3000, 0x303F);
        add_range(builder, 0x3040, 0x30FF);  // Hiragana + Katakana
        add_range(builder, 0x31F0, 0x31FF);
        add_range(builder, 0x4E00, 0x9FFF);
        add_range(builder, 0xF900, 0xFAFF);
        add_range(builder, 0xFF00, 0xFFEF);
    } else if (language == "ko") {
        add_range(builder, 0x1100, 0x11FF);  // Hangul Jamo
        add_range(builder, 0x3000, 0x303F);
        add_range(builder, 0x3130, 0x318F);  // Hangul Compatibility Jamo
        add_range(builder, 0x4E00, 0x9FFF);
        add_range(builder, 0xA960, 0xA97F);
        add_range(builder, 0xAC00, 0xD7A3);  // Hangul Syllables
        add_range(builder, 0xFF00, 0xFFEF);
    }

    builder.BuildRanges(&out_ranges);
}

std::string add_first_font(ImFontAtlas& atlas,
                           const std::vector<std::string>& candidates,
                           const ImWchar* glyph_ranges,
                           bool merge_mode) {
    for (const auto& candidate : candidates) {
        if (!file_exists(candidate)) {
            continue;
        }
        ImFontConfig config;
        config.SizePixels = kFontSize;
        config.MergeMode = merge_mode;
        ImFont* font = atlas.AddFontFromFileTTF(candidate.c_str(), kFontSize, &config, glyph_ranges);
        if (font != nullptr) {
            return candidate;
        }
    }
    return {};
}

} // namespace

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
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansSC-Regular.otf",
            "/usr/share/fonts/truetype/noto/NotoSansSC-Regular.otf",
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
        candidates.insert(candidates.end(), {
            "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc",
            "/System/Library/Fonts/Hiragino Sans GB.ttc",
            "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
        });
#else
        candidates.insert(candidates.end(), {
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
            "/usr/share/fonts/truetype/noto/NotoSansJP-Regular.ttf",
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
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJKkr-Regular.otf",
            "/usr/share/fonts/truetype/noto/NotoSansKR-Regular.ttf",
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

    std::string primary_path =
        add_first_font(*atlas, base_font_candidates(), ranges.Data, false);

    const std::vector<std::string> language_candidates = language_font_candidates(language);
    if (primary_path.empty()) {
        primary_path = add_first_font(*atlas, language_candidates, ranges.Data, false);
    }

    if (primary_path.empty()) {
        atlas->AddFontDefault();
    } else {
        for (const auto& candidate : language_candidates) {
            if (candidate == primary_path || !file_exists(candidate)) {
                continue;
            }
            if (add_first_font(*atlas, {candidate}, ranges.Data, true).empty()) {
                continue;
            }
            break;
        }
    }

    const bool built = atlas->Build();

    {
        std::unique_lock lock(mutex_);
        language_ = language;
        resolved_font_path_ = std::move(primary_path);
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
