#include <aw/spoofiq/proc/image_processor.hpp>
#include <aw/spoofiq/io/image_io.hpp>
#include <aw/spoofiq/io/metadata_io.hpp>
#include <aw/spoofiq/logging/logger.hpp>

namespace aw::spoofiq::proc {

std::expected<void, std::string> ImageProcessor::process(const std::filesystem::path& input,
                                                         const std::filesystem::path& output,
                                                         const core::ExifData& exif_data, int jpeg_quality) {
    Logger::info("Processing: {}", input.string());

    auto loaded = io::ImageIO::load(input);
    if (!loaded) {
        Logger::error("Failed to load {}: {}", input.string(), loaded.error());
        return std::unexpected(loaded.error());
    }
    io::Image& image = *loaded;
    Logger::info("Loaded {}x{} with {} channels", image.width, image.height, image.channels);

    /* The orientation goes into the pixels, not into a tag: every viewer then shows the same
       picture without having to read EXIF. */
    image.apply_exif_orientation(image.exif_orientation);

    auto jpeg = io::ImageIO::encode_jpeg(image, jpeg_quality);
    if (!jpeg) {
        Logger::error("Failed to encode {}: {}", input.string(), jpeg.error());
        return std::unexpected(jpeg.error());
    }

    core::ExifData exif = exif_data;
    exif.orientation = 1;
    exif.pixel_x_dimension = static_cast<std::uint32_t>(image.width);
    exif.pixel_y_dimension = static_cast<std::uint32_t>(image.height);

    std::vector<uint8_t> output_bytes =
        io::MetadataIO::inject_exif_into_jpeg(*jpeg, io::MetadataIO::build_exif_blob(exif));
    if (!image.icc_profile.empty()) {
        output_bytes = io::MetadataIO::inject_icc_profile(output_bytes, image.icc_profile);
    }

    auto written = io::write_file_atomically(output, output_bytes);
    if (!written) {
        Logger::error("{}", written.error());
        return std::unexpected(written.error());
    }
    return {};
}

} // namespace aw::spoofiq::proc
