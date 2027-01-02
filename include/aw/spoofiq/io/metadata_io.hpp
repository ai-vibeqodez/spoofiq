#ifndef AW_SPOOFIQ_IO_METADATA_IO_HPP
#define AW_SPOOFIQ_IO_METADATA_IO_HPP

#include <aw/spoofiq/core/metadata.hpp>
#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aw::spoofiq::io {

/* EXIF and ICC metadata of JPEG files: the TIFF/EXIF writer used for every output image,
   and the reader for the two things the pipeline carries over from a source JPEG
   (EXIF Orientation and the embedded ICC profile). */

/** One marker segment of a JPEG. [start, end) is its byte range in the file, marker and
    length included; `payload` excludes both and is empty for standalone markers (RSTn, SOI). */
struct JpegSegment {
    std::uint8_t marker = 0;
    std::size_t start = 0;
    std::size_t end = 0;
    std::span<const std::uint8_t> payload;
};

/// What the image pipeline carries over from a source JPEG.
struct JpegMetadata {
    /// EXIF Orientation (1–8); nullopt when the file has no usable Orientation tag.
    std::optional<std::uint16_t> exif_orientation;
    /// Raw ICC profile; empty when the source has none or it does not describe RGB pixels.
    std::vector<std::uint8_t> icc_profile;
};

/// Low-level EXIF and QuickTime atom manipulation.
class MetadataIO {
public:
    /** Build the payload of an EXIF APP1 segment: "Exif\0\0" followed by a little-endian
        TIFF block with IFD0 (Make, Model, Orientation, Software, DateTime), an Exif IFD
        (ExifVersion, times, FNumber, ISO, FocalLength, 35 mm equivalent, lens, pixel size)
        and a GPS IFD (version, latitude/longitude with their references). Every offset
        stays inside the block and the entries of each IFD are sorted by tag.
        Tags whose value is unset (empty string, 0, out of range) are left out. */
    static std::vector<uint8_t> build_exif_blob(const core::ExifData& exif_data);

    /** Write `exif_blob` (the result of build_exif_blob) into a JPEG as its APP1 segment.
        An EXIF APP1 that is already there is replaced; the new segment goes right after SOI,
        behind a leading JFIF APP0. Anything that is not a JPEG is returned unchanged. */
    static std::vector<uint8_t> inject_exif_into_jpeg(const std::vector<uint8_t>& jpeg_data,
                                                      const std::vector<uint8_t>& exif_blob);

    /** Write an ICC profile into a JPEG as APP2 "ICC_PROFILE" segments, replacing any that
        are already there. They follow a leading JFIF APP0 and a leading EXIF APP1.
        A JPEG is returned unchanged when `icc_profile` is empty or larger than 255 segments. */
    static std::vector<uint8_t> inject_icc_profile(const std::vector<uint8_t>& jpeg_data,
                                                   std::span<const std::uint8_t> icc_profile);

    /** Marker segments of a JPEG up to the start of the scan, in file order. Empty for
        anything that does not start with SOI; stops early when the structure is malformed. */
    static std::vector<JpegSegment> read_segments(std::span<const std::uint8_t> jpeg_data);

    /** Read the Orientation tag and the ICC profile of a JPEG. Malformed input yields the
        parts that could be read and nothing else, never a crash. */
    static JpegMetadata read_jpeg_metadata(std::span<const std::uint8_t> jpeg_data);

    /** `moment` as the EXIF tags spell a time: "YYYY:MM:DD HH:MM:SS" on the clock of this
        time zone (EXIF has no zone; the OffsetTime tags carry it). */
    static std::string format_local_datetime(std::time_t moment);

    /** The moment a timestamp names, read on the clock of this time zone. Accepts the EXIF
        spelling and the ISO 8601 one ("2024-09-30T14:23:45"), each with or without a zone
        suffix after the seconds. Anything else is nullopt: another shape, a time that does
        not exist (February 30th, the gap of a change to summer time), or one before 1970,
        which every platform does not read the same way. */
    static std::optional<std::time_t> parse_local_datetime(std::string_view text);
};

} // namespace aw::spoofiq::io

#endif // AW_SPOOFIQ_IO_METADATA_IO_HPP
