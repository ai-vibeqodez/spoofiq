#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/io/metadata_io.hpp>

#include <ctime>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "exif_test_parser.hpp"

using aw::spoofiq::core::ExifData;
using aw::spoofiq::io::JpegMetadata;
using aw::spoofiq::io::MetadataIO;
using namespace spoofiq_test;

namespace {

/* The default preset of ConfigManager::create_defaults(), copied field by field into
   ExifData the way BatchOrchestrator::process_file does. */
ExifData default_preset_exif() {
    const aw::spoofiq::DevicePreset preset{
        "iphone_16_pro_max",
        "iPhone 16 Pro Max",
        "Apple",
        "iPhone 16 Pro Max",
        "iOS 18.1",
        "Main: \xC6\x92/1.78 mm; Ultra Wide: \xC6\x92/2.2 mm; Telephoto: \xC6\x92/2.8 mm",
        6.77f,
        24.0f,
        1.78f,
        50,
        37.3349,
        -122.0090};
    ExifData exif;
    exif.make = preset.make;
    exif.model = preset.model;
    exif.software = preset.software;
    exif.lens_model = preset.lens_model;
    exif.focal_length = preset.focal_length;
    exif.fnumber = preset.f_number;
    exif.iso_speed = static_cast<std::uint16_t>(preset.iso);
    exif.latitude = static_cast<float>(preset.base_latitude);
    exif.longitude = static_cast<float>(preset.base_longitude);
    return exif;
}

const ExifEntry& entry_of(const ExifIfd& ifd, std::uint16_t tag) {
    const ExifEntry* entry = ifd.find(tag);
    if (!entry) {
        FAIL(std::format("no entry for tag 0x{:04X}", tag));
    }
    return *entry;
}

/* Follows an IFD pointer (ExifIFD or GPS) and fails unless it leads to a directory that lies
   completely inside the block: a pointer past the end of the block is a dangling one. */
ExifIfd follow_pointer(const ExifReader& reader, const ExifIfd& ifd0, std::uint16_t tag) {
    const ExifEntry& pointer = entry_of(ifd0, tag);
    CHECK(pointer.type == TIFF_LONG);
    CHECK(pointer.count == 1);
    const std::uint32_t target = reader.u32(pointer.bytes);
    INFO(std::format("pointer 0x{:04X} leads to offset {} of a block that is {} bytes long", tag, target,
                     reader.tiff_size()));
    REQUIRE(reader.contains(target, 2));
    const auto ifd = reader.read_ifd(target);
    REQUIRE(ifd.has_value());
    return *ifd;
}

void expect_ascii(const ExifIfd& ifd, std::uint16_t tag, const std::string& text) {
    const ExifEntry& entry = entry_of(ifd, tag);
    INFO(std::format("tag 0x{:04X}", tag));
    CHECK(entry.type == TIFF_ASCII);
    CHECK(entry.count == text.size() + 1);
    CHECK(entry.bytes.size() == text.size() + 1);
    CHECK(entry.bytes.back() == 0); /* NUL-terminated */
    CHECK(ExifReader::ascii(entry) == text);
}

void expect_short(const ExifReader& reader, const ExifIfd& ifd, std::uint16_t tag, std::uint16_t value) {
    const ExifEntry& entry = entry_of(ifd, tag);
    INFO(std::format("tag 0x{:04X}", tag));
    CHECK(entry.type == TIFF_SHORT);
    CHECK(entry.count == 1);
    CHECK(reader.u16(entry.bytes) == value);
}

void expect_rational(const ExifReader& reader, const ExifIfd& ifd, std::uint16_t tag, double value) {
    const ExifEntry& entry = entry_of(ifd, tag);
    INFO(std::format("tag 0x{:04X}", tag));
    CHECK(entry.type == TIFF_RATIONAL);
    CHECK(entry.count == 1);
    CHECK(reader.denominator(entry) != 0);
    CHECK(reader.rational(entry) == Catch::Approx(value).margin(0.0005));
}

/* "YYYY:MM:DD HH:MM:SS" */
bool looks_like_exif_datetime(const std::string& text) {
    if (text.size() != 19) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool separator = i == 4 || i == 7 || i == 10 || i == 13 || i == 16;
        if (separator ? text[i] != (i == 10 ? ' ' : ':') : (text[i] < '0' || text[i] > '9')) {
            return false;
        }
    }
    return true;
}

std::string repeated(std::size_t times, std::string_view piece) {
    std::string text;
    for (std::size_t index = 0; index < times; ++index) {
        text += piece;
    }
    return text;
}

/* "Exif\0\0" plus TIFF block of `exif`, parsed into its first two directories. */
struct Parsed {
    std::vector<std::uint8_t> blob;
    std::optional<ExifReader> reader;
    std::optional<ExifIfd> ifd0;
    std::optional<ExifIfd> exif_ifd;
};

Parsed parse(const ExifData& exif) {
    Parsed parsed;
    parsed.blob = MetadataIO::build_exif_blob(exif);
    parsed.reader.emplace(ExifReader::from_blob(parsed.blob));
    parsed.ifd0 = parsed.reader->read_ifd(8);
    REQUIRE(parsed.ifd0.has_value());
    parsed.exif_ifd = follow_pointer(*parsed.reader, *parsed.ifd0, TAG_EXIF_IFD_POINTER);
    return parsed;
}

/* "+07:00", "-05:30" */
bool looks_like_utc_offset(const std::string& text) {
    const auto digits = [](const std::string& part) {
        return std::all_of(part.begin(), part.end(),
                           [](char character) { return character >= '0' && character <= '9'; });
    };
    return text.size() == 6 && (text[0] == '+' || text[0] == '-') && text[3] == ':' && digits(text.substr(1, 2)) &&
           digits(text.substr(4, 2));
}

/* Seconds since the epoch of a wall-clock time read as if it were UTC ("days_from_civil"
   by Howard Hinnant), minus its UTC offset: the moment the timestamp names. */
std::int64_t as_utc(const std::string& local, const std::string& offset) {
    const auto number = [](const std::string& text, std::size_t at, std::size_t count) {
        return std::stoll(text.substr(at, count));
    };
    const std::int64_t month = number(local, 5, 2);
    std::int64_t year = number(local, 0, 4) - (month <= 2 ? 1 : 0);
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const std::int64_t year_of_era = year - era * 400;
    const std::int64_t day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + number(local, 8, 2) - 1;
    const std::int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    const std::int64_t days = era * 146097 + day_of_era - 719468;
    const std::int64_t seconds =
        days * 86400 + number(local, 11, 2) * 3600 + number(local, 14, 2) * 60 + number(local, 17, 2);
    const std::int64_t offset_seconds = number(offset, 1, 2) * 3600 + number(offset, 4, 2) * 60;
    return seconds - (offset[0] == '-' ? -offset_seconds : offset_seconds);
}

/* Every value that does not sit inside its entry starts on an even offset, as TIFF asks. */
void expect_aligned_values(const ExifIfd& ifd) {
    for (const ExifEntry& entry : ifd.entries) {
        if (!entry.stored_inline) {
            INFO(std::format("tag 0x{:04X} lies at offset {}", entry.tag, entry.offset));
            CHECK(entry.offset % 2 == 0);
        }
    }
}

} // namespace

TEST_CASE("EXIF blob of the default preset is a complete TIFF block", "[exif][metadata_io]") {
    const ExifData exif = default_preset_exif();
    const std::vector<std::uint8_t> blob = MetadataIO::build_exif_blob(exif);
    const ExifReader reader = ExifReader::from_blob(blob); /* throws when the "Exif\0\0" header is missing */

    CHECK(reader.byte_order() == "II"); /* little-endian */
    CHECK(reader.block_u16(2) == 42);   /* TIFF magic */
    CHECK(reader.block_u32(4) == 8);    /* IFD0 follows the header directly */

    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    CHECK(ifd0->sorted_by_tag());
    CHECK(ifd0->next_ifd == 0); /* no thumbnail directory */
    expect_aligned_values(*ifd0);

    SECTION("IFD0 names the camera and points at the Exif and GPS directories") {
        expect_ascii(*ifd0, TAG_MAKE, "Apple");
        expect_ascii(*ifd0, TAG_MODEL, "iPhone 16 Pro Max");
        expect_short(reader, *ifd0, TAG_ORIENTATION, 1);
        expect_ascii(*ifd0, TAG_SOFTWARE, "iOS 18.1");
        const ExifEntry& datetime = entry_of(*ifd0, TAG_DATETIME);
        CHECK(datetime.type == TIFF_ASCII);
        CHECK(looks_like_exif_datetime(ExifReader::ascii(datetime)));
        CHECK(ifd0->entries.size() == 7);
    }

    SECTION("Exif IFD carries exposure, times and lens") {
        const ExifIfd exif_ifd = follow_pointer(reader, *ifd0, TAG_EXIF_IFD_POINTER);
        CHECK(exif_ifd.sorted_by_tag());
        CHECK(exif_ifd.next_ifd == 0);
        expect_aligned_values(exif_ifd);
        expect_rational(reader, exif_ifd, TAG_FNUMBER, 1.78);
        expect_short(reader, exif_ifd, TAG_ISO_SPEED_RATINGS, 50);
        expect_rational(reader, exif_ifd, TAG_FOCAL_LENGTH, 6.77);
        const ExifEntry& original = entry_of(exif_ifd, TAG_DATETIME_ORIGINAL);
        const ExifEntry& digitized = entry_of(exif_ifd, TAG_DATETIME_DIGITIZED);
        CHECK(looks_like_exif_datetime(ExifReader::ascii(original)));
        CHECK(looks_like_exif_datetime(ExifReader::ascii(digitized)));
        expect_ascii(exif_ifd, TAG_LENS_MODEL,
                     "Main: \xC6\x92/1.78 mm; Ultra Wide: \xC6\x92/2.2 mm; Telephoto: \xC6\x92/2.8 mm");
    }

    SECTION("GPS IFD carries the position with its references") {
        const ExifIfd gps_ifd = follow_pointer(reader, *ifd0, TAG_GPS_IFD_POINTER);
        CHECK(gps_ifd.sorted_by_tag());
        CHECK(gps_ifd.next_ifd == 0);
        expect_aligned_values(gps_ifd);

        const ExifEntry& version = entry_of(gps_ifd, TAG_GPS_VERSION_ID);
        CHECK(version.type == TIFF_BYTE);
        CHECK((version.bytes == std::vector<std::uint8_t>{2, 3, 0, 0}));

        expect_ascii(gps_ifd, TAG_GPS_LATITUDE_REF, "N");
        const ExifEntry& latitude = entry_of(gps_ifd, TAG_GPS_LATITUDE);
        CHECK(latitude.type == TIFF_RATIONAL);
        CHECK(latitude.count == 3);
        CHECK(reader.rational(latitude, 0) == Catch::Approx(37.0));
        CHECK(reader.rational(latitude, 1) == Catch::Approx(20.0));
        CHECK(reader.rational(latitude, 2) == Catch::Approx(5.64).margin(0.01));

        expect_ascii(gps_ifd, TAG_GPS_LONGITUDE_REF, "W");
        const ExifEntry& longitude = entry_of(gps_ifd, TAG_GPS_LONGITUDE);
        CHECK(longitude.type == TIFF_RATIONAL);
        CHECK(longitude.count == 3);
        CHECK(reader.rational(longitude, 0) == Catch::Approx(122.0));
        CHECK(reader.rational(longitude, 1) == Catch::Approx(0.0));
        CHECK(reader.rational(longitude, 2) == Catch::Approx(32.4).margin(0.01));

        /* Degrees, minutes and seconds add up to the preset's coordinates again. */
        const auto decimal = [&](const ExifEntry& entry) {
            return reader.rational(entry, 0) + reader.rational(entry, 1) / 60.0 + reader.rational(entry, 2) / 3600.0;
        };
        CHECK(decimal(latitude) == Catch::Approx(37.3349).margin(1e-6));
        CHECK(decimal(longitude) == Catch::Approx(122.0090).margin(1e-6));
    }
}

TEST_CASE("EXIF times: unset means the moment of processing, a given one is written as given", "[exif][metadata_io]") {
    struct Times {
        std::string taken;
        std::string original;
        std::string digitized;
        std::string offset; /* OffsetTimeOriginal, "+07:00" */
    };
    const auto times_of = [](const ExifData& exif) {
        const Parsed parsed = parse(exif);
        return Times{ExifReader::ascii(entry_of(*parsed.ifd0, TAG_DATETIME)),
                     ExifReader::ascii(entry_of(*parsed.exif_ifd, TAG_DATETIME_ORIGINAL)),
                     ExifReader::ascii(entry_of(*parsed.exif_ifd, TAG_DATETIME_DIGITIZED)),
                     ExifReader::ascii(entry_of(*parsed.exif_ifd, TAG_OFFSET_TIME_ORIGINAL))};
    };

    SECTION("ExifData carries no timestamp: all three tags carry now, with the UTC offset") {
        const ExifData exif; /* the defaults leave the three times empty */
        const std::int64_t before = std::time(nullptr);
        const Times times = times_of(exif);
        const std::int64_t after = std::time(nullptr);

        CHECK(times.original == times.taken);
        CHECK(times.digitized == times.taken);
        CHECK(looks_like_exif_datetime(times.taken));
        CHECK(looks_like_utc_offset(times.offset));
        /* The local time minus its offset is the moment itself. */
        const std::int64_t stamped = as_utc(times.taken, times.offset);
        CHECK(stamped >= before - 2);
        CHECK(stamped <= after + 2);
    }

    SECTION("a given datetime is written as given and copied to the other two") {
        ExifData exif;
        exif.datetime = "2020:02:29 23:59:59";
        const Times times = times_of(exif);
        CHECK(times.taken == "2020:02:29 23:59:59");
        CHECK(times.original == "2020:02:29 23:59:59");
        CHECK(times.digitized == "2020:02:29 23:59:59");
        CHECK(looks_like_utc_offset(times.offset));
    }

    SECTION("each of the three can be set on its own") {
        ExifData exif;
        exif.datetime = "2020:01:02 03:04:05";
        exif.datetime_original = "2019:12:31 23:59:59";
        exif.datetime_digitized = "2020:01:02 03:04:06";
        const Times times = times_of(exif);
        CHECK(times.taken == "2020:01:02 03:04:05");
        CHECK(times.original == "2019:12:31 23:59:59");
        CHECK(times.digitized == "2020:01:02 03:04:06");
    }

    SECTION("the ISO 8601 spelling is rewritten, anything else counts as unset") {
        ExifData exif;
        const std::int64_t before = std::time(nullptr);
        exif.datetime = "2024-09-30T14:23:45";
        CHECK(times_of(exif).taken == "2024:09:30 14:23:45");
        exif.datetime = "2024-09-30 14:23:45";
        CHECK(times_of(exif).taken == "2024:09:30 14:23:45");
        exif.datetime = "2024-09-30T14:23:45+02:00"; /* zone suffix is cut off */
        CHECK(times_of(exif).taken == "2024:09:30 14:23:45");

        for (const char* const unusable : {"yesterday", "2024-09-30", "", "2024:13:45 99:99:99"}) {
            exif.datetime = unusable;
            const Times times = times_of(exif);
            INFO("datetime = \"" << unusable << "\"");
            CHECK(looks_like_exif_datetime(times.taken));
            CHECK(times.original == times.taken);
            CHECK(as_utc(times.taken, times.offset) >= before - 2);
        }
    }
}

TEST_CASE("Tags that are not set are left out, set ones carry their value", "[exif][metadata_io]") {
    ExifData exif = default_preset_exif();

    SECTION("35 mm focal length, pixel size, ExifVersion and lens make") {
        exif.pixel_x_dimension = 4032;
        exif.pixel_y_dimension = 3024;
        const Parsed parsed = parse(exif);
        expect_short(*parsed.reader, *parsed.exif_ifd, TAG_FOCAL_LENGTH_IN_35MM_FILM, 24);
        const ExifEntry& width = entry_of(*parsed.exif_ifd, TAG_PIXEL_X_DIMENSION);
        CHECK(width.type == TIFF_LONG);
        CHECK(parsed.reader->u32(width.bytes) == 4032);
        const ExifEntry& height = entry_of(*parsed.exif_ifd, TAG_PIXEL_Y_DIMENSION);
        CHECK(height.type == TIFF_LONG);
        CHECK(parsed.reader->u32(height.bytes) == 3024);
        const ExifEntry& version = entry_of(*parsed.exif_ifd, TAG_EXIF_VERSION);
        CHECK(version.type == TIFF_UNDEFINED);
        CHECK((version.bytes == std::vector<std::uint8_t>{'0', '2', '3', '0'}));
        expect_ascii(*parsed.exif_ifd, 0xA433, "Apple"); /* LensMake */
        expect_ascii(*parsed.exif_ifd, TAG_DATETIME_ORIGINAL, ExifReader::ascii(entry_of(*parsed.ifd0, TAG_DATETIME)));
    }

    SECTION("zero and negative values are not written") {
        exif.focal_length_35mm = 0;
        exif.pixel_x_dimension = 0;
        exif.pixel_y_dimension = 0;
        exif.iso_speed = 0;
        exif.fnumber = 0.0f;
        exif.focal_length = -1.0f;
        const Parsed parsed = parse(exif);
        CHECK(parsed.exif_ifd->find(TAG_FOCAL_LENGTH_IN_35MM_FILM) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_PIXEL_X_DIMENSION) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_PIXEL_Y_DIMENSION) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_ISO_SPEED_RATINGS) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_FNUMBER) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_FOCAL_LENGTH) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_DATETIME_ORIGINAL) != nullptr); /* the rest is still there */
    }

    SECTION("without a valid position there is no GPS directory") {
        const auto no_gps = [&] {
            const Parsed parsed = parse(exif);
            CHECK(parsed.ifd0->find(TAG_GPS_IFD_POINTER) == nullptr);
            CHECK(parsed.ifd0->entries.size() == 6);
            CHECK(parsed.ifd0->sorted_by_tag());
        };
        exif.latitude = 95.0f;
        no_gps();
        exif = default_preset_exif();
        exif.longitude = -181.0f;
        no_gps();
        exif = default_preset_exif();
        exif.latitude = std::numeric_limits<float>::quiet_NaN();
        no_gps();
    }

    SECTION("the southern and eastern hemisphere") {
        exif.latitude = -33.8688f;
        exif.longitude = 151.2093f;
        const Parsed parsed = parse(exif);
        const ExifIfd gps_ifd = follow_pointer(*parsed.reader, *parsed.ifd0, TAG_GPS_IFD_POINTER);
        expect_ascii(gps_ifd, TAG_GPS_LATITUDE_REF, "S");
        CHECK(parsed.reader->rational(entry_of(gps_ifd, TAG_GPS_LATITUDE), 0) == Catch::Approx(33.0));
        CHECK(parsed.reader->rational(entry_of(gps_ifd, TAG_GPS_LATITUDE), 1) == Catch::Approx(52.0));
        expect_ascii(gps_ifd, TAG_GPS_LONGITUDE_REF, "E");
        CHECK(parsed.reader->rational(entry_of(gps_ifd, TAG_GPS_LONGITUDE), 0) == Catch::Approx(151.0));
        CHECK(parsed.reader->rational(entry_of(gps_ifd, TAG_GPS_LONGITUDE), 1) == Catch::Approx(12.0));
    }

    SECTION("the orientation tag mirrors ExifData, invalid values fall back to 1") {
        for (const std::uint16_t orientation : {std::uint16_t{2}, std::uint16_t{5}, std::uint16_t{8}}) {
            exif.orientation = orientation;
            expect_short(*parse(exif).reader, *parse(exif).ifd0, TAG_ORIENTATION, orientation);
        }
        for (const std::uint16_t invalid : {std::uint16_t{0}, std::uint16_t{9}, std::uint16_t{65535}}) {
            exif.orientation = invalid;
            const Parsed parsed = parse(exif);
            expect_short(*parsed.reader, *parsed.ifd0, TAG_ORIENTATION, 1);
        }
    }

    SECTION("empty strings are left out") {
        exif.make.clear();
        exif.model.clear();
        exif.software.clear();
        exif.lens_make.clear();
        exif.lens_model.clear();
        const Parsed parsed = parse(exif);
        CHECK(parsed.ifd0->find(TAG_MAKE) == nullptr);
        CHECK(parsed.ifd0->find(TAG_MODEL) == nullptr);
        CHECK(parsed.ifd0->find(TAG_SOFTWARE) == nullptr);
        CHECK(parsed.exif_ifd->find(TAG_LENS_MODEL) == nullptr);
        CHECK(parsed.exif_ifd->find(0xA433) == nullptr); /* LensMake */
        CHECK(parsed.ifd0->find(TAG_DATETIME) != nullptr);
    }
}

TEST_CASE("Long and broken strings still fit into one APP1 segment", "[exif][metadata_io]") {
    ExifData exif;

    SECTION("1000 characters are cut to 256") {
        exif.make = std::string(1000, 'x');
        const Parsed parsed = parse(exif);
        REQUIRE(parsed.ifd0->find(TAG_MAKE) != nullptr);
        CHECK(parsed.ifd0->find(TAG_MAKE)->count == 257);
        CHECK(ExifReader::ascii(*parsed.ifd0->find(TAG_MAKE)) == std::string(256, 'x'));
    }

    SECTION("the cut falls between characters, not inside a UTF-8 sequence") {
        exif.model = repeated(300, "\xC6\x92"); /* 300 two-byte characters */
        const Parsed parsed = parse(exif);
        REQUIRE(parsed.ifd0->find(TAG_MODEL) != nullptr);
        CHECK(parsed.ifd0->find(TAG_MODEL)->count == 257);
        CHECK(ExifReader::ascii(*parsed.ifd0->find(TAG_MODEL)) == repeated(128, "\xC6\x92"));
    }

    SECTION("a NUL inside a string ends it") {
        exif.make = std::string("Ap\0ple", 6);
        const Parsed parsed = parse(exif);
        expect_ascii(*parsed.ifd0, TAG_MAKE, "Ap");
    }

    SECTION("every string at its longest still fits into the segment") {
        exif.make = std::string(5000, 'm');
        exif.model = std::string(5000, 'o');
        exif.software = std::string(5000, 's');
        exif.lens_make = std::string(5000, 'l');
        exif.lens_model = std::string(5000, 'L');
        const std::vector<std::uint8_t> blob = MetadataIO::build_exif_blob(exif);
        CHECK(blob.size() <= 65533 - 2);
        CHECK(ExifReader::from_blob(blob).tiff_size() == blob.size() - 6);
    }
}

namespace {

/* A JPEG that is structurally complete but decodes to grey pixels: SOI, an optional JFIF
   APP0, SOF0 with `components` colour components, SOS, one byte of entropy data, EOI. */
std::vector<std::uint8_t> skeleton(std::uint8_t components, bool with_jfif = true) {
    std::vector<std::uint8_t> jpeg{0xFF, 0xD8};
    const auto append = [&jpeg](std::initializer_list<std::uint8_t> bytes) {
        jpeg.insert(jpeg.end(), bytes.begin(), bytes.end());
    };
    if (with_jfif) {
        append(
            {0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00});
    }
    append({0xFF, 0xC0, 0x00, static_cast<std::uint8_t>(8 + 3 * components), 0x08, 0x00, 0x01, 0x00, 0x01, components});
    for (std::uint8_t component = 1; component <= components; ++component) {
        append({component, 0x11, 0x00});
    }
    append({0xFF, 0xDA, 0x00, static_cast<std::uint8_t>(6 + 2 * components), components});
    for (std::uint8_t component = 1; component <= components; ++component) {
        append({component, 0x00});
    }
    append({0x00, 0x3F, 0x00, 0x00, 0xFF, 0xD9});
    return jpeg;
}

constexpr std::size_t APP0_END = 20; /* first byte behind the JFIF segment */
const std::vector<std::uint8_t> JFIF_JPEG = skeleton(1);
const std::vector<std::uint8_t> JFIF_SEGMENT(JFIF_JPEG.begin() + 2,
                                             JFIF_JPEG.begin() + static_cast<std::ptrdiff_t>(APP0_END));

/* SOI and everything behind the JFIF segment. */
std::vector<std::uint8_t> without_jfif(const std::vector<std::uint8_t>& jpeg) {
    std::vector<std::uint8_t> rest(jpeg.begin(), jpeg.begin() + 2);
    rest.insert(rest.end(), jpeg.begin() + static_cast<std::ptrdiff_t>(APP0_END), jpeg.end());
    return rest;
}

std::size_t count_exif_app1(const std::vector<std::uint8_t>& jpeg) {
    return app_payloads(jpeg, 0xE1, "Exif\0\0", 6).size();
}

std::vector<std::uint8_t> slice(const std::vector<std::uint8_t>& bytes, std::size_t from, std::size_t to) {
    return std::vector<std::uint8_t>(bytes.begin() + static_cast<std::ptrdiff_t>(from),
                                     bytes.begin() + static_cast<std::ptrdiff_t>(to));
}

} // namespace

TEST_CASE("inject_exif_into_jpeg places exactly one EXIF APP1 behind a leading JFIF APP0", "[exif][metadata_io]") {
    const std::vector<std::uint8_t> blob = MetadataIO::build_exif_blob(default_preset_exif());

    SECTION("JFIF first, then EXIF, then everything else unchanged") {
        const std::vector<std::uint8_t> jpeg = MetadataIO::inject_exif_into_jpeg(JFIF_JPEG, blob);
        REQUIRE(jpeg.size() == JFIF_JPEG.size() + blob.size() + 4);
        CHECK(slice(jpeg, 0, 2) == slice(JFIF_JPEG, 0, 2));
        CHECK(slice(jpeg, 2, APP0_END) == JFIF_SEGMENT);
        CHECK(jpeg[APP0_END] == 0xFF);
        CHECK(jpeg[APP0_END + 1] == 0xE1);
        CHECK(static_cast<std::size_t>(jpeg[APP0_END + 2]) * 256 + jpeg[APP0_END + 3] == blob.size() + 2);
        CHECK(slice(jpeg, APP0_END + 4, APP0_END + 4 + blob.size()) == blob);
        CHECK(slice(jpeg, APP0_END + 4 + blob.size(), jpeg.size()) == slice(JFIF_JPEG, APP0_END, JFIF_JPEG.size()));
        CHECK(count_exif_app1(jpeg) == 1);
    }

    SECTION("an EXIF APP1 that is already there is replaced, not doubled") {
        const std::vector<std::uint8_t> first = MetadataIO::inject_exif_into_jpeg(JFIF_JPEG, blob);
        ExifData other;
        other.make = "OtherMaker";
        const std::vector<std::uint8_t> second =
            MetadataIO::inject_exif_into_jpeg(first, MetadataIO::build_exif_blob(other));
        CHECK(count_exif_app1(second) == 1);
        const ExifReader reader = ExifReader::from_jpeg(second);
        const auto ifd0 = reader.read_ifd(8);
        REQUIRE(ifd0.has_value());
        REQUIRE(ifd0->find(TAG_MAKE) != nullptr);
        CHECK(ExifReader::ascii(*ifd0->find(TAG_MAKE)) == "OtherMaker");
        CHECK(slice(second, 2, APP0_END) == JFIF_SEGMENT); /* still JFIF, EXIF, rest */
    }

    SECTION("without a JFIF APP0 the EXIF follows SOI directly") {
        const std::vector<std::uint8_t> bare = without_jfif(JFIF_JPEG);
        const std::vector<std::uint8_t> jpeg = MetadataIO::inject_exif_into_jpeg(bare, blob);
        REQUIRE(jpeg.size() == bare.size() + blob.size() + 4);
        CHECK(jpeg[2] == 0xFF);
        CHECK(jpeg[3] == 0xE1);
        CHECK(count_exif_app1(jpeg) == 1);
    }

    SECTION("anything that is not a JPEG comes back unchanged") {
        const std::vector<std::uint8_t> not_a_jpeg{0x89, 'P', 'N', 'G', 1, 2, 3};
        CHECK(MetadataIO::inject_exif_into_jpeg(not_a_jpeg, blob) == not_a_jpeg);
        CHECK(MetadataIO::inject_exif_into_jpeg({}, blob).empty());
    }

    SECTION("the injected segment parses back to the same directories as the blob") {
        const std::vector<std::uint8_t> jpeg = MetadataIO::inject_exif_into_jpeg(JFIF_JPEG, blob);
        const ExifReader from_jpeg = ExifReader::from_jpeg(jpeg);
        const ExifReader from_blob = ExifReader::from_blob(blob);
        CHECK(from_jpeg.tiff_size() == from_blob.tiff_size());
        const auto ifd0 = from_jpeg.read_ifd(8);
        REQUIRE(ifd0.has_value());
        const ExifIfd exif_ifd = follow_pointer(from_jpeg, *ifd0, TAG_EXIF_IFD_POINTER);
        const ExifIfd gps_ifd = follow_pointer(from_jpeg, *ifd0, TAG_GPS_IFD_POINTER);
        CHECK_FALSE(exif_ifd.entries.empty());
        CHECK_FALSE(gps_ifd.entries.empty());
        expect_ascii(exif_ifd, TAG_LENS_MODEL,
                     "Main: \xC6\x92/1.78 mm; Ultra Wide: \xC6\x92/2.2 mm; Telephoto: \xC6\x92/2.8 mm");
    }
}

TEST_CASE("An ICC profile goes into APP2 segments behind JFIF and EXIF and comes back unchanged",
          "[exif][metadata_io]") {
    /* More than one APP2 segment can hold, so that the profile has to be split. */
    std::vector<std::uint8_t> profile(70000);
    for (std::size_t index = 0; index < profile.size(); ++index) {
        profile[index] = static_cast<std::uint8_t>(index * 31 + index / 251);
    }
    const std::vector<std::uint8_t> blob = MetadataIO::build_exif_blob(default_preset_exif());

    /* Checks SOI, JFIF, EXIF, ICC chunks 1..n, then the image; returns n. */
    const auto check_layout = [](const std::vector<std::uint8_t>& jpeg) {
        const std::vector<Segment> segments = jpeg_segments(jpeg);
        REQUIRE(segments.size() >= 4);
        CHECK(segments[0].marker == 0xE0);
        CHECK(segments[1].marker == 0xE1);
        CHECK(has_prefix(segments[1].payload, "Exif\0\0", 6));
        std::size_t index = 2;
        for (unsigned sequence = 1; index < segments.size() && segments[index].marker == 0xE2; ++index, ++sequence) {
            const std::span<const std::uint8_t> payload = segments[index].payload;
            INFO(std::format("ICC chunk {}", sequence));
            CHECK(has_prefix(payload, "ICC_PROFILE\0", 12));
            CHECK(payload.size() <= 65533 - 2);
            CHECK(payload[12] == sequence);
            CHECK(payload[13] == segments.size() - 3); /* the chunks announce their own number */
        }
        CHECK(index > 2);                      /* at least one chunk */
        CHECK(segments[index].marker == 0xC0); /* then the image itself */
        return index - 2;
    };

    SECTION("EXIF first, then the profile") {
        const std::vector<std::uint8_t> jpeg =
            MetadataIO::inject_icc_profile(MetadataIO::inject_exif_into_jpeg(skeleton(3), blob), profile);
        CHECK(check_layout(jpeg) == 2);
        const JpegMetadata metadata = MetadataIO::read_jpeg_metadata(jpeg);
        CHECK(metadata.icc_profile == profile);
        CHECK(metadata.exif_orientation == std::optional<std::uint16_t>(1));
    }

    SECTION("the other way round gives the same layout") {
        const std::vector<std::uint8_t> jpeg =
            MetadataIO::inject_exif_into_jpeg(MetadataIO::inject_icc_profile(skeleton(3), profile), blob);
        CHECK(check_layout(jpeg) == 2);
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile == profile);
    }

    SECTION("a profile that is already there is replaced, not appended") {
        const std::vector<std::uint8_t> first =
            MetadataIO::inject_icc_profile(MetadataIO::inject_exif_into_jpeg(skeleton(3), blob), profile);
        const std::vector<std::uint8_t> other(500, 0xAB);
        const std::vector<std::uint8_t> second = MetadataIO::inject_icc_profile(first, other);
        CHECK(check_layout(second) == 1);
        CHECK(MetadataIO::read_jpeg_metadata(second).icc_profile == other);
    }

    SECTION("no profile, no segment") {
        const std::vector<std::uint8_t> jpeg = skeleton(3);
        CHECK(MetadataIO::inject_icc_profile(jpeg, {}).size() == jpeg.size());
        CHECK(jpeg_segments(MetadataIO::inject_icc_profile(jpeg, {})).size() == jpeg_segments(jpeg).size());
        CHECK(MetadataIO::inject_icc_profile({}, profile).empty());
    }

    SECTION("more than 255 chunks cannot be addressed, so the JPEG is left alone") {
        const std::vector<std::uint8_t> far_too_large(255 * 65519 + 1, 0x01);
        const std::vector<std::uint8_t> jpeg = skeleton(3);
        CHECK(MetadataIO::inject_icc_profile(jpeg, far_too_large) == jpeg);
    }
}

TEST_CASE("read_jpeg_metadata finds the orientation and the profile and survives anything else",
          "[exif][metadata_io]") {
    using Orientation = std::optional<std::uint16_t>;
    std::vector<std::uint8_t> profile(1000, 0x5A);

    SECTION("orientation in both byte orders, none without the tag") {
        CHECK(MetadataIO::read_jpeg_metadata(with_orientation(skeleton(3), 6)).exif_orientation == Orientation(6));
        CHECK(MetadataIO::read_jpeg_metadata(with_orientation(skeleton(3), 5, false)).exif_orientation ==
              Orientation(5));
        CHECK(MetadataIO::read_jpeg_metadata(skeleton(3)).exif_orientation == std::nullopt);
        CHECK(
            MetadataIO::read_jpeg_metadata(with_ifd0_entry(skeleton(3), TAG_MAKE, TIFF_SHORT, 1, 1)).exif_orientation ==
            std::nullopt);
        /* a directory that points beyond the block */
        const std::vector<std::uint8_t> far_away = with_segment_after_soi(
            skeleton(3), 0xE1, {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 0xFF, 0xFF, 0xFF, 0xFF});
        CHECK(MetadataIO::read_jpeg_metadata(far_away).exif_orientation == std::nullopt);
        CHECK(MetadataIO::read_jpeg_metadata({}).exif_orientation == std::nullopt);
    }

    SECTION("an Orientation of the wrong type or out of range does not count") {
        const auto orientation_of = [](std::uint16_t type, std::uint32_t count, std::uint32_t value) {
            return MetadataIO::read_jpeg_metadata(with_ifd0_entry(skeleton(3), TAG_ORIENTATION, type, count, value))
                .exif_orientation;
        };
        CHECK(orientation_of(TIFF_LONG, 1, 6) == std::nullopt);
        CHECK(orientation_of(TIFF_SHORT, 0, 6) == std::nullopt);
        CHECK(orientation_of(TIFF_SHORT, 1, 0) == std::nullopt);
        CHECK(orientation_of(TIFF_SHORT, 1, 9) == std::nullopt);
        CHECK(orientation_of(TIFF_SHORT, 1, 8) == Orientation(8));
    }

    SECTION("the profile has to describe RGB data") {
        CHECK(MetadataIO::read_jpeg_metadata(with_icc_profile(skeleton(3), profile, 400)).icc_profile == profile);
        CHECK(MetadataIO::read_jpeg_metadata(with_icc_profile(skeleton(1), profile, 400)).icc_profile.empty());
        CHECK(MetadataIO::read_jpeg_metadata(with_icc_profile(skeleton(4), profile, 400)).icc_profile.empty());
    }

    SECTION("chunks that do not form the sequence they announce are dropped") {
        const std::span<const std::uint8_t> whole(profile);
        const std::span<const std::uint8_t> half = whole.first(500);
        /* announces three, has two */
        std::vector<std::uint8_t> jpeg = with_icc_chunk(with_icc_chunk(skeleton(3), 1, 3, half), 2, 3, half);
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile.empty());
        /* the same sequence number twice */
        jpeg = with_icc_chunk(with_icc_chunk(skeleton(3), 1, 2, half), 1, 2, half);
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile.empty());
        /* numbered from zero */
        jpeg = with_icc_chunk(skeleton(3), 0, 1, half);
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile.empty());
        /* a chunk without its header */
        jpeg = with_segment_after_soi(skeleton(3), 0xE2, {'I', 'C', 'C', '_', 'P', 'R', 'O'});
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile.empty());
        /* out of order in the file is still a complete profile */
        jpeg = with_icc_chunk(with_icc_chunk(skeleton(3), 2, 2, whole.subspan(500)), 1, 2, half);
        CHECK(MetadataIO::read_jpeg_metadata(jpeg).icc_profile == profile);
    }

    SECTION("truncated and mutated headers never crash") {
        const std::vector<std::uint8_t> full = with_icc_profile(with_orientation(skeleton(3), 6), profile, 400);
        /* every prefix */
        for (std::size_t length = 0; length <= full.size(); ++length) {
            const std::vector<std::uint8_t> prefix(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(length));
            CHECK_NOTHROW(MetadataIO::read_jpeg_metadata(prefix));
            CHECK_NOTHROW(MetadataIO::read_segments(prefix));
        }
        /* every byte of the metadata part changed in three ways */
        const std::size_t header_end = full.size() - 12;
        for (std::size_t position = 2; position < header_end; ++position) {
            for (const std::uint8_t delta : {std::uint8_t{0x01}, std::uint8_t{0x7F}, std::uint8_t{0xFF}}) {
                std::vector<std::uint8_t> mutated = full;
                mutated[position] ^= delta;
                CHECK_NOTHROW(MetadataIO::read_jpeg_metadata(mutated));
            }
        }
        /* random bytes behind a SOI, and the injector on top of them */
        std::uint32_t state = 12345;
        const auto next_byte = [&state] {
            state = state * 1103515245 + 12345;
            return static_cast<std::uint8_t>(state >> 16);
        };
        for (unsigned round = 0; round < 500; ++round) {
            std::vector<std::uint8_t> noise{0xFF, 0xD8};
            for (unsigned length = 0; length < round % 400; ++length) {
                noise.push_back(next_byte());
            }
            CHECK_NOTHROW(MetadataIO::read_jpeg_metadata(noise));
            CHECK_NOTHROW(MetadataIO::inject_exif_into_jpeg(noise, MetadataIO::build_exif_blob(default_preset_exif())));
        }
    }
}
