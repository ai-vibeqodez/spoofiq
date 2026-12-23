#include <aw/spoofiq/io/image_io.hpp>
#include <aw/spoofiq/io/metadata_io.hpp>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace aw::spoofiq::io {

namespace {

/* Reads the file through std::ifstream, which takes the path itself: on Windows that keeps
   names outside the ANSI code page working. */
std::expected<std::vector<uint8_t>, std::string> read_file_bytes(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return std::unexpected(std::format("File not found: {}", path.string()));
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return std::unexpected(
            std::format("Failed to open {}: {}", path.string(), std::generic_category().message(errno)));
    }
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) {
        return std::unexpected(
            std::format("Failed to read {}: {}", path.string(), std::generic_category().message(errno)));
    }
    return bytes;
}

/* stb_image_write hands its output to this callback. */
void append_to_vector(void* context, void* data, int size) {
    auto& out = *static_cast<std::vector<uint8_t>*>(context);
    const auto* const first = static_cast<const uint8_t*>(data);
    out.insert(out.end(), first, first + size);
}

std::expected<std::vector<uint8_t>, std::string> encode_png(const Image& image) {
    if (!image.is_valid()) {
        return std::unexpected("Invalid image data");
    }
    if (image.channels < 1 || image.channels > 4) {
        return std::unexpected(std::format("PNG output needs 1 to 4 channels, got {}", image.channels));
    }
    std::vector<uint8_t> bytes;
    const int written = stbi_write_png_to_func(append_to_vector, &bytes, image.width, image.height, image.channels,
                                               image.data.data(), image.width * image.channels);
    constexpr unsigned char PNG_SIGNATURE[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (!written || bytes.size() < sizeof(PNG_SIGNATURE) ||
        std::memcmp(bytes.data(), PNG_SIGNATURE, sizeof(PNG_SIGNATURE)) != 0) {
        return std::unexpected("Failed to encode PNG");
    }
    return bytes;
}

/* The temporary file name carries the process id, so that two processes writing into the
   same directory cannot pick the same one. */
long process_id() {
#ifdef _WIN32
    return static_cast<long>(_getpid());
#else
    return static_cast<long>(getpid());
#endif
}

std::string next_temporary_suffix() {
    static std::atomic<unsigned long> counter{0};
    const unsigned long serial = counter.fetch_add(1) + 1;
    return std::format(".tmp-{}-{}", process_id(), serial);
}

} // anonymous namespace

bool Image::is_valid() const {
    return width > 0 && height > 0 && channels > 0 &&
           data.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) *
                              static_cast<std::size_t>(channels);
}

void Image::apply_exif_orientation(std::uint16_t orientation) {
    if (orientation < 1 || orientation > 8 || !is_valid()) {
        return;
    }
    exif_orientation = 1;
    if (orientation == 1) {
        return;
    }
    const int stored_width = width;
    const int stored_height = height;
    const int pixel_size = channels;
    /* Values 5 to 8 swap the axes. */
    const int upright_width = orientation >= 5 ? stored_height : stored_width;
    const int upright_height = orientation >= 5 ? stored_width : stored_height;
    std::vector<uint8_t> upright(static_cast<std::size_t>(upright_width) * static_cast<std::size_t>(upright_height) *
                                 static_cast<std::size_t>(pixel_size));

    /* Where the pixel stored at (x, y) ends up, as "upright_x = ax * x + ay * y + offset_x" and
       "upright_y = bx * x + by * y + offset_y"; the offsets follow from the coefficients and the
       image size. stb_image delivers the rows as they are stored, top row first. */
    struct Coefficients {
        int ax;
        int ay;
        int bx;
        int by;
    };
    constexpr Coefficients COEFFICIENTS[9] = {
        {0, 0, 0, 0},    /* 0: not an orientation */
        {1, 0, 0, 1},    /* 1: as stored */
        {-1, 0, 0, 1},   /* 2: mirror horizontal */
        {-1, 0, 0, -1},  /* 3: rotate 180 */
        {1, 0, 0, -1},   /* 4: mirror vertical */
        {0, 1, 1, 0},    /* 5: mirror horizontal, rotate 270 CW */
        {0, -1, 1, 0},   /* 6: rotate 90 CW */
        {0, -1, -1, 0},  /* 7: mirror horizontal, rotate 90 CW */
        {0, 1, -1, 0},   /* 8: rotate 270 CW */
    };
    const Coefficients& coefficients = COEFFICIENTS[orientation];
    const int offset_x = (coefficients.ax < 0 ? stored_width - 1 : 0) + (coefficients.ay < 0 ? stored_height - 1 : 0);
    const int offset_y = (coefficients.bx < 0 ? stored_width - 1 : 0) + (coefficients.by < 0 ? stored_height - 1 : 0);
    const auto upright_offset = [&](int x, int y) {
        const int upright_x = coefficients.ax * x + coefficients.ay * y + offset_x;
        const int upright_y = coefficients.bx * x + coefficients.by * y + offset_y;
        return (static_cast<std::size_t>(upright_y) * static_cast<std::size_t>(upright_width) +
                static_cast<std::size_t>(upright_x)) *
               static_cast<std::size_t>(pixel_size);
    };

    for (int y = 0; y < stored_height; ++y) {
        const std::size_t row_start = static_cast<std::size_t>(y) * static_cast<std::size_t>(stored_width);
        for (int x = 0; x < stored_width; ++x) {
            const std::size_t from = (row_start + static_cast<std::size_t>(x)) * static_cast<std::size_t>(pixel_size);
            const std::size_t to = upright_offset(x, y);
            std::memcpy(upright.data() + to, data.data() + from, static_cast<std::size_t>(pixel_size));
        }
    }
    data = std::move(upright);
    width = upright_width;
    height = upright_height;
    exif_orientation = 1;
}

std::expected<Image, std::string> ImageIO::load(const std::filesystem::path& path) {
    auto bytes = read_file_bytes(path);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    if (bytes->size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::unexpected(std::format("File is too large to decode: {}", path.string()));
    }

    int width = 0;
    int height = 0;
    int source_channels = 0;
    unsigned char* decoded = stbi_load_from_memory(bytes->data(), static_cast<int>(bytes->size()),
                                                   &width, &height, &source_channels, 3);
    if (!decoded) {
        return std::unexpected(std::format("Failed to load image: {}", stbi_failure_reason()));
    }

    Image image;
    image.width = width;
    image.height = height;
    image.channels = 3;
    image.data.assign(decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    stbi_image_free(decoded);

    if (bytes->size() >= 2 && (*bytes)[0] == 0xFF && (*bytes)[1] == 0xD8) {
        JpegMetadata metadata = MetadataIO::read_jpeg_metadata(*bytes);
        image.exif_orientation = metadata.exif_orientation.value_or(0);
        image.icc_profile = std::move(metadata.icc_profile);
    }
    return image;
}

std::expected<std::vector<uint8_t>, std::string> ImageIO::encode_jpeg(const Image& image, int quality) {
    if (!image.is_valid()) {
        return std::unexpected("Invalid image data");
    }
    /* stb_image_write always writes Y, Cb, Cr: grey is replicated and an alpha channel is dropped. */
    if (image.channels > 4) {
        return std::unexpected(std::format("JPEG output needs 1 to 4 channels, got {}", image.channels));
    }
    std::vector<uint8_t> bytes;
    const int written = stbi_write_jpg_to_func(append_to_vector, &bytes, image.width, image.height, image.channels,
                                               image.data.data(), std::clamp(quality, 1, 100));
    const bool complete = bytes.size() >= 4 && bytes.front() == 0xFF && bytes[1] == 0xD8 &&
                          bytes[bytes.size() - 2] == 0xFF && bytes.back() == 0xD9;
    if (!written || !complete) {
        return std::unexpected("Failed to encode JPEG");
    }
    return bytes;
}

std::expected<void, std::string> ImageIO::save_jpeg(
    const Image& image,
    const std::filesystem::path& output_path,
    int quality) {
    auto bytes = encode_jpeg(image, quality);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return write_file_atomically(output_path, *bytes);
}

std::expected<void, std::string> ImageIO::save_png(
    const Image& image,
    const std::filesystem::path& output_path) {
    auto bytes = encode_png(image);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return write_file_atomically(output_path, *bytes);
}

std::expected<void, std::string> write_file_atomically(
    const std::filesystem::path& target,
    std::span<const uint8_t> data) {
    /* The temporary file lives in the target's directory, so the final rename stays on one file system. */
    std::filesystem::path temporary;
    for (int attempt = 0; attempt < 100 && temporary.empty(); ++attempt) {
        std::filesystem::path name = target.filename();
        name += next_temporary_suffix();
        const std::filesystem::path candidate = target.parent_path() / name;
        std::error_code error;
        if (!std::filesystem::exists(candidate, error)) {
            temporary = candidate;
        }
    }
    if (temporary.empty()) {
        return std::unexpected(std::format("No free temporary file name next to {}", target.string()));
    }

    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    const auto fail = [&](const char* step, int error) {
        file.close(); /* Windows refuses to delete an open file */
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return std::expected<void, std::string>(std::unexpected(std::format(
            "Failed to write {} ({}): {}", target.string(), step, std::generic_category().message(error))));
    };
    if (!file.is_open()) {
        return fail("cannot create temporary file", errno);
    }
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    file.flush(); /* reaches the file system, so a full disk answers here with ENOSPC */
    if (!file) {
        return fail("write", errno);
    }
    file.close();
    if (file.fail()) {
        return fail("close", errno);
    }

    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return std::unexpected(std::format("Failed to move {} to {}: {}", temporary.string(), target.string(),
                                           error.message()));
    }
    return {};
}

} // namespace aw::spoofiq::io
