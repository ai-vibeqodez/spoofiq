/* CODE-27: the interface used to draw with ImGui's default font (ProggyClean) only, which has
   glyphs for ASCII and Latin-1 and shows '?' for everything else — the em dash of the title over
   the tabs read "spoofiq ?". Since the localization (v1.1.0) the interface loads a font for its
   language (src/ui/font_manager.cpp), but a machine may have none of the fonts it looks for and
   get the default font again, and the other languages are only drawn with their own font. So the
   rule for the C++ sources of the interface is unchanged, ASCII only; the text comes from
   the JSON files of locales/ through core::tr(). This guard reads the UI sources when the tests run: a
   string literal with a character outside printable ASCII fails here with its file and line (a
   comment may hold any character). The built-in presets are checked as data: the Presets tab
   shows them, and the batch writes them into EXIF. The English locale is checked as data in
   tests/i18n_tests.cpp, the glyphs of the other locales in tests/font_manager_tests.cpp. */

#include <aw/spoofiq/config/config_manager.hpp>

#include <catch2/catch_all.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using aw::spoofiq::AppSettings;
using aw::spoofiq::DevicePreset;

namespace {

struct Literal {
    int line = 0;
    std::string text;
};

bool is_identifier_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* The code point of the UTF-8 sequence at `i` and how many bytes it takes; the byte itself
   and 1 for anything that is not one. */
std::pair<std::uint32_t, std::size_t> utf8_at(std::string_view text, std::size_t i) {
    const auto first = static_cast<std::uint32_t>(static_cast<unsigned char>(text[i]));
    if (first < 0x80) {
        return {first, 1};
    }
    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
    if (length == 1 || i + length > text.size()) {
        return {first, 1};
    }
    std::uint32_t code = first & (0xFFu >> (length + 1));
    for (std::size_t k = 1; k < length; ++k) {
        const auto next = static_cast<unsigned char>(text[i + k]);
        if ((next & 0xC0u) != 0x80u) {
            return {first, 1};
        }
        code = (code << 6) | (next & 0x3Fu);
    }
    return {code, length};
}

/* The literal with every character outside printable ASCII written as \uXXXX (or \xNN when the
   bytes are not UTF-8), so that a failure message is itself ASCII. */
std::string escaped(std::string_view literal) {
    std::string out;
    for (std::size_t i = 0; i < literal.size();) {
        if (static_cast<unsigned char>(literal[i]) < 0x80) {
            out += literal[i];
            ++i;
            continue;
        }
        const auto [code, length] = utf8_at(literal, i);
        out += length == 1 ? std::format("\\x{:02X}", code) : std::format("\\u{:04X}", code);
        i += length;
    }
    return out;
}

/* Whether a string literal consists of printable ASCII. An escape (\x, \u, \U) counts as the
   character it stands for; every other escape is ASCII by construction. */
bool literal_is_ascii(std::string_view literal) {
    for (std::size_t i = 0; i < literal.size(); ++i) {
        const auto byte = static_cast<unsigned char>(literal[i]);
        if (byte == '\\' && i + 1 < literal.size()) {
            const char escape = literal[++i];
            if (escape != 'x' && escape != 'u' && escape != 'U') {
                continue;
            }
            std::uint32_t value = 0;
            for (int digit = hex_value(i + 1 < literal.size() ? literal[i + 1] : '\0'); digit >= 0;
                 digit = hex_value(i + 1 < literal.size() ? literal[i + 1] : '\0')) {
                ++i;
                value = (value << 4) | static_cast<std::uint32_t>(digit);
            }
            if (value > 0x7E) {
                return false;
            }
            continue;
        }
        if (byte < 0x20 || byte > 0x7E) {
            return false;
        }
    }
    return true;
}

/* Whether text the interface shows consists of printable ASCII. */
bool printable_ascii(std::string_view text) {
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte > 0x7E) {
            return false;
        }
    }
    return true;
}

/* The string literals of a C++ source as written, comments skipped and escapes kept: enough
   for the UI sources — "..." and R"(...)", a character literal (so the '"' of '"' does not
   open a literal) and the digit separator of 1'000'000. */
std::vector<Literal> string_literals(std::string_view source) {
    constexpr auto none = std::string_view::npos;
    std::vector<Literal> literals;
    int line = 1;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const int first_line = line;
        std::size_t stop = i;           // what the iteration consumed ends here (exclusive)
        std::size_t literal_end = none; // a string literal starting at `i` ends here (inclusive)

        const char c = source[i];
        if (c == '\n') {
            ++line;
            continue;
        }
        if (c == '/' && source.substr(i + 1).starts_with("//")) {
            const auto end = source.find('\n', i);
            if (end == none) {
                break;
            }
            stop = end; // the newline itself is counted by the next iteration
        } else if (c == '/' && source.substr(i + 1).starts_with("/*")) {
            const auto end = source.find("*/", i + 2);
            stop = end == none ? source.size() : end + 2;
        } else if (c == 'R' && source.substr(i + 1).starts_with("\"")) {
            const auto open = source.find('(', i + 2);
            const std::string delimiter =
                open == none ? std::string{} : std::string(source.substr(i + 2, open - i - 2));
            const std::string close = ")" + delimiter + "\"";
            const auto end = source.find(close, open == none ? source.size() : open + 1);
            stop = end == none ? source.size() : end + close.size();
            literal_end = stop - 1;
        } else if (c == '"' || (c == '\'' && (i == 0 || !is_identifier_char(source[i - 1])))) {
            std::size_t end = i + 1;
            while (end < source.size() && source[end] != c) {
                end += source[end] == '\\' && end + 1 < source.size() ? 2 : 1;
            }
            stop = end + 1;
            if (c == '"') {
                literal_end = end;
            }
        } else {
            continue;
        }

        for (std::size_t k = i; k < stop && k < source.size(); ++k) {
            line += source[k] == '\n' ? 1 : 0;
        }
        if (literal_end != none) {
            const auto last = std::min(literal_end, source.size() - 1);
            literals.push_back({first_line, std::string(source.substr(i, last - i + 1))});
        }
        i = stop - 1;
    }
    return literals;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.is_open());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("The literal scanner finds what the default font cannot draw", "[ui_ascii]") {
    const std::string dash = "\xE2\x80\x94"; // U+2014, as a source file holds it
    const std::string source = std::format("/* {} in a comment is fine */\n"
                                           "const char* title = \"spoofiq {}\"; // {} in a comment\n"
                                           "const char* fine = \"f/1.78 \\t 100%%\";\n"
                                           "const char quote = '\"';\n"
                                           "int n = 1'000'000;\n"
                                           "const char* escaped_dash = \"a \\u2014 b\";\n"
                                           "const char* raw = R\"x(// not a comment, {}\n"
                                           "{} )x\";\n",
                                           dash, dash, dash, dash, dash);

    const std::vector<Literal> literals = string_literals(source);

    REQUIRE(literals.size() == 4);

    CHECK(literals[0].line == 2);
    CHECK(literals[0].text == "\"spoofiq \xE2\x80\x94\"");
    CHECK_FALSE(literal_is_ascii(literals[0].text));
    CHECK(escaped(literals[0].text) == "\"spoofiq \\u2014\"");

    CHECK(literals[1].line == 3);
    CHECK(literal_is_ascii(literals[1].text));

    CHECK(literals[2].line == 6);
    CHECK_FALSE(literal_is_ascii(literals[2].text));
    CHECK(escaped(literals[2].text) == "\"a \\u2014 b\"");

    CHECK(literals[3].line == 7); // the raw string starts here and ends on line 8
    CHECK(literals[3].text.starts_with("R\"x(// not a comment, "));
    CHECK_FALSE(literal_is_ascii(literals[3].text));

    CHECK(escaped("\"\xFF\"") == "\"\\xFF\"");

    CHECK(literal_is_ascii("\"a \\x41 b\"")); // \x41 is 'A'
    CHECK(literal_is_ascii("\"tab\\there\""));
    CHECK_FALSE(literal_is_ascii("\"a \\xE2 b\""));
    CHECK_FALSE(literal_is_ascii("\"a \\U00002014 b\""));
    CHECK_FALSE(literal_is_ascii("\"\t\"")); // a raw tab is not printable ASCII
}

TEST_CASE("The interface shows ASCII only: the string literals of the UI sources", "[ui_ascii]") {
    const std::filesystem::path root{SPOOFIQ_SOURCE_DIR};
    std::vector<std::filesystem::path> files{root / "src" / "main.cpp"};
    for (const char* directory : {"src/ui", "include/aw/spoofiq/ui"}) {
        std::error_code ec;
        std::filesystem::recursive_directory_iterator it(root / directory, ec);
        for (std::filesystem::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
            const std::filesystem::path extension = it->path().extension();
            if (extension == ".cpp" || extension == ".hpp") {
                files.push_back(it->path());
            }
        }
    }
    REQUIRE(files.size() > 1); // the two directories were found

    std::size_t count = 0;
    for (const std::filesystem::path& file : files) {
        for (const Literal& literal : string_literals(read_file(file))) {
            ++count;
            if (!literal_is_ascii(literal.text)) {
                FAIL_CHECK(std::format("{}:{}: {}", file.string(), literal.line, escaped(literal.text)));
            }
        }
    }
    CHECK(count > 0);
}

TEST_CASE("The interface shows ASCII only: the built-in presets", "[ui_ascii]") {
    const AppSettings defaults = nlohmann::json::object().get<AppSettings>();
    REQUIRE_FALSE(defaults.presets.empty());

    for (const DevicePreset& preset : defaults.presets) {
        const std::string_view shown[] = {preset.id,    preset.name,     preset.make,
                                          preset.model, preset.software, preset.lens_model};
        for (const std::string_view text : shown) {
            INFO(preset.id << ": " << escaped(text));
            CHECK(printable_ascii(text));
        }
    }
    CHECK(printable_ascii(defaults.subfolder_name));
}
