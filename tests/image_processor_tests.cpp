#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/metadata.hpp>
#include <aw/spoofiq/io/image_io.hpp>
#include <aw/spoofiq/io/metadata_io.hpp>
#include <aw/spoofiq/proc/image_processor.hpp>

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/resource.h>
#endif

#include "exif_test_parser.hpp"

using aw::spoofiq::core::ExifData;
using aw::spoofiq::io::Image;
using aw::spoofiq::io::ImageIO;
using aw::spoofiq::io::MetadataIO;
using aw::spoofiq::io::write_file_atomically;
using aw::spoofiq::proc::ImageProcessor;
using namespace spoofiq_test;

namespace {

/* A directory of its own for a test case, removed with everything inside it. */
class TempDir {
public:
    explicit TempDir(std::string_view name) {
        static unsigned counter = 0;
        path_ = std::filesystem::temp_directory_path() / std::format("spoofiq-test-{}-{}", name, ++counter);
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path path() const { return path_; }
    std::filesystem::path file(std::string_view name) const { return path_ / name; }

    /* Names of the entries in the directory, sorted. */
    std::vector<std::string> entries() const {
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(path_)) {
            names.push_back(entry.path().filename().string());
        }
        std::sort(names.begin(), names.end());
        return names;
    }

private:
    std::filesystem::path path_;
};

void append(void* context, void* data, int size) {
    auto& out = *static_cast<std::vector<std::uint8_t>*>(context);
    const auto* const first = static_cast<const std::uint8_t*>(data);
    out.insert(out.end(), first, first + size);
}

/* ---------- inputs made with stb_image_write, no binary fixtures ---------- */

std::vector<std::uint8_t> stb_jpeg(const Image& image) {
    std::vector<std::uint8_t> bytes;
    stbi_write_jpg_to_func(append, &bytes, image.width, image.height, image.channels, image.data.data(), 95);
    return bytes;
}

std::vector<std::uint8_t> stb_png(const Image& image) {
    std::vector<std::uint8_t> bytes;
    stbi_write_png_to_func(append, &bytes, image.width, image.height, image.channels, image.data.data(),
                           image.width * image.channels);
    return bytes;
}

std::vector<std::uint8_t> stb_bmp(const Image& image) {
    std::vector<std::uint8_t> bytes;
    stbi_write_bmp_to_func(append, &bytes, image.width, image.height, image.channels, image.data.data());
    return bytes;
}

struct Decoded {
    int width = 0;
    int height = 0;
    int channels = 0;
    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> bytes; /* the file as read */
};

Decoded decode(std::vector<std::uint8_t> bytes) {
    Decoded decoded;
    decoded.bytes = std::move(bytes);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* data = stbi_load_from_memory(decoded.bytes.data(), static_cast<int>(decoded.bytes.size()), &width,
                                                &height, &channels, 3);
    if (!data) {
        FAIL(std::format("output does not decode: {}", stbi_failure_reason()));
    }
    decoded.width = width;
    decoded.height = height;
    decoded.channels = channels;
    decoded.data.assign(data, data + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U);
    stbi_image_free(data);
    return decoded;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.is_open());
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    REQUIRE(file.is_open());
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    REQUIRE_FALSE(file.fail());
}

/* A different colour on every pixel, so that a resize or a shift cannot go unnoticed. */
Image gradient(int width, int height) {
    Image image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            image.data.push_back(static_cast<std::uint8_t>(x * 255 / (width - 1)));
            image.data.push_back(static_cast<std::uint8_t>(y * 255 / (height - 1)));
            image.data.push_back(static_cast<std::uint8_t>((x * 7 + y * 13) % 256));
        }
    }
    return image;
}

/* Four solid quadrants, large enough to survive JPEG compression: red top left, green top
   right, blue bottom left, yellow bottom right. */
Image quadrants(int width, int height) {
    const std::array<const std::array<std::uint8_t, 3>, 4> colours{{
        {220, 30, 30},
        {30, 200, 30},
        {30, 30, 220},
        {220, 210, 30},
    }};
    Image image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto quadrant = static_cast<std::size_t>((y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0));
            image.data.insert(image.data.end(), colours[quadrant].begin(), colours[quadrant].end());
        }
    }
    return image;
}

/* Which of the four quadrant colours the pixel at (x, y) is. */
std::string nearest_quadrant_colour(const Decoded& image, int x, int y) {
    constexpr std::array<const char*, 4> names{"red", "green", "blue", "yellow"};
    constexpr int reference[4][3] = {{220, 30, 30}, {30, 200, 30}, {30, 30, 220}, {220, 210, 30}};
    const auto* const pixel =
        image.data.data() +
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 3;
    std::array<int, 4> distance{};
    for (std::size_t colour = 0; colour < 4; ++colour) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const int difference = pixel[channel] - reference[colour][channel];
            distance[colour] += difference * difference;
        }
    }
    return names[static_cast<std::size_t>(std::min_element(distance.begin(), distance.end()) - distance.begin())];
}

/* The four quadrants of the image, clockwise from the top left. */
std::array<std::string, 4> quadrant_colours(const Decoded& image) {
    const int x_left = image.width / 4;
    const int x_right = image.width * 3 / 4;
    const int y_top = image.height / 4;
    const int y_bottom = image.height * 3 / 4;
    return {nearest_quadrant_colour(image, x_left, y_top), nearest_quadrant_colour(image, x_right, y_top),
            nearest_quadrant_colour(image, x_right, y_bottom), nearest_quadrant_colour(image, x_left, y_bottom)};
}

std::span<const std::uint8_t> as_bytes(const std::string& text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

std::uint16_t orientation_of(const std::vector<std::uint8_t>& jpeg) {
    const ExifReader reader = ExifReader::from_jpeg(jpeg);
    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    const ExifEntry* orientation = ifd0->find(TAG_ORIENTATION);
    REQUIRE(orientation != nullptr);
    CHECK(orientation->type == TIFF_SHORT);
    return reader.u16(orientation->bytes);
}

ExifIfd exif_ifd_of(const std::vector<std::uint8_t>& jpeg) {
    const ExifReader reader = ExifReader::from_jpeg(jpeg);
    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    const ExifEntry* pointer = ifd0->find(TAG_EXIF_IFD_POINTER);
    REQUIRE(pointer != nullptr);
    const std::uint32_t target = reader.u32(pointer->bytes);
    REQUIRE(reader.contains(target, 2)); /* a pointer past the end of the block dangles */
    const auto ifd = reader.read_ifd(target);
    REQUIRE(ifd.has_value());
    return *ifd;
}

#if !defined(_WIN32)
/* Lowers RLIMIT_FSIZE for a scope: every write past `bytes` fails with EFBIG. SIGXFSZ, which
   the kernel raises for that write, is ignored meanwhile; its default action kills the process. */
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

/* What process() returned, for INFO(): the macro cannot take a conditional expression. */
std::string describe(const std::expected<void, std::string>& result) {
    return result ? "processed without error" : result.error();
}

/* Processes `source` as a file named `input_name` and returns the decoded output. */
Decoded process_and_decode(const TempDir& dir, std::string_view input_name, std::span<const std::uint8_t> source,
                           const ExifData& exif) {
    const std::filesystem::path input = dir.file(input_name);
    const std::filesystem::path output = dir.file("IMG_0001.jpg");
    write_file(input, source);
    const auto result = ImageProcessor::process(input, output, exif);
    INFO(describe(result));
    REQUIRE(result.has_value());
    return decode(read_file(output));
}

} // namespace

TEST_CASE("ImageProcessor::process turns JPEG, PNG and BMP into a JPEG of the same size with EXIF",
          "[image_processor]") {
    TempDir dir("convert");
    ExifData exif;
    exif.make = "Apple";
    exif.model = "iPhone 16 Pro Max";
    exif.software = "iOS 18.1";
    const Image source = gradient(17, 11);

    const auto check_conversion = [&](std::string_view extension, std::vector<std::uint8_t> (*encode)(const Image&)) {
        const std::string input_name = std::format("photo.{}", extension);
        const Decoded output = process_and_decode(dir, input_name, encode(source), exif);

        CHECK(output.width == source.width);
        CHECK(output.height == source.height);
        CHECK(output.channels == 3);
        /* the pixels are still the gradient, as far as a lossy format allows */
        const auto channel = [&](int x, int y, std::size_t colour) {
            const auto row = static_cast<std::size_t>(y) * static_cast<std::size_t>(output.width);
            const auto pixel = row + static_cast<std::size_t>(x);
            return output.data[pixel * 3 + static_cast<std::size_t>(colour)];
        };
        CHECK(channel(16, 10, 0) > 200); /* red grows to the right */
        CHECK(channel(16, 10, 1) > 200); /* green grows downwards */
        CHECK(channel(0, 0, 0) < 10);
        CHECK(channel(0, 0, 1) < 10);

        const ExifReader reader = ExifReader::from_jpeg(output.bytes); /* throws when there is no EXIF */
        const auto ifd0 = reader.read_ifd(8);
        REQUIRE(ifd0.has_value());
        REQUIRE(ifd0->find(TAG_MAKE) != nullptr);
        REQUIRE(ifd0->find(TAG_MODEL) != nullptr);
        REQUIRE(ifd0->find(TAG_SOFTWARE) != nullptr);
        CHECK(ExifReader::ascii(*ifd0->find(TAG_MAKE)) == "Apple");
        CHECK(ExifReader::ascii(*ifd0->find(TAG_MODEL)) == "iPhone 16 Pro Max");
        CHECK(ExifReader::ascii(*ifd0->find(TAG_SOFTWARE)) == "iOS 18.1");
        const ExifIfd exif_ifd = exif_ifd_of(output.bytes);
        REQUIRE(exif_ifd.find(TAG_FNUMBER) != nullptr);
        CHECK(exif_ifd.find(TAG_FNUMBER)->type == TIFF_RATIONAL);
        CHECK(app_payloads(output.bytes, 0xE1, "Exif\0\0", 6).size() == 1);

        CHECK(dir.entries() == std::vector<std::string>{std::string("IMG_0001.jpg"), input_name}); /* sorted */
    };

    SECTION("JPEG input") {
        check_conversion("jpg", stb_jpeg);
    }
    SECTION("PNG input") {
        check_conversion("png", stb_png);
    }
    SECTION("BMP input") {
        check_conversion("bmp", stb_bmp);
    }
}

TEST_CASE("The bundled fixture keeps its size and gains EXIF", "[image_processor]") {
    TempDir dir("fixture");
    const std::filesystem::path fixture = SPOOFIQ_SOURCE_DIR "/tests/fixtures/test_input.jpg";
    const Decoded original = decode(read_file(fixture));

    const auto result = ImageProcessor::process(fixture, dir.file("IMG_0001.jpg"), ExifData{});
    INFO(describe(result));
    REQUIRE(result.has_value());

    const Decoded output = decode(read_file(dir.file("IMG_0001.jpg")));
    CHECK(output.width == original.width);
    CHECK(output.height == original.height);
    const ExifReader reader = ExifReader::from_jpeg(output.bytes);
    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    REQUIRE(ifd0->find(TAG_MAKE) != nullptr);
    CHECK(ExifReader::ascii(*ifd0->find(TAG_MAKE)) == "Apple");
}

TEST_CASE("Corrupt input is an error, never a crash, and leaves no file behind", "[image_processor]") {
    TempDir dir("corrupt");
    const std::vector<std::string> garbage = {
        "",                             /* empty */
        std::string("\x00\x01\x02", 3), /* bytes that are no format */
        "this is not an image",
        "\xFF\xD8\xFF\xD9",                 /* SOI and EOI, nothing between */
        "\xFF\xD8\xFF\xE0\x00\x10JFIF\x00", /* header only, cut off inside the APP0 segment */
        "\x89PNG\r\n\x1a\n",                /* PNG signature without chunks */
    };

    for (std::size_t index = 0; index < garbage.size(); ++index) {
        const std::string number = std::format("{:04d}", index);
        write_file(dir.file(std::format("broken_{}.jpg", number)), as_bytes(garbage[index]));
        const std::filesystem::path output = dir.file(std::format("IMG_{}.jpg", number));

        const auto result = ImageProcessor::process(dir.file(std::format("broken_{}.jpg", number)), output, ExifData{});
        CHECK_FALSE(result.has_value());
        if (!result) {
            CHECK_FALSE(result.error().empty());
        }
        CHECK_FALSE(std::filesystem::exists(output));
    }
    CHECK(dir.entries().size() == garbage.size()); /* no temporary files */
}

TEST_CASE("A JPEG with an EXIF orientation comes out upright", "[image_processor][orientation]") {
    TempDir dir("orientation");
    /* Stored 16 wide and 8 high: red top left, green top right, blue bottom left, yellow bottom right. */
    const std::vector<std::uint8_t> stored = stb_jpeg(quadrants(16, 8));

    struct Expectation {
        std::uint16_t orientation;
        const char* meaning;
        int width; /* of the upright picture */
        int height;
        std::array<std::string, 4> quadrants; /* clockwise from the top left */
    };
    const auto check = [&](const Expectation& expected) {
        INFO(std::format("orientation {} ({})", expected.orientation, expected.meaning));
        const Decoded output =
            process_and_decode(dir, "photo.jpg", with_orientation(stored, expected.orientation), ExifData{});
        CHECK(output.width == expected.width);
        CHECK(output.height == expected.height);
        CHECK(quadrant_colours(output) == expected.quadrants);
        /* the pixels are upright now, so the file must not rotate them a second time */
        CHECK(orientation_of(output.bytes) == 1);
        CHECK(dir.entries() == std::vector<std::string>{"IMG_0001.jpg", "photo.jpg"});
    };

    SECTION("6: rotate 90 CW, the portrait phone photo") {
        check({6, "rotate 90 CW", 8, 16, {"blue", "red", "green", "yellow"}});
    }
    SECTION("3: rotate 180") {
        check({3, "rotate 180", 16, 8, {"yellow", "blue", "red", "green"}});
    }
    SECTION("8: rotate 270 CW") {
        check({8, "rotate 270 CW", 8, 16, {"green", "yellow", "blue", "red"}});
    }
    SECTION("1: as stored, nothing to do") {
        check({1, "as stored", 16, 8, {"red", "green", "yellow", "blue"}});
    }
    SECTION("2: mirror horizontal") {
        check({2, "mirror horizontal", 16, 8, {"green", "red", "blue", "yellow"}});
    }
    SECTION("4: mirror vertical") {
        check({4, "mirror vertical", 16, 8, {"blue", "yellow", "green", "red"}});
    }
    SECTION("5: mirror horizontal and rotate 270 CW") {
        check({5, "mirror horizontal and rotate 270 CW", 8, 16, {"red", "blue", "yellow", "green"}});
    }
    SECTION("7: mirror horizontal and rotate 90 CW") {
        check({7, "mirror horizontal and rotate 90 CW", 8, 16, {"yellow", "green", "red", "blue"}});
    }
}

TEST_CASE("A write that fails is reported and leaves nothing behind", "[image_processor][disk]") {
    TempDir dir("disk");
    const std::filesystem::path input = dir.file("photo.jpg");
    write_file(input, stb_jpeg(gradient(8, 6)));

    SECTION("The output path is a directory") {
        const std::filesystem::path output = dir.file("out.jpg");
        std::filesystem::create_directory(output);
        const auto result = ImageProcessor::process(input, output, ExifData{});
        CHECK_FALSE(result.has_value());
        CHECK(std::filesystem::is_directory(output));
        CHECK(dir.entries() == std::vector<std::string>{"out.jpg", "photo.jpg"}); /* no temporary file */
    }

    SECTION("The output directory does not exist") {
        const auto result = ImageProcessor::process(input, dir.file("missing/out.jpg"), ExifData{});
        CHECK_FALSE(result.has_value());
        CHECK_FALSE(std::filesystem::exists(dir.file("missing")));
        CHECK(dir.entries() == std::vector<std::string>{"photo.jpg"});
    }

#if !defined(_WIN32)
    SECTION("The disk is full: a write the file system refuses is an error, not a short file") {
        /* No mount in a unit test. RLIMIT_FSIZE makes every byte past the limit fail with
           EFBIG, which is what a full disk does at the same point of the write. */
        const FileSizeLimit limit(100);
        const std::filesystem::path output = dir.file("IMG_0001.jpg");
        const auto result = ImageProcessor::process(input, output, ExifData{});
        INFO(describe(result));
        CHECK_FALSE(result.has_value());
        CHECK_FALSE(std::filesystem::exists(output));                  /* no truncated JPEG */
        CHECK(dir.entries() == std::vector<std::string>{"photo.jpg"}); /* no temporary file */
    }
#endif
}

namespace {

/* Pixel noise, so that the encoder quality shows in the file size. */
Image noise(int width, int height) {
    std::uint32_t state = 987654321;
    const auto next_byte = [&state] {
        state = state * 1103515245 + 12345;
        return static_cast<std::uint8_t>(state >> 16);
    };
    Image image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    for (std::size_t index = 0; index < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U;
         ++index) {
        image.data.push_back(next_byte());
    }
    return image;
}

std::string pixels_as_letters(const Image& image) {
    std::string letters;
    for (std::size_t pixel = 0; pixel < image.data.size(); pixel += 3) {
        letters += static_cast<char>('A' + image.data[pixel] - 1);
    }
    return letters;
}

} // namespace

TEST_CASE("apply_exif_orientation moves every pixel the way the eight EXIF values describe",
          "[image_processor][orientation]") {
    /* The stored image, top row first, one number per pixel:
         A B C
         D E F   */
    const auto stored = [] {
        Image image;
        image.width = 3;
        image.height = 2;
        image.channels = 3;
        for (std::uint8_t letter = 1; letter <= 6; ++letter) {
            image.data.insert(image.data.end(), 3, letter);
        }
        return image;
    }();

    /* The upright rows for every value, worked out by hand from the EXIF definitions
       ("0th row at the top, 0th column at the left" and their seven alternatives). */
    struct Layout {
        std::uint16_t orientation;
        const char* meaning;
        int width;
        int height;
        std::string upright_rows;
    };
    const std::vector<Layout> layouts{
        {1, "as stored", 3, 2, "ABCDEF"},
        {2, "mirror horizontal", 3, 2, "CBAFED"},
        {3, "rotate 180", 3, 2, "FEDCBA"},
        {4, "mirror vertical", 3, 2, "DEFABC"},
        {5, "mirror horizontal and rotate 270 CW", 2, 3, "ADBECF"},
        {6, "rotate 90 CW", 2, 3, "DAEBFC"},
        {7, "mirror horizontal and rotate 90 CW", 2, 3, "FCEBDA"},
        {8, "rotate 270 CW", 2, 3, "CFBEAD"},
    };
    for (const Layout& layout : layouts) {
        INFO(std::format("orientation {} ({})", layout.orientation, layout.meaning));
        Image image = stored;
        image.apply_exif_orientation(layout.orientation);
        CHECK(image.width == layout.width);
        CHECK(image.height == layout.height);
        CHECK(image.exif_orientation == 1);
        CHECK(image.is_valid());
        CHECK(pixels_as_letters(image) == layout.upright_rows);
    }

    SECTION("values outside 1 to 8 leave the pixels alone") {
        for (const std::uint16_t not_an_orientation : {std::uint16_t{0}, std::uint16_t{9}, std::uint16_t{65535}}) {
            Image image = stored;
            image.apply_exif_orientation(not_an_orientation);
            CHECK(pixels_as_letters(image) == "ABCDEF");
            CHECK(image.width == 3);
            CHECK(image.height == 2);
        }
    }
}

TEST_CASE("ImageIO::load reports what a JPEG carries and nothing for the other formats", "[image_processor]") {
    TempDir dir("load");
    const std::vector<std::uint8_t> stored = stb_jpeg(quadrants(16, 8));
    std::vector<std::uint8_t> profile(1000, 0x5A);

    const auto load = [&](std::string_view name, const std::vector<std::uint8_t>& bytes) {
        write_file(dir.file(name), bytes);
        return ImageIO::load(dir.file(name));
    };

    SECTION("a JPEG with an orientation and a profile") {
        const auto image = load("a.jpg", with_icc_profile(with_orientation(stored, 6), profile, 400));
        REQUIRE(image.has_value());
        CHECK(image->width == 16); /* the pixels are still stored, not rotated */
        CHECK(image->height == 8);
        CHECK(image->channels == 3);
        CHECK(image->is_valid());
        CHECK(image->exif_orientation == 6);
        CHECK(image->icc_profile == profile);
    }

    SECTION("a big-endian EXIF block is read as well") {
        const auto image = load("be.jpg", with_orientation(stored, 8, false));
        REQUIRE(image.has_value());
        CHECK(image->exif_orientation == 8);
    }

    SECTION("a JPEG without EXIF has no orientation and no profile") {
        const auto image = load("plain.jpg", stored);
        REQUIRE(image.has_value());
        CHECK(image->exif_orientation == 0);
        CHECK(image->icc_profile.empty());
    }

    SECTION("a PNG has neither") {
        const auto image = load("p.png", stb_png(quadrants(16, 8)));
        REQUIRE(image.has_value());
        CHECK(image->exif_orientation == 0);
        CHECK(image->icc_profile.empty());
    }

    SECTION("a missing or empty file is an error") {
        CHECK_FALSE(ImageIO::load(dir.file("missing.jpg")).has_value());
        CHECK_FALSE(load("empty.jpg", {}).has_value());
    }
}

TEST_CASE("The ICC profile of a JPEG source is carried over to the output", "[image_processor]") {
    TempDir dir("icc");
    std::vector<std::uint8_t> profile(1000);
    for (std::size_t index = 0; index < profile.size(); ++index) {
        profile[index] = static_cast<std::uint8_t>(index * 7 + index / 250);
    }
    const ExifData exif;

    SECTION("behind JFIF and EXIF, byte for byte") {
        const std::vector<std::uint8_t> with_profile = with_icc_profile(stb_jpeg(quadrants(16, 8)), profile, 400);
        const Decoded output = process_and_decode(dir, "photo.jpg", with_profile, exif);
        CHECK(icc_profile_of(output.bytes) == profile); /* read by the test's own reader */
        CHECK(MetadataIO::read_jpeg_metadata(output.bytes).icc_profile == profile);
        const std::vector<Segment> segments = jpeg_segments(output.bytes);
        REQUIRE(segments.size() >= 4);
        CHECK(segments[0].marker == 0xE0); /* JFIF, written by stb_image_write */
        CHECK(segments[1].marker == 0xE1); /* EXIF */
        CHECK(segments[2].marker == 0xE2); /* one segment is enough for this profile */
        CHECK(has_prefix(segments[2].payload, "ICC_PROFILE\0", 12));
        CHECK(segments[2].payload.size() == profile.size() + 14);
        CHECK(segments[2].payload[12] == 1); /* sequence 1 of 1 */
        CHECK(segments[2].payload[13] == 1);
        CHECK(segments[3].marker == 0xDB); /* then the image data itself */

        /* The output is upright, so its own orientation is 1 and the EXIF describes the stored pixels. */
        const ExifReader reader = ExifReader::from_jpeg(output.bytes);
        const auto ifd0 = reader.read_ifd(8);
        REQUIRE(ifd0.has_value());
        REQUIRE(ifd0->find(TAG_ORIENTATION) != nullptr);
        CHECK(reader.u16(ifd0->find(TAG_ORIENTATION)->bytes) == 1);
        const ExifIfd exif_ifd = exif_ifd_of(output.bytes);
        REQUIRE(exif_ifd.find(TAG_PIXEL_X_DIMENSION) != nullptr);
        REQUIRE(exif_ifd.find(TAG_PIXEL_Y_DIMENSION) != nullptr);
        CHECK(reader.u32(exif_ifd.find(TAG_PIXEL_X_DIMENSION)->bytes) == static_cast<std::uint32_t>(output.width));
        CHECK(reader.u32(exif_ifd.find(TAG_PIXEL_Y_DIMENSION)->bytes) == static_cast<std::uint32_t>(output.height));
    }

    SECTION("processing an output again keeps the profile and does not rotate a second time") {
        const std::vector<std::uint8_t> rotated =
            with_icc_profile(with_orientation(stb_jpeg(quadrants(16, 8)), 6), profile, 400);
        const Decoded first = process_and_decode(dir, "first.jpg", rotated, exif);
        CHECK(first.width == 8);
        write_file(dir.file("second.jpg"), first.bytes);
        const Decoded second = process_and_decode(dir, "second.jpg", first.bytes, exif);
        CHECK(second.width == first.width);
        CHECK(second.height == first.height);
        CHECK(quadrant_colours(second) == quadrant_colours(first));
        CHECK(icc_profile_of(second.bytes) == profile);
    }

    SECTION("a large profile is split the way the reader expects") {
        std::vector<std::uint8_t> large(70000);
        for (std::size_t index = 0; index < large.size(); ++index) {
            large[index] = static_cast<std::uint8_t>(index * 3 + index / 97);
        }
        const std::vector<std::uint8_t> with_large = with_icc_profile(stb_jpeg(quadrants(16, 8)), large, 60000);
        const Decoded output = process_and_decode(dir, "big.jpg", with_large, exif);
        CHECK(icc_profile_of(output.bytes) == large);
        CHECK(app_payloads(output.bytes, 0xE2, "ICC_PROFILE\0", 12).size() == 2);
    }

    SECTION("a source without a profile produces no ICC segment") {
        const Decoded output = process_and_decode(dir, "plain.jpg", stb_jpeg(quadrants(16, 8)), exif);
        CHECK(app_payloads(output.bytes, 0xE2, "ICC_PROFILE\0", 12).empty());
    }
}

TEST_CASE("jpeg_quality sets the encoder quality and is clamped to 1 to 100", "[image_processor]") {
    TempDir dir("quality");
    write_file(dir.file("noise.png"), stb_png(noise(64, 64)));
    const ExifData exif;

    const auto size_at = [&](int quality, std::string_view name) {
        const std::filesystem::path output = dir.file(name);
        const auto result = ImageProcessor::process(dir.file("noise.png"), output, exif, quality);
        INFO(describe(result));
        REQUIRE(result.has_value());
        const Decoded decoded = decode(read_file(output));
        CHECK(decoded.width == 64);
        return decoded.bytes.size();
    };

    const std::size_t at_100 = size_at(100, "q100.jpg");
    const std::size_t at_95 = size_at(95, "q95.jpg");
    const std::size_t at_50 = size_at(50, "q50.jpg");
    const std::size_t at_20 = size_at(20, "q20.jpg");
    CHECK(at_20 < at_50);
    CHECK(at_50 < at_95);
    CHECK(at_95 <= at_100);
    CHECK(size_at(0, "q0.jpg") == size_at(1, "q1.jpg")); /* below the range: 1 */
    CHECK(size_at(1000, "q1000.jpg") == at_100);         /* above the range: 100 */
    CHECK(dir.entries().size() == 8);                    /* no temporary files */
}

TEST_CASE("An existing output is replaced only by a complete file", "[image_processor][disk]") {
    TempDir dir("replace");
    const std::filesystem::path input = dir.file("photo.jpg");
    write_file(input, stb_jpeg(quadrants(16, 8)));
    const std::filesystem::path output = dir.file("IMG_0001.jpg");

    SECTION("a complete new file takes the place of the old one") {
        const std::vector<std::uint8_t> previous{1, 2, 3};
        write_file(output, previous);
        const auto result = ImageProcessor::process(input, output, ExifData{});
        INFO(describe(result));
        REQUIRE(result.has_value());
        const std::vector<std::uint8_t> written = read_file(output);
        CHECK(written != previous);
        CHECK(decode(written).width == 16);
        CHECK(dir.entries() == std::vector<std::string>{"IMG_0001.jpg", "photo.jpg"});
    }

#if !defined(_WIN32)
    SECTION("when the new file cannot be written the old one stays as it was") {
        const std::vector<std::uint8_t> previous{4, 5, 6, 7};
        write_file(output, previous);
        const FileSizeLimit limit(100);
        const auto result = ImageProcessor::process(input, output, ExifData{});
        INFO(describe(result));
        CHECK_FALSE(result.has_value());
        CHECK(read_file(output) == previous);
        CHECK(dir.entries() == std::vector<std::string>{"IMG_0001.jpg", "photo.jpg"});
    }
#endif

    SECTION("input and output may be the same file") {
        const std::filesystem::path both = dir.file("both.png");
        write_file(both, stb_png(quadrants(16, 8)));
        const auto result = ImageProcessor::process(both, both, ExifData{});
        INFO(describe(result));
        REQUIRE(result.has_value());
        const Decoded decoded = decode(read_file(both));
        CHECK(decoded.width == 16);
        CHECK(decoded.height == 8);
        CHECK(dir.entries() == std::vector<std::string>{"both.png", "photo.jpg"});
    }
}

TEST_CASE("write_file_atomically leaves neither a partial nor a temporary file", "[io]") {
    TempDir dir("atomic");
    const std::vector<std::uint8_t> data(200000, 0x11); /* larger than the stream buffer */

    SECTION("a new file is written whole and an old one is replaced") {
        REQUIRE(write_file_atomically(dir.file("out.bin"), data).has_value());
        CHECK(read_file(dir.file("out.bin")) == data);
        REQUIRE(write_file_atomically(dir.file("out.bin"), std::vector<std::uint8_t>{9}).has_value());
        CHECK(read_file(dir.file("out.bin")) == std::vector<std::uint8_t>{9});
        CHECK(dir.entries() == std::vector<std::string>{"out.bin"});
    }

    SECTION("a directory in the way") {
        std::filesystem::create_directory(dir.file("out.bin"));
        CHECK_FALSE(write_file_atomically(dir.file("out.bin"), data).has_value());
        CHECK(std::filesystem::is_directory(dir.file("out.bin")));
        CHECK(dir.entries() == std::vector<std::string>{"out.bin"});
    }

    SECTION("a missing directory") {
        CHECK_FALSE(write_file_atomically(dir.file("missing/out.bin"), data).has_value());
        CHECK_FALSE(std::filesystem::exists(dir.file("missing")));
        CHECK(dir.entries().empty());
    }

#if !defined(_WIN32)
    SECTION("a full disk") {
        REQUIRE(write_file_atomically(dir.file("out.bin"), std::vector<std::uint8_t>{1}).has_value());
        const FileSizeLimit limit(100);
        CHECK_FALSE(write_file_atomically(dir.file("out.bin"), data).has_value());
        CHECK(read_file(dir.file("out.bin")) == std::vector<std::uint8_t>{1});
        CHECK(dir.entries() == std::vector<std::string>{"out.bin"});
    }
#endif

    SECTION("threads writing into one directory pick distinct temporary files") {
        std::atomic<unsigned> failures{0};
        std::vector<std::thread> writers;
        for (unsigned index = 0; index < 8; ++index) {
            writers.emplace_back([&, index] {
                if (!write_file_atomically(dir.file(std::format("out-{}.bin", index)), data)) {
                    ++failures;
                }
            });
        }
        for (std::thread& writer : writers) {
            writer.join();
        }
        CHECK(failures == 0);
        CHECK(dir.entries().size() == 8);
        for (unsigned index = 0; index < 8; ++index) {
            CHECK(read_file(dir.file(std::format("out-{}.bin", index))) == data);
        }
    }
}

TEST_CASE("ImageIO encoders refuse what they cannot write", "[io]") {
    TempDir dir("encoders");

    SECTION("image data that does not match the dimensions") {
        Image broken;
        broken.width = 4;
        broken.height = 4;
        broken.channels = 3;
        broken.data = {1, 2, 3};
        CHECK_FALSE(broken.is_valid());
        CHECK_FALSE(ImageIO::encode_jpeg(broken).has_value());
        CHECK_FALSE(ImageIO::save_jpeg(broken, dir.file("a.jpg")).has_value());
        CHECK_FALSE(ImageIO::save_png(broken, dir.file("a.png")).has_value());
        CHECK(dir.entries().empty());
    }

    SECTION("an image without data or with an impossible channel count") {
        Image nothing;
        CHECK_FALSE(ImageIO::encode_jpeg(nothing).has_value());
        Image too_many;
        too_many.width = 1;
        too_many.height = 1;
        too_many.channels = 5;
        too_many.data.assign(5, 1);
        CHECK(too_many.is_valid());
        CHECK_FALSE(ImageIO::encode_jpeg(too_many).has_value());
        Image rgba;
        rgba.width = 2;
        rgba.height = 2;
        rgba.channels = 4; /* the alpha channel is dropped, as stb_image_write does */
        rgba.data.assign(16, 0x40);
        REQUIRE(ImageIO::encode_jpeg(rgba).has_value());
        CHECK(decode(*ImageIO::encode_jpeg(rgba)).width == 2);
        REQUIRE(ImageIO::save_png(rgba, dir.file("rgba.png")).has_value());
        CHECK(decode(read_file(dir.file("rgba.png"))).width == 2);
    }

    SECTION("PNG is lossless and grey JPEG works") {
        const Image source = gradient(9, 7);
        REQUIRE(ImageIO::save_png(source, dir.file("g.png")).has_value());
        CHECK(decode(read_file(dir.file("g.png"))).data == source.data);
        Image grey = source;
        grey.channels = 1;
        grey.data.clear();
        for (std::size_t pixel = 0; pixel < 9 * 7; ++pixel) {
            grey.data.push_back(source.data[pixel * 3]);
        }
        REQUIRE(ImageIO::save_jpeg(grey, dir.file("grey.jpg")).has_value());
        CHECK(decode(read_file(dir.file("grey.jpg"))).width == 9);
    }
}
