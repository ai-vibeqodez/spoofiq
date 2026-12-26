#ifndef AW_SPOOFIQ_IO_IMAGE_IO_HPP
#define AW_SPOOFIQ_IO_IMAGE_IO_HPP

#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace aw::spoofiq::io {

/// In-memory image: 8-bit pixels, row by row, `channels` bytes per pixel.
struct Image {
    int width = 0;
    int height = 0;
    int channels = 0; // 1=gray, 3=RGB
    std::vector<uint8_t> data;

    /* Read from the source file by ImageIO::load. */
    /// EXIF Orientation (1–8) of the pixels in `data` as stored; 0 when the source carries none.
    std::uint16_t exif_orientation = 0;
    /// Raw ICC profile of the source; empty when it has none or when it does not describe RGB data.
    std::vector<uint8_t> icc_profile;

    [[nodiscard]] bool is_valid() const;

    /** Rotate or mirror the pixels the way the EXIF Orientation value (1–8) describes, so that
        they are upright and `exif_orientation` is 1, which is then what a file should say.
        Values outside 1 to 8 leave the image untouched. */
    void apply_exif_orientation(std::uint16_t orientation);
};

/// Image I/O operations using stb_image/stb_image_write.
class ImageIO {
public:
    /** Load image from file (supports PNG, JPG, BMP, GIF, PSD, TGA, HDR, PIC, PNM via stb_image).
        Always decodes to RGB (3 channels). A JPEG source also yields its EXIF Orientation
        and its ICC profile, when it has any. */
    static std::expected<Image, std::string> load(const std::filesystem::path& path);

    /** Encode as JPEG in memory. `quality` is clamped to 1–100. Note that stb_image_write
        keeps full chroma resolution above 90 and subsamples 2:1 at 90 and below. */
    static std::expected<std::vector<uint8_t>, std::string> encode_jpeg(const Image& image, int quality = 95);

    /// Save image as JPEG with specified quality (1-100).
    static std::expected<void, std::string> save_jpeg(const Image& image, const std::filesystem::path& output_path,
                                                      int quality = 95);

    /// Save image as PNG.
    static std::expected<void, std::string> save_png(const Image& image, const std::filesystem::path& output_path);
};

/** Write `data` to `target` so that nobody ever sees it half-written: the bytes go to a
    unique `<name>.tmp-<pid>-<counter>` file next to it, every write is checked, and only a
    complete file is renamed over `target`. On any failure the temporary file is removed and
    an error is returned; `target` keeps whatever it had before. */
std::expected<void, std::string> write_file_atomically(const std::filesystem::path& target,
                                                       std::span<const uint8_t> data);

} // namespace aw::spoofiq::io

#endif // AW_SPOOFIQ_IO_IMAGE_IO_HPP
