#ifndef AW_SPOOFIQ_CORE_DETAIL_EMBEDDED_LOCALES_HPP
#define AW_SPOOFIQ_CORE_DETAIL_EMBEDDED_LOCALES_HPP

#include <string>
#include <vector>

namespace aw::spoofiq::core::detail {

struct EmbeddedLocale {
    std::string code;
    std::string json;
};

/// Locale JSON documents compiled into the binary from locales/*.json.
[[nodiscard]] const std::vector<EmbeddedLocale>& embedded_locales();

} // namespace aw::spoofiq::core::detail

#endif // AW_SPOOFIQ_CORE_DETAIL_EMBEDDED_LOCALES_HPP
