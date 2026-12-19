#ifndef AW_SPOOFIQ_CORE_I18N_HPP
#define AW_SPOOFIQ_CORE_I18N_HPP

#include <filesystem>
#include <format>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aw::spoofiq::core {

/// Human readable information about an available locale.
struct LanguageInfo {
    std::string code;          // e.g. "en", "zh-CN"
    std::string native_name;   // e.g. "Deutsch"
    std::string english_name;  // e.g. "German"

    /// ASCII-only label suitable for UI widgets whose active font may not
    /// contain every locale's native script.
    [[nodiscard]] std::string ascii_label() const;
};

/// Key-based localization manager with English fallback.
class I18n {
public:
    /// Global localization instance. Loads embedded locale files on first access.
    static I18n& instance();

    // ── Locale loading ─────────────────────────────────────────────────────
    /// Load the locale JSON documents embedded at build time (locales/*.json).
    void load_embedded_locales();

    /// Register or replace a locale from a JSON document. Nested objects are
    /// flattened using '.' as separator, so both flat and nested JSON work.
    [[nodiscard]] bool load_locale_json(std::string_view code, std::string_view json_text);

    /// Register or replace a locale from a JSON file.
    [[nodiscard]] bool load_locale_file(std::string_view code, const std::filesystem::path& path);

    /// Load every <code>.json file in a directory. Overrides already loaded locales.
    [[nodiscard]] std::size_t load_locale_directory(const std::filesystem::path& directory);

    /// Remove every loaded locale (primarily useful for tests).
    void clear();

    // ── Language selection ─────────────────────────────────────────────────
    /// Select the active language. Unknown codes fall back to "en".
    /// Returns the canonical code that actually became active.
    std::string set_language(std::string_view code);

    /// Active language code (canonical form, e.g. "zh-CN").
    [[nodiscard]] std::string language() const;

    /// All loaded languages in the preferred UI order.
    [[nodiscard]] static std::vector<std::string> available_languages();
    [[nodiscard]] static std::vector<LanguageInfo> supported_languages();
    [[nodiscard]] static bool is_supported_language(std::string_view code);
    [[nodiscard]] static std::string normalize_language_code(std::string_view code);

    // ── Lookup ─────────────────────────────────────────────────────────────
    /// Translate a key using the active locale, falling back to English and
    /// finally to the key itself when no translation exists.
    [[nodiscard]] std::string tr(std::string_view key) const;

    /// Translate a key for a specific locale without changing the active one.
    [[nodiscard]] std::string tr_for_locale(std::string_view locale, std::string_view key) const;

    /// Check whether a key exists. With an empty locale, checks the active
    /// locale and English fallback; otherwise checks that exact locale.
    [[nodiscard]] bool has_key(std::string_view key, std::string_view locale = {}) const;

    /// All keys defined in the active (or specified) locale, sorted.
    [[nodiscard]] std::vector<std::string> keys(std::string_view locale = {}) const;

private:
    I18n();

    [[nodiscard]] std::string lookup_unlocked(std::string_view locale,
                                              std::string_view key) const;
    [[nodiscard]] bool key_exists_unlocked(std::string_view locale,
                                           std::string_view key) const;

    mutable std::shared_mutex mutex_;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> locales_;
    std::string active_language_ = "en";
};

/// Convenience wrapper around I18n::instance().tr().
[[nodiscard]] std::string tr(std::string_view key);

/// Translate a format string and substitute arguments using std::vformat.
template <typename... Args>
[[nodiscard]] std::string tr_format(std::string_view key, Args&&... args) {
    const std::string format_text = I18n::instance().tr(key);
    try {
        return std::vformat(format_text, std::make_format_args(args...));
    } catch (const std::format_error&) {
        // A malformed translation must never crash the UI.
        return format_text;
    }
}

} // namespace aw::spoofiq::core

#endif // AW_SPOOFIQ_CORE_I18N_HPP
