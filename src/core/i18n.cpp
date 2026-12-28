#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/detail/embedded_locales.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>

namespace aw::spoofiq::core {

namespace {

constexpr std::array<std::string_view, 6> kPreferredLanguages = {"en", "ru", "de", "zh-CN", "ja", "ko"};

bool is_printable_ascii(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    for (const char character : value) {
        const auto c = static_cast<unsigned char>(character);
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
    }
    return true;
}

std::string trim_copy(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(first, last - first + 1));
}

std::string get_env_var(const char* name) {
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

std::string to_lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
    return value;
}

void flatten_json(const nlohmann::json& node, const std::string& prefix,
                  std::unordered_map<std::string, std::string>& out) {
    if (node.is_string()) {
        if (!prefix.empty()) {
            out[prefix] = node.get<std::string>();
        }
        return;
    }

    if (node.is_object()) {
        for (const auto& [key, value] : node.items()) {
            const std::string combined = prefix.empty() ? key : prefix + "." + key;
            flatten_json(value, combined, out);
        }
        return;
    }

    if (node.is_array()) {
        for (std::size_t i = 0; i < node.size(); ++i) {
            const std::string combined = prefix.empty() ? std::to_string(i) : prefix + "." + std::to_string(i);
            flatten_json(node[i], combined, out);
        }
    }
}

} // namespace

std::string LanguageInfo::ascii_label() const {
    const std::string base =
        is_printable_ascii(english_name) ? english_name : (is_printable_ascii(code) ? code : std::string("Language"));
    return base + " (" + code + ")";
}

I18n::I18n() {
    load_embedded_locales();

    if (const std::string env_dir = get_env_var("SPOOFIQ_LOCALE_DIR"); !env_dir.empty()) {
        static_cast<void>(load_locale_directory(env_dir));
    }

#ifndef NDEBUG
    /* Development convenience (debug builds only): JSON files in ./locales override the
       embedded copies without rebuilding the application. Release builds must not pick up
       unrelated translations from the working directory; they can still opt in explicitly
       with SPOOFIQ_LOCALE_DIR. */
    std::error_code ec;
    const std::filesystem::path cwd_locales = std::filesystem::current_path(ec) / "locales";
    if (!ec && std::filesystem::is_directory(cwd_locales, ec)) {
        static_cast<void>(load_locale_directory(cwd_locales));
    }
#endif
}

I18n& I18n::instance() {
    static I18n instance;
    return instance;
}

void I18n::clear() {
    std::unique_lock lock(mutex_);
    locales_.clear();
    active_language_ = "en";
}

void I18n::load_embedded_locales() {
    for (const auto& locale : detail::embedded_locales()) {
        static_cast<void>(load_locale_json(locale.code, locale.json));
    }
}

bool I18n::load_locale_json(std::string_view code, std::string_view json_text) {
    const std::string normalized = normalize_language_code(code);
    if (normalized.empty()) {
        return false;
    }

    nlohmann::json parsed = nlohmann::json::parse(json_text.begin(), json_text.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return false;
    }

    std::unordered_map<std::string, std::string> entries;
    flatten_json(parsed, {}, entries);

    std::unique_lock lock(mutex_);
    locales_[normalized] = std::move(entries);
    return true;
}

bool I18n::load_locale_file(std::string_view code, const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    return load_locale_json(code, buffer.str());
}

std::size_t I18n::load_locale_directory(const std::filesystem::path& directory) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return 0;
    }

    std::size_t loaded = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        if (load_locale_file(entry.path().stem().string(), entry.path())) {
            ++loaded;
        }
    }
    return loaded;
}

std::string I18n::normalize_language_code(std::string_view code) {
    std::string normalized = trim_copy(code);
    if (normalized.empty()) {
        return {};
    }

    std::replace(normalized.begin(), normalized.end(), '_', '-');
    const std::string lowered = to_lower_ascii(normalized);
    for (const auto preferred : kPreferredLanguages) {
        if (to_lower_ascii(std::string(preferred)) == lowered) {
            return std::string(preferred);
        }
    }
    return normalized;
}

std::string I18n::set_language(std::string_view code) {
    const std::string normalized = normalize_language_code(code);

    std::unique_lock lock(mutex_);
    if (!normalized.empty() && locales_.find(normalized) != locales_.end()) {
        active_language_ = normalized;
    } else {
        active_language_ = "en";
    }
    return active_language_;
}

std::string I18n::language() const {
    std::shared_lock lock(mutex_);
    return active_language_;
}

bool I18n::is_supported_language(std::string_view code) {
    const std::string normalized = normalize_language_code(code);
    if (normalized.empty()) {
        return false;
    }

    /* The embedded languages are the application's whatever is loaded at the moment (a test
       may have cleared the table); a locale directory (SPOOFIQ_LOCALE_DIR) may add more. */
    if (std::find(kPreferredLanguages.begin(), kPreferredLanguages.end(), normalized) != kPreferredLanguages.end()) {
        return true;
    }

    auto& self = instance();
    std::shared_lock lock(self.mutex_);
    return self.locales_.find(normalized) != self.locales_.end();
}

std::vector<std::string> I18n::available_languages() {
    auto infos = supported_languages();
    std::vector<std::string> codes;
    codes.reserve(infos.size());
    for (const auto& info : infos) {
        codes.push_back(info.code);
    }
    return codes;
}

std::vector<LanguageInfo> I18n::supported_languages() {
    auto& self = instance();
    std::shared_lock lock(self.mutex_);

    std::vector<std::string> codes;
    codes.reserve(self.locales_.size());

    for (const auto preferred : kPreferredLanguages) {
        const std::string code(preferred);
        if (self.locales_.find(code) != self.locales_.end()) {
            codes.push_back(code);
        }
    }

    std::vector<std::string> extra;
    for (const auto& [code, entries] : self.locales_) {
        const bool is_preferred = std::find(codes.begin(), codes.end(), code) != codes.end();
        if (!is_preferred) {
            extra.push_back(code);
        }
    }
    std::sort(extra.begin(), extra.end());
    codes.insert(codes.end(), extra.begin(), extra.end());

    std::vector<LanguageInfo> result;
    result.reserve(codes.size());
    for (const auto& code : codes) {
        const auto& entries = self.locales_.at(code);
        LanguageInfo info;
        info.code = code;
        if (auto it = entries.find("language.name"); it != entries.end()) {
            info.native_name = it->second;
        } else {
            info.native_name = code;
        }
        if (auto it = entries.find("language.english_name"); it != entries.end()) {
            info.english_name = it->second;
        } else {
            info.english_name = info.native_name;
        }
        result.push_back(std::move(info));
    }
    return result;
}

bool I18n::key_exists_unlocked(std::string_view locale, std::string_view key) const {
    const auto locale_it = locales_.find(std::string(locale));
    if (locale_it == locales_.end()) {
        return false;
    }
    return locale_it->second.find(std::string(key)) != locale_it->second.end();
}

std::string I18n::lookup_unlocked(std::string_view locale, std::string_view key) const {
    if (const auto locale_it = locales_.find(std::string(locale)); locale_it != locales_.end()) {
        if (const auto key_it = locale_it->second.find(std::string(key)); key_it != locale_it->second.end()) {
            return key_it->second;
        }
    }
    if (locale != "en") {
        if (const auto en_it = locales_.find("en"); en_it != locales_.end()) {
            if (const auto key_it = en_it->second.find(std::string(key)); key_it != en_it->second.end()) {
                return key_it->second;
            }
        }
    }
    return std::string(key);
}

std::string I18n::tr(std::string_view key) const {
    std::shared_lock lock(mutex_);
    return lookup_unlocked(active_language_, key);
}

std::string I18n::tr_for_locale(std::string_view locale, std::string_view key) const {
    std::shared_lock lock(mutex_);
    const std::string code = locale.empty() ? active_language_ : normalize_language_code(locale);
    return lookup_unlocked(code, key);
}

bool I18n::has_key(std::string_view key, std::string_view locale) const {
    std::shared_lock lock(mutex_);
    if (!locale.empty()) {
        return key_exists_unlocked(normalize_language_code(locale), key);
    }
    return key_exists_unlocked(active_language_, key) || key_exists_unlocked("en", key);
}

std::vector<std::string> I18n::keys(std::string_view locale) const {
    std::shared_lock lock(mutex_);

    const std::string code = locale.empty() ? active_language_ : normalize_language_code(locale);
    const auto locale_it = locales_.find(code);
    if (locale_it == locales_.end()) {
        return {};
    }

    std::vector<std::string> result;
    result.reserve(locale_it->second.size());
    for (const auto& [key, value] : locale_it->second) {
        result.push_back(key);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::string tr(std::string_view key) {
    return I18n::instance().tr(key);
}

} // namespace aw::spoofiq::core
