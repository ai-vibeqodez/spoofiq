#include <aw/spoofiq/io/metadata_io.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <format>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

namespace aw::spoofiq::io {

namespace {

constexpr std::uint8_t MARKER_APP0 = 0xE0;
constexpr std::uint8_t MARKER_APP1 = 0xE1;
constexpr std::uint8_t MARKER_APP2 = 0xE2;
constexpr std::uint8_t MARKER_SOS = 0xDA;
constexpr std::uint8_t MARKER_EOI = 0xD9;

/* The APPn length field counts itself, so a payload is at most 65533 - 2 bytes. */
constexpr std::size_t MAX_SEGMENT_PAYLOAD = 65533 - 2;

/* Segment signatures; the explicit length keeps the embedded NULs. */
constexpr std::string_view EXIF_SIGNATURE{"Exif\0\0", 6};
constexpr std::string_view JFIF_SIGNATURE{"JFIF\0", 5};
constexpr std::string_view ICC_SIGNATURE{"ICC_PROFILE\0", 12};
constexpr std::size_t ICC_HEADER_SIZE = ICC_SIGNATURE.size() + 2; /* signature, sequence number, total */
constexpr std::size_t MAX_ICC_CHUNK = MAX_SEGMENT_PAYLOAD - ICC_HEADER_SIZE;
/* Marker byte and the two length bytes that every segment carries. */
constexpr std::size_t SEGMENT_OVERHEAD = 4;

/* TIFF field types */
constexpr std::uint16_t TYPE_BYTE = 1;
constexpr std::uint16_t TYPE_ASCII = 2;
constexpr std::uint16_t TYPE_SHORT = 3;
constexpr std::uint16_t TYPE_LONG = 4;
constexpr std::uint16_t TYPE_RATIONAL = 5;
constexpr std::uint16_t TYPE_UNDEFINED = 7;

constexpr std::size_t TIFF_HEADER_SIZE = 8; /* byte order, magic 42, offset of IFD0 */
constexpr std::size_t IFD_ENTRY_SIZE = 12;  /* tag, type, count, value or offset */

/* IFD0 tags */
constexpr std::uint16_t TAG_MAKE = 0x010F;
constexpr std::uint16_t TAG_MODEL = 0x0110;
constexpr std::uint16_t TAG_ORIENTATION = 0x0112;
constexpr std::uint16_t TAG_SOFTWARE = 0x0131;
constexpr std::uint16_t TAG_DATETIME = 0x0132;
constexpr std::uint16_t TAG_EXIF_IFD_POINTER = 0x8769;
constexpr std::uint16_t TAG_GPS_IFD_POINTER = 0x8825;

/* Exif IFD tags */
constexpr std::uint16_t TAG_FNUMBER = 0x829D;
constexpr std::uint16_t TAG_ISO_SPEED_RATINGS = 0x8827;
constexpr std::uint16_t TAG_EXIF_VERSION = 0x9000;
constexpr std::uint16_t TAG_DATETIME_ORIGINAL = 0x9003;
constexpr std::uint16_t TAG_DATETIME_DIGITIZED = 0x9004;
constexpr std::uint16_t TAG_OFFSET_TIME = 0x9010;
constexpr std::uint16_t TAG_OFFSET_TIME_ORIGINAL = 0x9011;
constexpr std::uint16_t TAG_OFFSET_TIME_DIGITIZED = 0x9012;
constexpr std::uint16_t TAG_COMPONENTS_CONFIGURATION = 0x9101;
constexpr std::uint16_t TAG_FOCAL_LENGTH = 0x920A;
constexpr std::uint16_t TAG_PIXEL_X_DIMENSION = 0xA002;
constexpr std::uint16_t TAG_PIXEL_Y_DIMENSION = 0xA003;
constexpr std::uint16_t TAG_FOCAL_LENGTH_IN_35MM_FILM = 0xA405;
constexpr std::uint16_t TAG_LENS_MAKE = 0xA433;
constexpr std::uint16_t TAG_LENS_MODEL = 0xA434;

/* GPS IFD tags */
constexpr std::uint16_t TAG_GPS_VERSION_ID = 0x0000;
constexpr std::uint16_t TAG_GPS_LATITUDE_REF = 0x0001;
constexpr std::uint16_t TAG_GPS_LATITUDE = 0x0002;
constexpr std::uint16_t TAG_GPS_LONGITUDE_REF = 0x0003;
constexpr std::uint16_t TAG_GPS_LONGITUDE = 0x0004;

/* Longest string written into one ASCII tag. Keeps the whole block far below the segment limit. */
constexpr std::size_t MAX_ASCII_BYTES = 256;
constexpr std::size_t DATETIME_LENGTH = 19; /* "YYYY:MM:DD HH:MM:SS" */

void put_u16(std::vector<uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

/* ---------- EXIF writer ---------- */

struct Entry {
    std::uint16_t tag;
    std::uint16_t type;
    std::uint32_t count;
    std::vector<uint8_t> value; /* encoded in the block's byte order, without padding */
};

using Fraction = std::pair<std::uint32_t, std::uint32_t>;

Entry ascii_entry(std::uint16_t tag, std::string_view text) {
    /* A NUL ends an EXIF string; cut on a UTF-8 character boundary when the text is too long. */
    text = text.substr(0, text.find('\0'));
    if (text.size() > MAX_ASCII_BYTES) {
        std::size_t cut = MAX_ASCII_BYTES;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        text = text.substr(0, cut);
    }
    Entry entry{tag, TYPE_ASCII, static_cast<std::uint32_t>(text.size()) + 1, {}};
    entry.value.assign(text.begin(), text.end());
    entry.value.push_back(0);
    return entry;
}

Entry short_entry(std::uint16_t tag, std::uint16_t value) {
    Entry entry{tag, TYPE_SHORT, 1, {}};
    put_u16(entry.value, value);
    return entry;
}

Entry long_entry(std::uint16_t tag, std::uint32_t value) {
    Entry entry{tag, TYPE_LONG, 1, {}};
    put_u32(entry.value, value);
    return entry;
}

Entry bytes_entry(std::uint16_t tag, std::uint16_t type, std::initializer_list<uint8_t> bytes) {
    return Entry{tag, type, static_cast<std::uint32_t>(bytes.size()), bytes};
}

Entry rational_entry(std::uint16_t tag, std::initializer_list<Fraction> fractions) {
    Entry entry{tag, TYPE_RATIONAL, static_cast<std::uint32_t>(fractions.size()), {}};
    for (const auto& [numerator, denominator] : fractions) {
        put_u32(entry.value, numerator);
        put_u32(entry.value, denominator);
    }
    return entry;
}

/* f/1.78 becomes 178/100 and 6.77 mm becomes 677/100: two decimals cover what a preset can hold. */
Fraction decimal_fraction(float value) {
    const double scaled = std::round(static_cast<double>(value) * 100.0);
    return {static_cast<std::uint32_t>(scaled), 100};
}

bool is_writable(float value) {
    return std::isfinite(value) && value > 0.0f && value < 1.0e6f;
}

struct DegreesMinutesSeconds {
    std::uint32_t degrees;
    std::uint32_t minutes;
    std::uint32_t seconds;
};

/* GPS rationals carry degrees, minutes and seconds; 1/10000 of an arcsecond is finer than
   the float input, and rounding first avoids a "60.00 seconds" entry. */
constexpr std::uint32_t ARCSECOND_DENOMINATOR = 10000;
constexpr unsigned long long TICKS_PER_MINUTE = 60ULL * ARCSECOND_DENOMINATOR;
constexpr unsigned long long TICKS_PER_DEGREE = 60ULL * TICKS_PER_MINUTE;

std::optional<DegreesMinutesSeconds> to_degrees_minutes_seconds(double value) {
    if (!std::isfinite(value) || std::fabs(value) > 180.0) {
        return std::nullopt;
    }
    const auto ticks = static_cast<unsigned long long>(std::llround(std::fabs(value) * 3600.0 * ARCSECOND_DENOMINATOR));
    return DegreesMinutesSeconds{static_cast<std::uint32_t>(ticks / TICKS_PER_DEGREE),
                                 static_cast<std::uint32_t>((ticks % TICKS_PER_DEGREE) / TICKS_PER_MINUTE),
                                 static_cast<std::uint32_t>(ticks % TICKS_PER_MINUTE)};
}

Fraction over_one(std::uint32_t value) {
    return {value, 1};
}

/* ---------- timestamps ---------- */

struct Timestamp {
    std::string local;      /* "YYYY:MM:DD HH:MM:SS" */
    std::string utc_offset; /* "+07:00" */
};

#ifdef _MSC_VER
/* MSVC deprecates std::localtime and std::gmtime (C4996, an error under /WX) in favour of the _s
   forms, which write into the caller's std::tm and need no lock. A time_t out of range leaves the
   zeroed std::tm, as the nullptr result does below. */
std::tm local_time(std::time_t time) {
    std::tm result{};
    static_cast<void>(::localtime_s(&result, &time));
    return result;
}

std::tm utc_time(std::time_t time) {
    std::tm result{};
    static_cast<void>(::gmtime_s(&result, &time));
    return result;
}
#else
/* std::localtime() and std::gmtime() hand out a shared static buffer; batches run on a thread pool. */
template <std::tm* (*Convert)(const std::time_t*)>
std::tm broken_down_time(std::time_t time) {
    static std::mutex mutex;
    const std::lock_guard<std::mutex> lock(mutex);
    const std::tm* result = Convert(&time);
    return result ? *result : std::tm{};
}

std::tm local_time(std::time_t time) {
    return broken_down_time<std::localtime>(time);
}

std::tm utc_time(std::time_t time) {
    return broken_down_time<std::gmtime>(time);
}
#endif

/* Seconds east of Greenwich for a moment, without the non-portable tm_gmtoff: the UTC
   wall clock of `time`, read as local time, differs from `time` by exactly the offset. */
long utc_offset_seconds(std::time_t time) {
    std::tm local = local_time(time);
    std::tm utc_wall_clock = utc_time(time);
    utc_wall_clock.tm_isdst = local.tm_isdst; /* so mktime() picks the rule in effect at `time` */
    const std::time_t utc_wall_clock_as_local = std::mktime(&utc_wall_clock);
    if (utc_wall_clock_as_local == static_cast<std::time_t>(-1)) {
        return 0;
    }
    return static_cast<long>(std::difftime(time, utc_wall_clock_as_local));
}

std::string format_local(std::tm local) {
    return std::format("{:04}:{:02}:{:02} {:02}:{:02}:{:02}", static_cast<long>(local.tm_year) + 1900, local.tm_mon + 1,
                       local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
}

std::string format_offset(long seconds) {
    const long minutes = std::labs(seconds) / 60;
    return std::format("{}{:02}:{:02}", seconds < 0 ? '-' : '+', minutes / 60, minutes % 60);
}

Timestamp timestamp_of(std::time_t time) {
    return {format_local(local_time(time)), format_offset(utc_offset_seconds(time))};
}

std::time_t now() {
    return std::time(nullptr);
}

/* Accepts "YYYY:MM:DD HH:MM:SS" and the ISO 8601 spelling with '-' and 'T'; anything else,
   including a date that does not exist, counts as unset. */
std::optional<std::string> normalize_datetime(std::string_view text) {
    if (text.size() < DATETIME_LENGTH) {
        return std::nullopt;
    }
    std::string result(text.substr(0, DATETIME_LENGTH));
    if (result[4] == '-') {
        result[4] = ':';
    }
    if (result[7] == '-') {
        result[7] = ':';
    }
    if (result[10] == 'T') {
        result[10] = ' ';
    }
    for (std::size_t i = 0; i < result.size(); ++i) {
        const bool separator = i == 4 || i == 7 || i == 10 || i == 13 || i == 16;
        const char expected = i == 10 ? ' ' : ':';
        if (separator ? result[i] != expected : (result[i] < '0' || result[i] > '9')) {
            return std::nullopt;
        }
    }
    const auto field = [&](std::size_t at) { return static_cast<unsigned>(std::stoi(result.substr(at, 2))); };
    const unsigned month = field(5);
    const unsigned day = field(8);
    if (month < 1 || month > 12 || day < 1 || day > 31 || field(11) > 23 || field(14) > 59 || field(17) > 59) {
        return std::nullopt;
    }
    return result;
}

/* A caller's timestamp names the moment with its own local clock; read it back as that.
    Takes the normalized 19-character spelling; the calendar decides what an impossible
    date means (February 30th rolls over into March), which the public
    parse_local_datetime() rules out. */
std::optional<std::time_t> moment_of_local(std::string_view text) {
    struct Field {
        std::size_t start;
        std::size_t digits;
        int* target;
    };
    std::tm parts{};
    const Field fields[] = {{0, 4, &parts.tm_year},  {5, 2, &parts.tm_mon},  {8, 2, &parts.tm_mday},
                            {11, 2, &parts.tm_hour}, {14, 2, &parts.tm_min}, {17, 2, &parts.tm_sec}};
    for (const Field& field : fields) {
        int value = 0;
        const char* const first = text.data() + field.start;
        if (std::from_chars(first, first + field.digits, value).ptr != first + field.digits) {
            return std::nullopt;
        }
        *field.target = value;
    }
    parts.tm_year -= 1900;
    parts.tm_mon -= 1;
    parts.tm_isdst = -1;
    return std::mktime(&parts);
}

struct DateTimes {
    std::string taken;
    std::string taken_offset;
    std::string original;
    std::string original_offset;
    std::string digitized;
    std::string digitized_offset;
};

/* The three EXIF times of a file: each falls back to `datetime`, an unset one to now. */
DateTimes resolve_datetimes(const core::ExifData& exif) {
    std::string taken = normalize_datetime(exif.datetime).value_or(std::string());
    if (taken.empty()) {
        taken = timestamp_of(now()).local;
    }
    const std::string original = normalize_datetime(exif.datetime_original).value_or(taken);
    const std::string digitized = normalize_datetime(exif.datetime_digitized).value_or(taken);

    /* The offset belongs to the moment being stamped, not to the clock right now. */
    const auto offset_of = [](const std::string& local) {
        const std::optional<std::time_t> moment = moment_of_local(local);
        return format_offset(utc_offset_seconds(moment.value_or(now())));
    };
    return {taken, offset_of(taken), original, offset_of(original), digitized, offset_of(digitized)};
}

/* ---------- IFD assembly ---------- */

/* A TIFF block in the making: `out` holds the header and the IFDs, `data` the values that
   do not fit into their entry; it is appended after the last IFD. */
struct TiffBlock {
    std::vector<uint8_t> out;
    std::vector<uint8_t> data;
    std::uint32_t data_offset = 0;
};

/* Count, entries and the next-IFD offset. */
std::uint32_t ifd_byte_size(std::size_t entry_count) {
    return static_cast<std::uint32_t>(2 + IFD_ENTRY_SIZE * entry_count + 4);
}

/* Values of at most four bytes sit inside the entry. */
constexpr std::size_t INLINE_VALUE_SIZE = 4;

void write_ifd(TiffBlock& block, std::vector<Entry> entries) {
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.tag < b.tag; });
    const auto same_tag = [](const Entry& a, const Entry& b) { return a.tag == b.tag; };
    entries.erase(std::unique(entries.begin(), entries.end(), same_tag), entries.end());
    put_u16(block.out, static_cast<std::uint16_t>(entries.size()));
    for (const Entry& entry : entries) {
        put_u16(block.out, entry.tag);
        put_u16(block.out, entry.type);
        put_u32(block.out, entry.count);
        if (entry.value.size() <= INLINE_VALUE_SIZE) {
            block.out.insert(block.out.end(), entry.value.begin(), entry.value.end());
            block.out.insert(block.out.end(), INLINE_VALUE_SIZE - entry.value.size(), 0);
        } else {
            /* TIFF wants out-of-line values on an even offset. */
            if (block.data.size() % 2 != 0) {
                block.data.push_back(0);
            }
            put_u32(block.out, block.data_offset + static_cast<std::uint32_t>(block.data.size()));
            block.data.insert(block.data.end(), entry.value.begin(), entry.value.end());
        }
    }
    put_u32(block.out, 0); /* no IFD1 */
}

std::vector<Entry> build_exif_ifd(const core::ExifData& exif, const DateTimes& times) {
    std::vector<Entry> ifd;
    if (is_writable(exif.fnumber)) {
        const Fraction fnumber = decimal_fraction(exif.fnumber);
        ifd.push_back(rational_entry(TAG_FNUMBER, {fnumber}));
    }
    if (exif.iso_speed > 0) {
        ifd.push_back(short_entry(TAG_ISO_SPEED_RATINGS, exif.iso_speed));
    }
    ifd.push_back(
        bytes_entry(TAG_EXIF_VERSION, TYPE_UNDEFINED,
                    {static_cast<uint8_t>(exif.exif_version >> 24), static_cast<uint8_t>(exif.exif_version >> 16),
                     static_cast<uint8_t>(exif.exif_version >> 8), static_cast<uint8_t>(exif.exif_version)}));
    ifd.push_back(ascii_entry(TAG_DATETIME_ORIGINAL, times.original));
    ifd.push_back(ascii_entry(TAG_DATETIME_DIGITIZED, times.digitized));
    ifd.push_back(ascii_entry(TAG_OFFSET_TIME, times.taken_offset));
    ifd.push_back(ascii_entry(TAG_OFFSET_TIME_ORIGINAL, times.original_offset));
    ifd.push_back(ascii_entry(TAG_OFFSET_TIME_DIGITIZED, times.digitized_offset));
    /* The output is always Y, Cb, Cr. */
    ifd.push_back(bytes_entry(TAG_COMPONENTS_CONFIGURATION, TYPE_UNDEFINED, {1, 2, 3, 0}));
    if (is_writable(exif.focal_length)) {
        const Fraction focal_length = decimal_fraction(exif.focal_length);
        ifd.push_back(rational_entry(TAG_FOCAL_LENGTH, {focal_length}));
    }
    if (exif.pixel_x_dimension > 0) {
        ifd.push_back(long_entry(TAG_PIXEL_X_DIMENSION, exif.pixel_x_dimension));
    }
    if (exif.pixel_y_dimension > 0) {
        ifd.push_back(long_entry(TAG_PIXEL_Y_DIMENSION, exif.pixel_y_dimension));
    }
    if (exif.focal_length_35mm > 0) {
        ifd.push_back(short_entry(TAG_FOCAL_LENGTH_IN_35MM_FILM, exif.focal_length_35mm));
    }
    if (!exif.lens_make.empty()) {
        ifd.push_back(ascii_entry(TAG_LENS_MAKE, exif.lens_make));
    }
    if (!exif.lens_model.empty()) {
        ifd.push_back(ascii_entry(TAG_LENS_MODEL, exif.lens_model));
    }
    return ifd;
}

/* Empty when the coordinates are not a valid position: the output then has no GPS IFD. */
std::vector<Entry> build_gps_ifd(const core::ExifData& exif) {
    const std::optional<DegreesMinutesSeconds> latitude = to_degrees_minutes_seconds(exif.latitude);
    const std::optional<DegreesMinutesSeconds> longitude = to_degrees_minutes_seconds(exif.longitude);
    if (!latitude || !longitude || std::fabs(exif.latitude) > 90.0f) {
        return {};
    }
    return {bytes_entry(TAG_GPS_VERSION_ID, TYPE_BYTE, {2, 3, 0, 0}),
            ascii_entry(TAG_GPS_LATITUDE_REF, exif.latitude < 0 ? "S" : "N"),
            rational_entry(TAG_GPS_LATITUDE, {over_one(latitude->degrees), over_one(latitude->minutes),
                                              Fraction(latitude->seconds, ARCSECOND_DENOMINATOR)}),
            ascii_entry(TAG_GPS_LONGITUDE_REF, exif.longitude < 0 ? "W" : "E"),
            rational_entry(TAG_GPS_LONGITUDE, {over_one(longitude->degrees), over_one(longitude->minutes),
                                               Fraction(longitude->seconds, ARCSECOND_DENOMINATOR)})};
}

/* ---------- JPEG container ---------- */

bool is_jpeg(std::span<const uint8_t> bytes) {
    return bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xD8;
}

bool has_signature(std::span<const uint8_t> payload, std::string_view signature) {
    return payload.size() >= signature.size() && std::memcmp(payload.data(), signature.data(), signature.size()) == 0;
}

/* The segments up to the start of the scan, in file order, and where the scan stopped:
   `stop` is the first byte that is not part of a listed segment. */
struct SegmentScan {
    std::vector<JpegSegment> segments;
    std::size_t stop = 2;
};

SegmentScan scan_segments(std::span<const uint8_t> jpeg) {
    SegmentScan scan;
    if (!is_jpeg(jpeg)) {
        scan.stop = 0;
        return scan;
    }
    std::size_t position = 2;
    while (position + 1 < jpeg.size() && jpeg[position] == 0xFF) {
        std::size_t marker_position = position;
        while (marker_position < jpeg.size() && jpeg[marker_position] == 0xFF) {
            ++marker_position; /* fill bytes */
        }
        if (marker_position >= jpeg.size()) {
            break;
        }
        const std::uint8_t marker = jpeg[marker_position];
        const std::size_t length_position = marker_position + 1;
        if (marker == 0x00 || marker == MARKER_SOS || marker == MARKER_EOI) {
            break;
        }
        if (marker == 0x01 || marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7)) {
            scan.segments.push_back({marker, position, length_position, {}});
            position = length_position;
            continue;
        }
        if (length_position + 2 > jpeg.size()) {
            break;
        }
        const std::size_t length = (static_cast<std::size_t>(jpeg[length_position]) << 8) | jpeg[length_position + 1];
        if (length < 2 || length_position + length > jpeg.size()) {
            break;
        }
        scan.segments.push_back(
            {marker, position, length_position + length, jpeg.subspan(length_position + 2, length - 2)});
        position = length_position + length;
    }
    scan.stop = position;
    return scan;
}

/* Replace every `marker` segment that starts with `signature` by the new payloads. They are
   written right after SOI, behind a leading JFIF APP0 and a leading EXIF APP1, so that the
   order stays SOI, JFIF, EXIF, ICC whatever the caller injects first. */
std::vector<uint8_t> replace_app_segments(const std::vector<uint8_t>& jpeg, std::uint8_t marker,
                                          std::string_view signature,
                                          const std::vector<std::vector<uint8_t>>& payloads) {
    if (payloads.empty() || !is_jpeg(jpeg)) {
        return jpeg;
    }
    const SegmentScan scan = scan_segments(jpeg);
    std::size_t added = 0;
    for (const std::vector<uint8_t>& payload : payloads) {
        added += SEGMENT_OVERHEAD + payload.size();
    }
    std::vector<uint8_t> out;
    out.reserve(jpeg.size() + added);
    out.push_back(0xFF);
    out.push_back(0xD8);
    std::size_t copied = 2; /* jpeg[0 .. copied) is already in `out` */
    bool inserted = false;
    const auto insert_new = [&] {
        if (inserted) {
            return;
        }
        inserted = true;
        for (const std::vector<uint8_t>& payload : payloads) {
            const std::size_t length = payload.size() + 2;
            out.push_back(0xFF);
            out.push_back(marker);
            out.push_back(static_cast<std::uint8_t>(length >> 8));
            out.push_back(static_cast<std::uint8_t>(length & 0xFF));
            out.insert(out.end(), payload.begin(), payload.end());
        }
    };
    for (const JpegSegment& segment : scan.segments) {
        const bool replaced = segment.marker == marker && has_signature(segment.payload, signature);
        const bool stays_in_front = (segment.marker == MARKER_APP0 && has_signature(segment.payload, JFIF_SIGNATURE)) ||
                                    (segment.marker == MARKER_APP1 && has_signature(segment.payload, EXIF_SIGNATURE));
        if (!replaced && !stays_in_front) {
            insert_new();
        }
        if (!replaced) {
            out.insert(out.end(), jpeg.begin() + static_cast<std::ptrdiff_t>(copied),
                       jpeg.begin() + static_cast<std::ptrdiff_t>(segment.end));
        }
        copied = segment.end;
    }
    insert_new();
    out.insert(out.end(), jpeg.begin() + static_cast<std::ptrdiff_t>(copied), jpeg.end());
    return out;
}

/* Orientation from the TIFF block behind "Exif\0\0". Only a SHORT in IFD0 with a value of
   1 to 8 counts; every malformed shape reads as "no orientation". */
std::optional<std::uint16_t> read_orientation(std::span<const uint8_t> tiff) {
    if (tiff.size() < TIFF_HEADER_SIZE) {
        return std::nullopt;
    }
    const bool little_endian = tiff[0] == 'I' && tiff[1] == 'I';
    const bool big_endian = tiff[0] == 'M' && tiff[1] == 'M';
    if (!little_endian && !big_endian) {
        return std::nullopt;
    }
    const auto byte_at = [&](std::uint64_t offset) -> std::optional<unsigned> {
        if (offset >= tiff.size()) {
            return std::nullopt;
        }
        return tiff[offset];
    };
    /* Reads an unsigned integer of `length` bytes, bounds included. */
    const auto read_unsigned = [&](std::uint64_t offset, unsigned length) -> std::optional<unsigned> {
        unsigned value = 0;
        for (unsigned i = 0; i < length; ++i) {
            const std::optional<unsigned> byte = byte_at(offset + i);
            if (!byte) {
                return std::nullopt;
            }
            const unsigned shift = little_endian ? 8 * i : 8 * (length - 1 - i);
            value |= *byte << shift;
        }
        return value;
    };
    const std::optional<unsigned> ifd0 = read_unsigned(4, 4);
    const std::optional<unsigned> entry_count = ifd0 ? read_unsigned(*ifd0, 2) : std::nullopt;
    if (read_unsigned(2, 2) != 42U || !entry_count || *entry_count == 0 || *entry_count > 512 ||
        *ifd0 < TIFF_HEADER_SIZE) {
        return std::nullopt;
    }
    for (unsigned i = 0; i < *entry_count; ++i) {
        const std::uint64_t entry = static_cast<std::uint64_t>(*ifd0) + 2 + IFD_ENTRY_SIZE * i;
        if (read_unsigned(entry, 2) != TAG_ORIENTATION) {
            continue;
        }
        const std::optional<unsigned> type = read_unsigned(entry + 2, 2);
        const std::optional<unsigned> count = read_unsigned(entry + 4, 4);
        const std::optional<unsigned> value = read_unsigned(entry + 8, 2);
        if (type != TYPE_SHORT || !count || *count == 0 || !value || *value < 1 || *value > 8) {
            return std::nullopt;
        }
        return static_cast<std::uint16_t>(*value);
    }
    return std::nullopt;
}

} // anonymous namespace

std::vector<uint8_t> MetadataIO::build_exif_blob(const core::ExifData& exif) {
    const DateTimes times = resolve_datetimes(exif);
    std::vector<Entry> exif_ifd = build_exif_ifd(exif, times);
    std::vector<Entry> gps_ifd = build_gps_ifd(exif);

    std::vector<Entry> ifd0;
    if (!exif.make.empty()) {
        ifd0.push_back(ascii_entry(TAG_MAKE, exif.make));
    }
    if (!exif.model.empty()) {
        ifd0.push_back(ascii_entry(TAG_MODEL, exif.model));
    }
    ifd0.push_back(short_entry(TAG_ORIENTATION, exif.orientation >= 1 && exif.orientation <= 8 ? exif.orientation : 1));
    if (!exif.software.empty()) {
        ifd0.push_back(ascii_entry(TAG_SOFTWARE, exif.software));
    }
    ifd0.push_back(ascii_entry(TAG_DATETIME, times.taken));

    /* Every IFD is 2 + 12 * entries + 4 bytes long, so all offsets are known before the first one is written. */
    const std::uint32_t exif_ifd_offset = TIFF_HEADER_SIZE + ifd_byte_size(ifd0.size() + (gps_ifd.empty() ? 1 : 2));
    const std::uint32_t gps_ifd_offset = exif_ifd_offset + ifd_byte_size(exif_ifd.size());

    ifd0.push_back(long_entry(TAG_EXIF_IFD_POINTER, exif_ifd_offset));
    if (!gps_ifd.empty()) {
        ifd0.push_back(long_entry(TAG_GPS_IFD_POINTER, gps_ifd_offset));
    }

    TiffBlock block;
    /* The values behind the last directory start right behind it, whether or not there is a GPS one. */
    block.data_offset = gps_ifd_offset + (gps_ifd.empty() ? 0 : ifd_byte_size(gps_ifd.size()));
    block.out.reserve(block.data_offset);
    block.out.push_back(static_cast<std::uint8_t>('I')); /* little-endian */
    block.out.push_back(static_cast<std::uint8_t>('I'));
    put_u16(block.out, 42);
    put_u32(block.out, static_cast<std::uint32_t>(TIFF_HEADER_SIZE));
    write_ifd(block, std::move(ifd0));
    write_ifd(block, std::move(exif_ifd));
    if (!gps_ifd.empty()) {
        write_ifd(block, std::move(gps_ifd));
    }
    block.out.insert(block.out.end(), block.data.begin(), block.data.end());

    std::vector<uint8_t> blob;
    blob.reserve(EXIF_SIGNATURE.size() + block.out.size());
    blob.insert(blob.end(), EXIF_SIGNATURE.begin(), EXIF_SIGNATURE.end());
    blob.insert(blob.end(), block.out.begin(), block.out.end());
    return blob;
}

std::vector<uint8_t> MetadataIO::inject_exif_into_jpeg(const std::vector<uint8_t>& jpeg_data,
                                                       const std::vector<uint8_t>& exif_blob) {
    /* build_exif_blob() keeps its strings short enough for one segment; anything longer is not written. */
    if (exif_blob.size() > MAX_SEGMENT_PAYLOAD) {
        return jpeg_data;
    }
    return replace_app_segments(jpeg_data, MARKER_APP1, EXIF_SIGNATURE, {exif_blob});
}

std::vector<uint8_t> MetadataIO::inject_icc_profile(const std::vector<uint8_t>& jpeg_data,
                                                    std::span<const uint8_t> icc_profile) {
    if (icc_profile.empty()) {
        return jpeg_data;
    }
    const std::size_t chunk_count = (icc_profile.size() + MAX_ICC_CHUNK - 1) / MAX_ICC_CHUNK;
    if (chunk_count > 255) {
        return jpeg_data;
    }
    std::vector<std::vector<uint8_t>> payloads;
    payloads.reserve(chunk_count);
    for (std::size_t index = 0; index < chunk_count; ++index) {
        const std::size_t offset = index * MAX_ICC_CHUNK;
        const std::size_t size = std::min(MAX_ICC_CHUNK, icc_profile.size() - offset);
        std::vector<uint8_t> payload(ICC_SIGNATURE.begin(), ICC_SIGNATURE.end());
        payload.push_back(static_cast<std::uint8_t>(index + 1));
        payload.push_back(static_cast<std::uint8_t>(chunk_count));
        payload.insert(payload.end(), icc_profile.begin() + static_cast<std::ptrdiff_t>(offset),
                       icc_profile.begin() + static_cast<std::ptrdiff_t>(offset + size));
        payloads.push_back(std::move(payload));
    }
    return replace_app_segments(jpeg_data, MARKER_APP2, ICC_SIGNATURE, payloads);
}

std::vector<JpegSegment> MetadataIO::read_segments(std::span<const uint8_t> jpeg_data) {
    return scan_segments(jpeg_data).segments;
}

JpegMetadata MetadataIO::read_jpeg_metadata(std::span<const uint8_t> jpeg_data) {
    JpegMetadata metadata;
    std::vector<std::pair<std::uint8_t, std::span<const uint8_t>>> icc_chunks;
    unsigned icc_total = 0;
    unsigned colour_components = 0;
    for (const JpegSegment& segment : scan_segments(jpeg_data).segments) {
        if (segment.marker == MARKER_APP1 && has_signature(segment.payload, EXIF_SIGNATURE)) {
            if (!metadata.exif_orientation) {
                metadata.exif_orientation = read_orientation(segment.payload.subspan(EXIF_SIGNATURE.size()));
            }
        } else if (segment.marker == MARKER_APP2 && has_signature(segment.payload, ICC_SIGNATURE)) {
            if (segment.payload.size() < ICC_HEADER_SIZE) {
                continue;
            }
            const unsigned sequence = segment.payload[ICC_SIGNATURE.size()];
            const unsigned total = segment.payload[ICC_SIGNATURE.size() + 1];
            if (sequence == 0 || total == 0 || (icc_total != 0 && icc_total != total)) {
                continue;
            }
            icc_total = total;
            icc_chunks.emplace_back(static_cast<std::uint8_t>(sequence), segment.payload.subspan(ICC_HEADER_SIZE));
        } else if ((segment.marker & 0xF0) == 0xC0 && segment.marker != 0xC4 && segment.marker != 0xC8 &&
                   segment.marker != 0xCC && segment.payload.size() > 5) {
            /* SOF0 ... SOF15 except DHT, JPG and DAC: byte 5 is the number of colour components. */
            colour_components = segment.payload[5];
        }
    }
    /* The profile describes the colour space of the source components. Only a 3-component
       JPEG keeps its colours on the way to RGB output; greyscale and CMYK sources are converted. */
    std::sort(icc_chunks.begin(), icc_chunks.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    bool complete = colour_components == 3 && icc_chunks.size() == icc_total;
    for (std::size_t index = 0; index < icc_chunks.size(); ++index) {
        complete = complete && icc_chunks[index].first == index + 1;
    }
    if (complete) {
        for (const auto& [sequence, chunk] : icc_chunks) {
            metadata.icc_profile.insert(metadata.icc_profile.end(), chunk.begin(), chunk.end());
        }
    }
    return metadata;
}

std::string MetadataIO::format_local_datetime(std::time_t moment) {
    return format_local(local_time(moment));
}

std::optional<std::time_t> MetadataIO::parse_local_datetime(std::string_view text) {
    const std::optional<std::string> normalized = normalize_datetime(text);
    if (!normalized) {
        return std::nullopt;
    }
    const std::optional<std::time_t> moment = moment_of_local(*normalized);
    if (!moment || *moment < 0) {
        return std::nullopt;
    }
    /* Written out again, a time that exists reads exactly as it went in; mktime() moved one
        that does not to the next valid day instead of failing. */
    if (format_local(local_time(*moment)) != *normalized) {
        return std::nullopt;
    }
    return moment;
}

} // namespace aw::spoofiq::io
