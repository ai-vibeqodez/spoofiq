#ifndef AW_SPOOFIQ_TESTS_BATCH_TEST_SUPPORT_HPP
#define AW_SPOOFIQ_TESTS_BATCH_TEST_SUPPORT_HPP

/* Helpers shared by the batch tests: throw-away folders and images generated
   in code with stb_image_write (no binary fixtures). Header-only on purpose:
   each test file that includes it is self-contained. */

#include <catch2/catch_test_macros.hpp>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
/* Internal linkage: src/io/image_io.cpp already holds the global stb functions in this binary. */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include <stb_image.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#if !defined(_WIN32)
#include <csignal>
#endif
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <sys/resource.h>
#endif

#include <nlohmann/json.hpp>
#include <aw/spoofiq/config/config_manager.hpp>

namespace aw::spoofiq::tests::support {

namespace fs = std::filesystem;

/// A folder under the system temp dir, removed when the test ends.
class TempDir {
public:
    explicit TempDir(std::string_view tag) {
        static std::atomic<unsigned> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() / std::format("spoofiq_tests_{}_{}_{}", tag, stamp, counter.fetch_add(1));
        fs::create_directories(path_);
    }

    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

enum class Format { jpeg, png, bmp };

/* Writes an RGB image whose width encodes `tag` (20 + tag): the width survives
   the JPEG re-encoding, so an output can be traced back to its input. */
inline void write_image(const fs::path& path, int tag, Format format = Format::jpeg, int size = 24) {
    const int width = 20 + tag;
    const int height = size;
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    for (std::size_t i = 0; i < pixels.size() / 3; ++i) {
        pixels[i * 3] = static_cast<unsigned char>(tag * 7);
        pixels[i * 3 + 1] = static_cast<unsigned char>(i % 256);
        pixels[i * 3 + 2] = static_cast<unsigned char>(255 - tag);
    }
    const std::string file = path.string();
    int written = 0;
    switch (format) {
    case Format::jpeg:
        written = stbi_write_jpg(file.c_str(), width, height, 3, pixels.data(), 90);
        break;
    case Format::png:
        written = stbi_write_png(file.c_str(), width, height, 3, pixels.data(), width * 3);
        break;
    case Format::bmp:
        written = stbi_write_bmp(file.c_str(), width, height, 3, pixels.data());
        break;
    }
    REQUIRE(written != 0);
}

/// A file with an image extension that no decoder can read.
inline void write_corrupt_image(const fs::path& path) {
    std::ofstream out(path, std::ios::binary);
    out << "this is not an image";
}

/// Decodes the whole image and returns its dimensions; nullopt when it is not a valid image.
inline std::optional<std::pair<int, int>> image_size(const fs::path& path) {
    const std::string file = path.string();
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* data = stbi_load(file.c_str(), &width, &height, &channels, 0);
    if (data == nullptr) {
        return std::nullopt;
    }
    stbi_image_free(data);
    return std::make_pair(width, height);
}

/// Width of a complete, decodable image; fails the test when the file is not one.
inline int width_of(const fs::path& path) {
    const auto size = image_size(path);
    if (!size) {
        FAIL("not a decodable image: " << path.string());
    }
    return size->first;
}

inline DevicePreset test_preset() {
    return DevicePreset{"test_iphone", "Test iPhone",
                        "Apple",       "iPhone 16 Pro Max",
                        "iOS 18.1",    "iPhone 16 Pro Max back camera",
                        6.77f,         24.0f,
                        1.78f,         50,
                        37.3349,       -122.0090};
}

/// Names of the regular files directly inside `folder`, sorted.
inline std::vector<std::string> list_files(const fs::path& folder) {
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec); it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code file_ec;
        if (it->is_regular_file(file_ec)) {
            names.push_back(it->path().filename().string());
        }
    }
    std::ranges::sort(names);
    return names;
}

inline std::string output_name(int index) {
    return std::format("IMG_{:04d}.jpg", index);
}

/* Sets environment variables for the lifetime of the object and restores them after. */
class ScopedEnv {
public:
    explicit ScopedEnv(std::vector<std::pair<const char*, std::string>> values) {
        for (const auto& [name, value] : values) {
            std::string previous;
#ifdef _WIN32
            char* raw = nullptr;
            size_t length = 0;
            if (_dupenv_s(&raw, &length, name) == 0 && raw != nullptr) {
                previous = raw;
                free(raw);
            }
            _putenv_s(name, value.c_str());
#else
            if (const char* raw = std::getenv(name)) {
                previous = raw;
            }
            ::setenv(name, value.c_str(), 1);
#endif
            previous_.emplace_back(name, previous);
        }
    }

    ~ScopedEnv() {
        for (const auto& [name, previous] : previous_) {
#ifdef _WIN32
            _putenv_s(name, previous.c_str());
#else
            if (previous.empty()) {
                ::unsetenv(name);
            } else {
                ::setenv(name, previous.c_str(), 1);
            }
#endif
        }
    }

    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

    /* Points the config manager (and anything else that honours it) at a throw-away folder. */
    static ScopedEnv config_home(const fs::path& home) {
#ifdef _WIN32
        return ScopedEnv({{"APPDATA", home.string()}});
#else
        return ScopedEnv({{"HOME", home.string()}, {"XDG_CONFIG_HOME", home.string()}});
#endif
    }

private:
    std::vector<std::pair<const char*, std::string>> previous_;
};

#if !defined(_WIN32)
/* Lowers RLIMIT_FSIZE for a scope: every write past `bytes` fails with EFBIG, which is what a
   full disk does at the same point of the write (no mount in a unit test). SIGXFSZ, raised for
   that write, is ignored meanwhile because its default action kills the process. */
class FileSizeLimit {
public:
    explicit FileSizeLimit(rlim_t bytes) {
        getrlimit(RLIMIT_FSIZE, &original_);
        previous_handler_ = signal(SIGXFSZ, SIG_IGN);
        rlimit limited = original_;
        limited.rlim_cur = bytes;
        REQUIRE(setrlimit(RLIMIT_FSIZE, &limited) == 0);
    }
    ~FileSizeLimit() {
        setrlimit(RLIMIT_FSIZE, &original_);
        signal(SIGXFSZ, previous_handler_);
    }
    FileSizeLimit(const FileSizeLimit&) = delete;
    FileSizeLimit& operator=(const FileSizeLimit&) = delete;

private:
    rlimit original_{};
    void (*previous_handler_)(int) = SIG_DFL;
};
#endif

/* Redirects std::cout and std::cerr into strings for the lifetime of the object. */
class CapturedOutput {
public:
    CapturedOutput()
        : cout_(std::cout.rdbuf(out_.rdbuf())),
          cerr_(std::cerr.rdbuf(err_.rdbuf())) {}

    ~CapturedOutput() {
        std::cout.rdbuf(cout_);
        std::cerr.rdbuf(cerr_);
    }

    CapturedOutput(const CapturedOutput&) = delete;
    CapturedOutput& operator=(const CapturedOutput&) = delete;

    [[nodiscard]] std::string out() const { return out_.str(); }
    [[nodiscard]] std::string err() const { return err_.str(); }

private:
    std::ostringstream out_;
    std::ostringstream err_;
    std::streambuf* cout_;
    std::streambuf* cerr_;
};

/* A `char* argv[]` for the CLI, built from strings that live in the builder. */
class Arguments {
public:
    explicit Arguments(std::string program) { storage_.push_back(std::move(program)); }

    Arguments& add(std::string argument) {
        storage_.push_back(std::move(argument));
        return *this;
    }

    /* Valid until the next add(): call it right before running. */
    [[nodiscard]] std::vector<char*> argv() const {
        std::vector<char*> pointers;
        for (const auto& argument : storage_) {
            pointers.push_back(const_cast<char*>(argument.c_str()));
        }
        pointers.push_back(nullptr);
        return pointers;
    }

    [[nodiscard]] int argc() const { return static_cast<int>(storage_.size()); }

private:
    std::vector<std::string> storage_;
};

/// The file as JSON; fails the test when it cannot be parsed.
inline nlohmann::json read_json(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return nlohmann::json::parse(text, nullptr, false);
}

/* The bytes of a file; `readable` is false when it could not be opened, which is not the
   same as empty. */
struct FileBytes {
    bool readable = false;
    std::vector<unsigned char> bytes;
};

inline FileBytes read_file_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return {};
    }
    return {true, {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}};
}

/* FNV-1a over the bytes: enough to tell two files apart in a message, nothing more. */
inline std::uint64_t digest_of(const std::vector<unsigned char>& bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte : bytes) {
        hash = (hash ^ byte) * 1099511628211ULL;
    }
    return hash;
}

/* Empty when the two files hold the same bytes, else one line that names them, their sizes,
   a digest of each and the offset of the first differing byte. Compare output files through
   this, never as strings in a CHECK: a JPEG's bytes crash Catch2's text layout
   (catch_textflow.cpp, unadvance), and the failure the CHECK should report is lost. */
inline std::string file_difference(const fs::path& a, const fs::path& b) {
    const FileBytes left = read_file_bytes(a);
    const FileBytes right = read_file_bytes(b);
    if (!left.readable) {
        return std::format("{} cannot be read", a.string());
    }
    if (!right.readable) {
        return std::format("{} cannot be read", b.string());
    }
    const auto [left_at, right_at] = std::ranges::mismatch(left.bytes, right.bytes);
    if (left_at == left.bytes.end() && right_at == right.bytes.end()) {
        return {};
    }
    const auto offset = static_cast<std::size_t>(left_at - left.bytes.begin());
    return std::format("{} and {} differ: {} and {} bytes, FNV-1a {:#016x} and {:#016x}, first differing byte at "
                       "offset {}",
                       a.string(), b.string(), left.bytes.size(), right.bytes.size(), digest_of(left.bytes),
                       digest_of(right.bytes), offset);
}

/// True when `folder` holds exactly IMG_0001.jpg .. IMG_count.jpg and each decodes as a complete image.
inline bool is_contiguous_output(const fs::path& folder, int count) {
    for (int index = 1; index <= count; ++index) {
        if (!image_size(folder / output_name(index)).has_value()) {
            return false;
        }
    }
    return list_files(folder).size() == static_cast<std::size_t>(count);
}

} // namespace aw::spoofiq::tests::support

#endif // AW_SPOOFIQ_TESTS_BATCH_TEST_SUPPORT_HPP
