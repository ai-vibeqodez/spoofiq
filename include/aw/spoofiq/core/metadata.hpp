#ifndef AW_SPOOFIQ_CORE_METADATA_HPP
#define AW_SPOOFIQ_CORE_METADATA_HPP

#include <cstdint>
#include <string>

namespace aw::spoofiq::core {

/// EXIF metadata written into every output image (see io::MetadataIO::build_exif_blob).
struct ExifData {
    std::string make = "Apple";
    std::string model = "iPhone 16 Pro Max";
    std::string software = "18.0";

    /* EXIF has no time zone: these three tags carry local time, "YYYY:MM:DD HH:MM:SS".
       Empty means "not set". The writer stamps the processing time into `datetime` and
       copies it into the other two, so a file that carries no timestamp of its own gets
       the moment it was processed instead of one fixed date for the whole batch.
       ISO 8601 separators ("2024-09-30T14:23:45") are accepted and rewritten. */
    std::string datetime;
    std::string datetime_original;
    std::string datetime_digitized;

    /// ExifVersion, most significant byte first ("0230" = 0x30323330).
    std::uint32_t exif_version = 0x30323330;

    // Camera settings. A zero f-number, ISO speed, focal length or 35 mm equivalent omits the tag.
    float fnumber = 1.78f;
    std::uint16_t iso_speed = 50;
    float focal_length = 6.77f; // mm
    std::uint16_t focal_length_35mm = 24;
    std::string lens_make = "Apple";
    std::string lens_model = "iPhone 16 Pro Max back triple camera 6.77mm f/1.78";

    /* Size of the stored pixels in pixels (PixelXDimension / PixelYDimension); 0 omits the tags. */
    std::uint32_t pixel_x_dimension = 0;
    std::uint32_t pixel_y_dimension = 0;

    /* Orientation of the pixels the tags describe. The image pipeline rotates the decoded
       pixels to upright and writes 1; another value is only correct for pixels stored that way. */
    std::uint16_t orientation = 1;

    float latitude = 37.334722f;    // degrees (N positive, S negative)
    float longitude = -122.008889f; // degrees (E positive, W negative)
    float altitude = 10.0f;         // meters (not written)

    /* The date of the file's timestamp, "YYYY:MM:DD HH:MM:SS": the moment the three times
        above name. Empty unless the batch gives the file its time (proc::MetadataVariation
        sets all four together), because the EXIF writer stamps the others with the moment of
        processing when they are empty. It is not written as a tag. */
    std::string gps_datetime;
};

/// Video metadata for QuickTime/MP4 files.
struct VideoMetadata {
    // QuickTime atoms
    std::string name = "iPhone 16 Pro Max";            // ©nam atom
    std::string creation_date = "2024-09-30 14:23:45"; // ©day atom
    std::string software = "18.0";                     // ©too atom

    // GPS coordinates (stored as ISO 6709 string in ©xyz atom)
    float latitude = 37.334722f;
    float longitude = -122.008889f;
    float altitude = 10.0f;
};

} // namespace aw::spoofiq::core

#endif // AW_SPOOFIQ_CORE_METADATA_HPP
