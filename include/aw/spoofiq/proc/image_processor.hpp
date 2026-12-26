#ifndef AW_SPOOFIQ_PROC_IMAGE_PROCESSOR_HPP
#define AW_SPOOFIQ_PROC_IMAGE_PROCESSOR_HPP

#include <expected>
#include <filesystem>
#include <aw/spoofiq/core/metadata.hpp>

namespace aw::spoofiq::proc {

class ImageProcessor {
public:
    /** Convert `input` (anything stb_image decodes) into the JPEG file `output` with
        `exif_data` embedded. The source orientation is applied to the pixels, so the output
        is upright and says Orientation 1; a JPEG source keeps its ICC profile.
        `jpeg_quality` is the encoder quality (1-100, clamped). The file is written through
        a temporary file, so a failed write leaves no partial JPEG behind. */
    static std::expected<void, std::string> process(const std::filesystem::path& input,
                                                    const std::filesystem::path& output,
                                                    const core::ExifData& exif_data, int jpeg_quality = 95);
};

} // namespace aw::spoofiq::proc

#endif // AW_SPOOFIQ_PROC_IMAGE_PROCESSOR_HPP
