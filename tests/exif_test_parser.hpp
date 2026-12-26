#ifndef SPOOFIQ_TESTS_EXIF_TEST_PARSER_HPP
#define SPOOFIQ_TESTS_EXIF_TEST_PARSER_HPP

/* Test-only JPEG and TIFF/EXIF reader. It is written independently of src/io/metadata_io.cpp
   so that a mistake in the writer cannot hide behind the same mistake in the reader: every
   offset is bounds-checked and an IFD that is not completely inside the block reads as
   nullopt, which is exactly what a dangling pointer produces. */

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace spoofiq_test {

inline constexpr std::uint16_t TIFF_BYTE = 1;
inline constexpr std::uint16_t TIFF_ASCII = 2;
inline constexpr std::uint16_t TIFF_SHORT = 3;
inline constexpr std::uint16_t TIFF_LONG = 4;
inline constexpr std::uint16_t TIFF_RATIONAL = 5;
inline constexpr std::uint16_t TIFF_UNDEFINED = 7;

inline constexpr std::uint16_t TAG_MAKE = 0x010F;
inline constexpr std::uint16_t TAG_MODEL = 0x0110;
inline constexpr std::uint16_t TAG_ORIENTATION = 0x0112;
inline constexpr std::uint16_t TAG_SOFTWARE = 0x0131;
inline constexpr std::uint16_t TAG_DATETIME = 0x0132;
inline constexpr std::uint16_t TAG_EXIF_IFD_POINTER = 0x8769;
inline constexpr std::uint16_t TAG_GPS_IFD_POINTER = 0x8825;
inline constexpr std::uint16_t TAG_FNUMBER = 0x829D;
inline constexpr std::uint16_t TAG_ISO_SPEED_RATINGS = 0x8827;
inline constexpr std::uint16_t TAG_EXIF_VERSION = 0x9000;
inline constexpr std::uint16_t TAG_DATETIME_ORIGINAL = 0x9003;
inline constexpr std::uint16_t TAG_DATETIME_DIGITIZED = 0x9004;
inline constexpr std::uint16_t TAG_OFFSET_TIME_ORIGINAL = 0x9011;
inline constexpr std::uint16_t TAG_FOCAL_LENGTH = 0x920A;
inline constexpr std::uint16_t TAG_PIXEL_X_DIMENSION = 0xA002;
inline constexpr std::uint16_t TAG_PIXEL_Y_DIMENSION = 0xA003;
inline constexpr std::uint16_t TAG_FOCAL_LENGTH_IN_35MM_FILM = 0xA405;
inline constexpr std::uint16_t TAG_LENS_MODEL = 0xA434;
inline constexpr std::uint16_t TAG_GPS_VERSION_ID = 0x0000;
inline constexpr std::uint16_t TAG_GPS_LATITUDE_REF = 0x0001;
inline constexpr std::uint16_t TAG_GPS_LATITUDE = 0x0002;
inline constexpr std::uint16_t TAG_GPS_LONGITUDE_REF = 0x0003;
inline constexpr std::uint16_t TAG_GPS_LONGITUDE = 0x0004;

/* Bytes per value, indexed by TIFF type (0 = not a known type). */
inline constexpr std::size_t TYPE_SIZES[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8};

struct ExifEntry {
    std::uint16_t tag = 0;
    std::uint16_t type = 0;
    std::uint32_t count = 0;
    std::vector<std::uint8_t> bytes; /* the value, copied out of the block */
    std::uint32_t offset = 0;        /* where the value lies in the TIFF block */
    bool stored_inline = true;
};

struct ExifIfd {
    std::uint32_t offset = 0;
    std::vector<ExifEntry> entries;
    std::uint32_t next_ifd = 0;

    const ExifEntry* find(std::uint16_t tag) const {
        for (const ExifEntry& entry : entries) {
            if (entry.tag == tag) {
                return &entry;
            }
        }
        return nullptr;
    }

    /* Strictly ascending, which also rules out duplicates. */
    bool sorted_by_tag() const {
        for (std::size_t i = 1; i < entries.size(); ++i) {
            if (entries[i - 1].tag >= entries[i].tag) {
                return false;
            }
        }
        return true;
    }
};

class ExifReader {
public:
    /* The TIFF block behind "Exif\0\0" of the first EXIF APP1 segment of a JPEG.
       Throws std::runtime_error when the JPEG has no such segment. */
    static ExifReader from_jpeg(std::span<const std::uint8_t> jpeg);

    /* `blob` is what io::MetadataIO::build_exif_blob returns. */
    static ExifReader from_blob(std::span<const std::uint8_t> blob) {
        if (blob.size() < 8 || std::memcmp(blob.data(), "Exif\0\0", 6) != 0) {
            throw std::runtime_error("blob does not start with \"Exif\\0\\0\"");
        }
        return ExifReader(blob.subspan(6));
    }

    std::size_t tiff_size() const { return tiff_.size(); }
    std::string byte_order() const { return {static_cast<char>(tiff_[0]), static_cast<char>(tiff_[1])}; }
    bool little_endian() const { return tiff_[0] == 'I'; }

    /* Raw 16/32-bit fields of the block (byte order, magic, IFD0 offset); throws when outside it. */
    std::uint16_t block_u16(std::uint64_t offset) const {
        require(offset, 2);
        return decode_u16(tiff_.data() + offset);
    }

    std::uint32_t block_u32(std::uint64_t offset) const {
        require(offset, 4);
        return decode_u32(tiff_.data() + offset);
    }

    /* Decodes a value that was copied out of the block; `index` selects one of several. */
    std::uint16_t u16(std::span<const std::uint8_t> bytes, std::size_t index = 0) const {
        if (2 * index + 2 > bytes.size()) {
            throw std::runtime_error("no SHORT at this index");
        }
        return decode_u16(bytes.data() + 2 * index);
    }

    std::uint32_t u32(std::span<const std::uint8_t> bytes, std::size_t index = 0) const {
        if (4 * index + 4 > bytes.size()) {
            throw std::runtime_error("no LONG at this index");
        }
        return decode_u32(bytes.data() + 4 * index);
    }

    std::uint32_t numerator(const ExifEntry& entry, std::size_t index = 0) const { return u32(entry.bytes, 2 * index); }

    std::uint32_t denominator(const ExifEntry& entry, std::size_t index = 0) const {
        return u32(entry.bytes, 2 * index + 1);
    }

    /* RATIONAL `index` of an entry as a real number. */
    double rational(const ExifEntry& entry, std::size_t index = 0) const {
        return static_cast<double>(numerator(entry, index)) / static_cast<double>(denominator(entry, index));
    }

    /* Text of an ASCII entry up to its first NUL. */
    static std::string ascii(const ExifEntry& entry) {
        const auto* const end =
            static_cast<const std::uint8_t*>(std::memchr(entry.bytes.data(), 0, entry.bytes.size()));
        const auto* const first = entry.bytes.data();
        const auto length = end != nullptr ? static_cast<std::size_t>(end - first) : entry.bytes.size();
        return std::string(first, first + length);
    }

    /* Whether [offset, offset + size) lies completely inside the block. */
    bool contains(std::uint64_t offset, std::uint64_t size) const { return offset + size <= tiff_.size(); }

    /* Parses the IFD at `offset`; nullopt when the directory or any of its values is not
       completely inside the block. */
    std::optional<ExifIfd> read_ifd(std::uint64_t offset) const {
        if (!contains(offset, 2)) {
            return std::nullopt;
        }
        const auto count = block_u16(offset);
        if (!contains(offset, 2 + 12 * static_cast<std::uint64_t>(count) + 4)) {
            return std::nullopt;
        }
        ExifIfd ifd;
        ifd.offset = static_cast<std::uint32_t>(offset);
        ifd.next_ifd = block_u32(offset + 2 + 12 * static_cast<std::uint64_t>(count));
        for (std::uint64_t index = 0; index < count; ++index) {
            const std::uint64_t at = offset + 2 + 12 * index;
            ExifEntry entry;
            entry.tag = block_u16(at);
            entry.type = block_u16(at + 2);
            entry.count = block_u32(at + 4);
            if (entry.type >= std::size(TYPE_SIZES) || TYPE_SIZES[entry.type] == 0) {
                return std::nullopt;
            }
            const std::uint64_t size = TYPE_SIZES[entry.type] * static_cast<std::uint64_t>(entry.count);
            entry.stored_inline = size <= 4;
            entry.offset = entry.stored_inline ? static_cast<std::uint32_t>(at + 8) : block_u32(at + 8);
            if (!contains(entry.offset, size)) {
                return std::nullopt;
            }
            entry.bytes.assign(tiff_.begin() + static_cast<std::ptrdiff_t>(entry.offset),
                               tiff_.begin() + static_cast<std::ptrdiff_t>(entry.offset + size));
            ifd.entries.push_back(std::move(entry));
        }
        return ifd;
    }

private:
    explicit ExifReader(std::span<const std::uint8_t> tiff)
        : tiff_(tiff) {
        if (tiff_.size() < 8 || !((tiff_[0] == 'I' && tiff_[1] == 'I') || (tiff_[0] == 'M' && tiff_[1] == 'M'))) {
            throw std::runtime_error("not a TIFF block");
        }
    }

    std::uint16_t decode_u16(const std::uint8_t* at) const {
        return little_endian() ? static_cast<std::uint16_t>(at[0] | at[1] << 8)
                               : static_cast<std::uint16_t>(at[0] << 8 | at[1]);
    }

    std::uint32_t decode_u32(const std::uint8_t* at) const {
        std::uint32_t value = 0;
        for (unsigned index = 0; index < 4; ++index) {
            value |= static_cast<std::uint32_t>(at[index]) << (8 * (little_endian() ? index : 3 - index));
        }
        return value;
    }

    void require(std::uint64_t offset, std::size_t size) const {
        if (!contains(offset, size)) {
            throw std::runtime_error("TIFF field outside the block");
        }
    }

    std::span<const std::uint8_t> tiff_;
};

/* One marker segment of a JPEG before the scan: `payload` excludes marker and length. */
struct Segment {
    std::uint8_t marker = 0;
    std::size_t position = 0; /* offset of the 0xFF byte */
    std::span<const std::uint8_t> payload;
};

/* The marker segments before SOS, in file order; empty for anything that is not a JPEG. */
inline std::vector<Segment> jpeg_segments(std::span<const std::uint8_t> jpeg) {
    std::vector<Segment> segments;
    if (jpeg.size() < 2 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
        return segments;
    }
    std::size_t position = 2;
    while (position + 2 <= jpeg.size() && jpeg[position] == 0xFF) {
        const std::uint8_t marker = jpeg[position + 1];
        if (marker == 0x00 || marker == 0x01 || marker == 0xD8 || marker == 0xD9 || marker == 0xDA ||
            (marker >= 0xD0 && marker <= 0xD7)) {
            if (marker == 0x00 || marker == 0xD9 || marker == 0xDA) {
                break;
            }
            position += 2; /* standalone marker without a length */
            continue;
        }
        if (position + 4 > jpeg.size()) {
            break;
        }
        const std::size_t length = static_cast<std::size_t>(jpeg[position + 2]) * 256 + jpeg[position + 3];
        if (length < 2 || position + 2 + length > jpeg.size()) {
            break;
        }
        segments.push_back({marker, position, jpeg.subspan(position + 4, length - 2)});
        position += 2 + length;
    }
    return segments;
}

inline bool has_prefix(std::span<const std::uint8_t> payload, const char* prefix, std::size_t length) {
    return payload.size() >= length && std::memcmp(payload.data(), prefix, length) == 0;
}

/* Payloads of every APPn segment that starts with `prefix`, in file order. */
inline std::vector<std::span<const std::uint8_t>> app_payloads(std::span<const std::uint8_t> jpeg,
                                                               std::uint8_t app_marker, const char* prefix,
                                                               std::size_t prefix_length) {
    std::vector<std::span<const std::uint8_t>> payloads;
    for (const Segment& segment : jpeg_segments(jpeg)) {
        if (segment.marker == app_marker && has_prefix(segment.payload, prefix, prefix_length)) {
            payloads.push_back(segment.payload);
        }
    }
    return payloads;
}

inline ExifReader ExifReader::from_jpeg(std::span<const std::uint8_t> jpeg) {
    for (const std::span<const std::uint8_t> payload : app_payloads(jpeg, 0xE1, "Exif\0\0", 6)) {
        return from_blob(payload);
    }
    throw std::runtime_error("no EXIF APP1 segment in the JPEG");
}

/* ---------- hand-built JPEG metadata, independent of the production writer ---------- */

inline void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool little_endian = true) {
    out.push_back(static_cast<std::uint8_t>(little_endian ? value & 0xFF : value >> 8));
    out.push_back(static_cast<std::uint8_t>(little_endian ? value >> 8 : value & 0xFF));
}

inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool little_endian = true) {
    for (unsigned index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * (little_endian ? index : 3 - index))));
    }
}

/* The same JPEG with one more marker segment right after SOI. */
inline std::vector<std::uint8_t> with_segment_after_soi(const std::vector<std::uint8_t>& jpeg, std::uint8_t marker,
                                                        const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
    out.push_back(0xFF);
    out.push_back(marker);
    append_u16(out, static_cast<std::uint16_t>(payload.size() + 2), false); /* segment lengths are big-endian */
    out.insert(out.end(), payload.begin(), payload.end());
    out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
    return out;
}

/* A JPEG whose only EXIF is an IFD0 with one entry of the given shape. */
inline std::vector<std::uint8_t> with_ifd0_entry(const std::vector<std::uint8_t>& jpeg, std::uint16_t tag,
                                                 std::uint16_t type, std::uint32_t count, std::uint32_t value,
                                                 bool little_endian = true) {
    const std::uint8_t byte_order = static_cast<std::uint8_t>(little_endian ? 'I' : 'M');
    std::vector<std::uint8_t> blob{'E', 'x', 'i', 'f', 0, 0, byte_order, byte_order};
    append_u16(blob, 42, little_endian);
    append_u32(blob, 8, little_endian);
    append_u16(blob, 1, little_endian); /* one entry */
    append_u16(blob, tag, little_endian);
    append_u16(blob, type, little_endian);
    append_u32(blob, count, little_endian);
    if (type == TIFF_SHORT) { /* the value sits in the first two bytes of a four-byte field */
        append_u16(blob, static_cast<std::uint16_t>(value), little_endian);
        append_u16(blob, 0, little_endian);
    } else {
        append_u32(blob, value, little_endian);
    }
    append_u32(blob, 0, little_endian); /* no next IFD */
    return with_segment_after_soi(jpeg, 0xE1, blob);
}

/* A JPEG whose only EXIF is an IFD0 holding nothing but an Orientation tag. */
inline std::vector<std::uint8_t> with_orientation(const std::vector<std::uint8_t>& jpeg, std::uint16_t orientation,
                                                  bool little_endian = true) {
    return with_ifd0_entry(jpeg, TAG_ORIENTATION, TIFF_SHORT, 1, orientation, little_endian);
}

/* One APP2 "ICC_PROFILE" chunk, right after SOI. */
inline std::vector<std::uint8_t> with_icc_chunk(const std::vector<std::uint8_t>& jpeg, std::uint8_t sequence,
                                                std::uint8_t total, std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> payload{'I', 'C', 'C', '_', 'P', 'R', 'O', 'F', 'I', 'L', 'E', 0, sequence, total};
    payload.insert(payload.end(), data.begin(), data.end());
    return with_segment_after_soi(jpeg, 0xE2, payload);
}

/* The same JPEG with `profile` in APP2 "ICC_PROFILE" chunks of at most `chunk_size` bytes. */
inline std::vector<std::uint8_t> with_icc_profile(const std::vector<std::uint8_t>& jpeg,
                                                  const std::vector<std::uint8_t>& profile, std::size_t chunk_size) {
    const std::size_t chunks = (profile.size() + chunk_size - 1) / chunk_size;
    std::vector<std::uint8_t> out = jpeg;
    /* Every chunk goes in behind SOI, so add them from the last to the first. */
    for (std::size_t index = chunks; index > 0; --index) {
        const std::size_t start = (index - 1) * chunk_size;
        const std::size_t size = std::min(chunk_size, profile.size() - start);
        out = with_icc_chunk(out, static_cast<std::uint8_t>(index), static_cast<std::uint8_t>(chunks),
                             std::span<const std::uint8_t>(profile).subspan(start, size));
    }
    return out;
}

/* The ICC profile of a JPEG, or empty when the "ICC_PROFILE" chunks do not form the complete
   1..n sequence they announce. */
inline std::vector<std::uint8_t> icc_profile_of(std::span<const std::uint8_t> jpeg) {
    std::map<unsigned, std::span<const std::uint8_t>> chunks;
    unsigned total = 0;
    for (const std::span<const std::uint8_t> payload : app_payloads(jpeg, 0xE2, "ICC_PROFILE\0", 12)) {
        if (payload.size() < 14) {
            return {};
        }
        total = payload[13];
        chunks.emplace(payload[12], payload.subspan(14));
    }
    std::vector<std::uint8_t> profile;
    for (unsigned sequence = 1; sequence <= total; ++sequence) {
        if (!chunks.contains(sequence)) {
            return {};
        }
        profile.insert(profile.end(), chunks[sequence].begin(), chunks[sequence].end());
    }
    return total == 0 || chunks.size() != total ? std::vector<std::uint8_t>{} : profile;
}

} // namespace spoofiq_test

#endif // SPOOFIQ_TESTS_EXIF_TEST_PARSER_HPP
