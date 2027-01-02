/* TEST-3: batch orchestrator — numbering, sorted order, the overwrite policy,
   corrupt input and cancellation, without any threading or UI. */
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/io/metadata_io.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "exif_test_parser.hpp"

namespace {

namespace fs = std::filesystem;
using aw::spoofiq::DevicePreset;
using aw::spoofiq::core::ExifData;
using aw::spoofiq::proc::BatchOrchestrator;
using aw::spoofiq::proc::MetadataVariation;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::TempDir;
using Options = BatchOrchestrator::Options;
using Variation = MetadataVariation;

struct Run {
    std::atomic<bool> cancel{false};
    std::atomic<int> processed{0};
};

/* A folder with `count` JPEGs whose names sort as photo_00 .. photo_(count-1). */
std::vector<fs::path> make_inputs(const fs::path& in, int count) {
    std::vector<fs::path> inputs;
    for (int i = 0; i < count; ++i) {
        inputs.push_back(in / std::format("photo_{:02d}.jpg", i));
        aw::spoofiq::tests::support::write_image(inputs.back(), i);
    }
    return inputs;
}

/* Writes bytes that are not an image, so any change to the file is obvious. */
void write_sentinel(const fs::path& path) {
    std::ofstream out(path, std::ios::binary);
    out << "sentinel: this file was here before the batch ran";
}

std::string read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("Batch numbers its outputs IMG_0001.. in sorted input order", "[batch][orchestrator]") {
    TempDir dir("sorted");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);

    /* Written in an order that is not sorted, in three formats, with files around them that are no input. */
    aw::spoofiq::tests::support::write_image(in / "c.jpg", 2);
    aw::spoofiq::tests::support::write_image(in / "a.png", 0, Format::png);
    aw::spoofiq::tests::support::write_image(in / "b.bmp", 1, Format::bmp);
    aw::spoofiq::tests::support::write_image(in / "d.jpeg", 3);
    {
        std::ofstream(in / "notes.txt") << "not an image";
    }
    aw::spoofiq::tests::support::write_image(in / ".hidden.jpg", 9);
    fs::create_directories(in / "sub");
    aw::spoofiq::tests::support::write_image(in / "sub" / "nested.png", 8, Format::png);

    const auto found = BatchOrchestrator::collect_image_files(in);
    REQUIRE(found);
    REQUIRE(found->size() == 4);
    CHECK((*found)[0].filename() == "a.png");
    CHECK((*found)[1].filename() == "b.bmp");
    CHECK((*found)[2].filename() == "c.jpg");
    CHECK((*found)[3].filename() == "d.jpeg");

    /* Passed in reverse on purpose: the batch sorts, whatever the caller gives. */
    Run run;
    const auto result = BatchOrchestrator::process_batch(*found, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 4);
    CHECK(result->error_count == 0);
    CHECK(result->processed_count == 4);
    CHECK(run.processed.load() == 4);
    CHECK(result->error_messages.empty());

    /* Width 20 + tag (see write_image) tells which input each output came from. */
    for (int index = 1; index <= 4; ++index) {
        const auto size =
            aw::spoofiq::tests::support::image_size(out / aw::spoofiq::tests::support::output_name(index));
        REQUIRE(size.has_value());
        CHECK(size->first == 20 + (index - 1));
        CHECK(size->second == 24);
    }
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg", "IMG_0004.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(out) == expected); // no temp file left behind
    CHECK(BatchOrchestrator::find_next_index(out) == 5);
}

TEST_CASE("Batch honours the start index", "[batch][orchestrator]") {
    TempDir dir("start_index");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out"; // the caller creates the output folder (CLI and panel do)
    fs::create_directories(in);
    fs::create_directories(out);
    const auto inputs = make_inputs(in, 3);

    Run run;
    const auto result = BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{.start_index = 100}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 3);
    CHECK(aw::spoofiq::tests::support::image_size(out / "IMG_0100.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::image_size(out / "IMG_0101.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::image_size(out / "IMG_0102.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::list_files(out).size() == 3);
    CHECK(BatchOrchestrator::find_next_index(out) == 103);

    /* A second batch into another folder starts where it is told (the CLI flag is covered in cli_tests). */
    const fs::path out2 = dir.path() / "out2";
    fs::create_directories(out2);
    Run run2;
    const auto second = BatchOrchestrator::process_batch(inputs, out2, aw::spoofiq::tests::support::test_preset(),
                                                         Options{.start_index = 7}, run2.cancel, run2.processed);
    REQUIRE(second);
    CHECK(second->success_count == 3);
    CHECK(aw::spoofiq::tests::support::image_size(out2 / "IMG_0007.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::image_size(out2 / "IMG_0008.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::image_size(out2 / "IMG_0009.jpg").has_value());
}

TEST_CASE("A corrupt file fails with an error and leaves no numbering gap", "[batch][orchestrator]") {
    TempDir dir("corrupt");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);

    aw::spoofiq::tests::support::write_image(in / "a.jpg", 0);
    aw::spoofiq::tests::support::write_corrupt_image(in / "broken.jpg");
    aw::spoofiq::tests::support::write_image(in / "c.jpg", 2);
    aw::spoofiq::tests::support::write_image(in / "d.jpg", 3);
    {
        std::ofstream(in / "empty.png", std::ios::binary);
    } // zero bytes

    const auto inputs = BatchOrchestrator::collect_image_files(in);
    REQUIRE(inputs);
    REQUIRE(inputs->size() == 5);

    Run run;
    const auto result = BatchOrchestrator::process_batch(*inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 3);
    CHECK(result->error_count == 2);
    CHECK(result->processed_count == 5);
    CHECK(result->error_messages.size() == 2);
    CHECK(result->error_messages[0].contains("broken.jpg"));
    CHECK(result->error_messages[1].contains("empty.png"));

    /* a -> IMG_0001, c -> IMG_0002, d -> IMG_0003: the failed files took no index. */
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0001.jpg") == 20);
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0002.jpg") == 22);
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0003.jpg") == 23);
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(out) == expected);
    CHECK(BatchOrchestrator::find_next_index(out) == 4);
}

TEST_CASE("skip_existing leaves an existing IMG_XXXX file alone and writes to the next free index",
          "[batch][orchestrator][policy]") {
    TempDir dir("skip_on");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    const auto inputs = make_inputs(in, 3);
    write_sentinel(out / "IMG_0002.jpg");
    write_sentinel(out / "IMG_0003.jpg");

    Run run;
    const auto result =
        BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                         Options{.start_index = 1, .skip_existing = true}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 3);
    CHECK(result->error_count == 0);

    /* a -> IMG_0001, b -> IMG_0004 (2 and 3 are taken), c -> IMG_0005 */
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0001.jpg") == 20);
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0004.jpg") == 21);
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0005.jpg") == 22);
    CHECK(read_bytes(out / "IMG_0002.jpg") == read_bytes(out / "IMG_0003.jpg"));
    CHECK(read_bytes(out / "IMG_0002.jpg").starts_with("sentinel"));
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg", "IMG_0004.jpg",
                                            "IMG_0005.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(out) == expected);
    CHECK(BatchOrchestrator::find_next_index(out) == 6);
}

TEST_CASE("Without skip_existing an existing IMG_XXXX file is never overwritten", "[batch][orchestrator][policy]") {
    TempDir dir("skip_off");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    const auto inputs = make_inputs(in, 3);
    write_sentinel(out / "IMG_0002.jpg");

    Run run;
    const auto result =
        BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                         Options{.start_index = 1, .skip_existing = false}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 2);
    CHECK(result->error_count == 1);
    CHECK(result->error_messages.size() == 1);
    CHECK(result->error_messages[0].contains("IMG_0002.jpg"));
    CHECK(result->error_messages[0].contains("already exists"));

    /* a -> IMG_0001, b fails, c -> IMG_0003 */
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0001.jpg") == 20);
    CHECK(aw::spoofiq::tests::support::width_of(out / "IMG_0003.jpg") == 22);
    CHECK(read_bytes(out / "IMG_0002.jpg").starts_with("sentinel"));
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(out) == expected);
}

TEST_CASE("find_next_index ignores everything that is not exactly IMG_ + four digits", "[batch][orchestrator]") {
    TempDir dir("next_index");
    const fs::path out = dir.path() / "out";
    fs::create_directories(out);
    for (const char* name : {"IMG_test.jpg", "IMG_12.jpg", "IMG_0007.jpg", "IMG_0100.JPG", "IMG_00000012.jpg",
                             "IMG_0050.jpg.bak", "XIMG_0099.jpg", "img_0200.jpg", "IMG_-004.jpg", "IMG_000a.jpg"}) {
        {
            std::ofstream(out / name) << "x";
        }
    }
    fs::create_directories(out / "IMG_0300.jpg"); // a folder with such a name is not an output

    REQUIRE_NOTHROW(BatchOrchestrator::find_next_index(out));
    CHECK(BatchOrchestrator::find_next_index(out) == 101);

    const fs::path empty = dir.path() / "empty";
    fs::create_directories(empty);
    CHECK(BatchOrchestrator::find_next_index(empty) == 1);
    CHECK(BatchOrchestrator::find_next_index(dir.path() / "does_not_exist") == 1);
}

TEST_CASE("Cancelling mid-batch leaves a valid partial output", "[batch][orchestrator]") {
    TempDir dir("cancel");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    constexpr int total = 40;
    std::vector<fs::path> inputs;
    for (int i = 0; i < total; ++i) {
        inputs.push_back(in / std::format("photo_{:02d}.jpg", i));
        aw::spoofiq::tests::support::write_image(inputs.back(), i % 200, Format::jpeg, 128);
    }
    const auto files = BatchOrchestrator::collect_image_files(in);
    REQUIRE(files);
    REQUIRE(files->size() == total);

    Run run;
    std::expected<BatchOrchestrator::BatchResult, std::string> result;
    std::thread batch([&] {
        result = BatchOrchestrator::process_batch(*files, out, aw::spoofiq::tests::support::test_preset(), Options{},
                                                  run.cancel, run.processed);
    });

    /* Cancel as soon as the first file is done: the batch must stop before the next one. */
    while (run.processed.load() < 1) {
        std::this_thread::yield();
    }
    run.cancel.store(true);
    batch.join();

    REQUIRE(result);
    CHECK(result->cancelled);
    CHECK(result->error_count == 0);
    const int processed = run.processed.load();
    CHECK(processed >= 1);
    CHECK(processed < total);
    CHECK(result->processed_count == processed);
    CHECK(result->success_count == processed);

    /* IMG_0001 .. IMG_processed, each a complete file in input order, and nothing else. */
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(out, processed));
    for (int index = 1; index <= processed; ++index) {
        const auto size =
            aw::spoofiq::tests::support::image_size(out / aw::spoofiq::tests::support::output_name(index));
        REQUIRE(size.has_value());
        CHECK(size->first == 20 + (index - 1));
        CHECK(size->second == 128);
    }
}

TEST_CASE("A batch that was cancelled before it started writes nothing", "[batch][orchestrator]") {
    TempDir dir("cancel_first");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    const auto inputs = make_inputs(in, 3);

    Run run;
    run.cancel.store(true);
    const auto result = BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->cancelled);
    CHECK(result->processed_count == 0);
    CHECK(aw::spoofiq::tests::support::list_files(out).empty());
}

TEST_CASE("collect_image_files reports a folder it cannot read instead of throwing", "[batch][orchestrator]") {
    TempDir dir("collect");
    CHECK_FALSE(BatchOrchestrator::collect_image_files(dir.path() / "missing").has_value());
    const auto message = BatchOrchestrator::collect_image_files(dir.path() / "missing").error();
    CHECK(message.contains("Cannot read folder"));

    aw::spoofiq::tests::support::write_image(dir.path() / "file.jpg", 0);
    CHECK_FALSE(BatchOrchestrator::collect_image_files(dir.path() / "file.jpg").has_value()); // a file, not a folder
    CHECK(BatchOrchestrator::collect_image_files(dir.path() / "file.jpg").error().contains("Cannot read folder"));

    /* Extensions match regardless of case; anything else is not an input. */
    CHECK(BatchOrchestrator::is_supported_image("photo.JPG"));
    CHECK_FALSE(BatchOrchestrator::is_supported_image("photo.TIFF")); // TIFF cannot be decoded
    CHECK_FALSE(BatchOrchestrator::is_supported_image("photo.gif"));
    CHECK_FALSE(BatchOrchestrator::is_supported_image("photo"));
    CHECK_FALSE(BatchOrchestrator::is_supported_image("archive.zip"));
}

TEST_CASE("TIFF files are not inputs, but are reported as unsupported", "[batch][orchestrator][tiff]") {
    using aw::spoofiq::tests::support::list_files;
    using aw::spoofiq::tests::support::output_name;
    TempDir dir("tiff");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    aw::spoofiq::tests::support::write_image(in / "a.jpg", 0);
    aw::spoofiq::tests::support::write_image(in / "b.png", 1, Format::png);
    {
        std::ofstream(in / "scan.tif", std::ios::binary) << "not really a tiff";
    }
    {
        std::ofstream(in / "photo.TIFF", std::ios::binary) << "not really a tiff either";
    }

    /* The decoder has no TIFF support, so a TIFF is never collected, whatever its content. */
    CHECK(std::ranges::find(BatchOrchestrator::supported_extensions(), ".tif") ==
          BatchOrchestrator::supported_extensions().end());
    CHECK(BatchOrchestrator::supported_extensions() == std::vector<std::string>{".jpg", ".jpeg", ".png", ".bmp"});

    std::vector<fs::path> unsupported;
    const auto inputs = BatchOrchestrator::collect_image_files(in, &unsupported);
    REQUIRE(inputs);
    REQUIRE(inputs->size() == 2);
    CHECK((*inputs)[0].filename() == "a.jpg");
    CHECK((*inputs)[1].filename() == "b.png");
    REQUIRE(unsupported.size() == 2);
    CHECK(unsupported[0].filename() == "photo.TIFF"); // sorted
    CHECK(unsupported[1].filename() == "scan.tif");

    /* Without the out-parameter nothing changes for the caller. */
    const auto plain = BatchOrchestrator::collect_image_files(in);
    REQUIRE(plain);
    CHECK(plain->size() == 2);

    Run run;
    const auto result = BatchOrchestrator::process_batch(*inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{}, run.cancel, run.processed);
    REQUIRE(result);
    CHECK(result->success_count == 2);
    CHECK(result->error_count == 0);
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg"};
    CHECK(list_files(out) == expected);
    CHECK(aw::spoofiq::tests::support::width_of(out / output_name(1)) == 20);
    CHECK(aw::spoofiq::tests::support::width_of(out / output_name(2)) == 21);
}

/* ---------- the metadata variation (F-1, F-2) ---------- */

namespace {

using spoofiq_test::ExifEntry;
using spoofiq_test::ExifIfd;
using spoofiq_test::ExifReader;

struct Position {
    double latitude = 0.0;
    double longitude = 0.0;
};

/* Position and times of an output JPEG, read with the test parser (not the production reader). */
struct OutputMetadata {
    std::optional<Position> position; // nullopt: the file has no GPS IFD
    std::string taken;
    std::string original;
    std::string digitized;
    std::string offset; // OffsetTimeOriginal
    std::map<std::uint16_t, ExifEntry> entries;
};

std::vector<std::uint8_t> read_jpeg(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

const ExifEntry& entry(const ExifIfd& ifd, std::uint16_t tag) {
    const ExifEntry* found = ifd.find(tag);
    if (found == nullptr) {
        FAIL(std::format("no entry for tag 0x{:04X}", tag));
    }
    return *found;
}

template <typename T>
void collect(const std::optional<T>& ifd, std::map<std::uint16_t, ExifEntry>& into) {
    REQUIRE(ifd.has_value());
    for (const ExifEntry& exif_entry : ifd->entries) {
        into.emplace(exif_entry.tag, exif_entry);
    }
}

OutputMetadata read_output(const std::vector<std::uint8_t>& jpeg) {
    const ExifReader reader = ExifReader::from_jpeg(jpeg);
    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    const auto exif_ifd = reader.read_ifd(reader.u32(entry(*ifd0, spoofiq_test::TAG_EXIF_IFD_POINTER).bytes));
    REQUIRE(exif_ifd.has_value());

    OutputMetadata metadata;
    metadata.taken = ExifReader::ascii(entry(*ifd0, spoofiq_test::TAG_DATETIME));
    metadata.original = ExifReader::ascii(entry(*exif_ifd, spoofiq_test::TAG_DATETIME_ORIGINAL));
    metadata.digitized = ExifReader::ascii(entry(*exif_ifd, spoofiq_test::TAG_DATETIME_DIGITIZED));
    metadata.offset = ExifReader::ascii(entry(*exif_ifd, spoofiq_test::TAG_OFFSET_TIME_ORIGINAL));
    collect(ifd0, metadata.entries);
    collect(exif_ifd, metadata.entries);
    if (const ExifEntry* gps_pointer = ifd0->find(spoofiq_test::TAG_GPS_IFD_POINTER)) {
        const auto gps_ifd = reader.read_ifd(reader.u32(gps_pointer->bytes));
        REQUIRE(gps_ifd.has_value());
        collect(gps_ifd, metadata.entries);
        const auto decimal = [&](std::uint16_t tag) {
            const ExifEntry& value = entry(*gps_ifd, tag);
            return reader.rational(value, 0) + reader.rational(value, 1) / 60.0 + reader.rational(value, 2) / 3600.0;
        };
        Position position;
        position.latitude = decimal(spoofiq_test::TAG_GPS_LATITUDE);
        position.longitude = decimal(spoofiq_test::TAG_GPS_LONGITUDE);
        if (ExifReader::ascii(entry(*gps_ifd, spoofiq_test::TAG_GPS_LATITUDE_REF)) == "S") {
            position.latitude = -position.latitude;
        }
        if (ExifReader::ascii(entry(*gps_ifd, spoofiq_test::TAG_GPS_LONGITUDE_REF)) == "W") {
            position.longitude = -position.longitude;
        }
        metadata.position = position;
    }
    return metadata;
}

OutputMetadata read_output(const fs::path& path) {
    return read_output(read_jpeg(path));
}

/* Great-circle distance in metres (haversine, mean Earth radius). */
double metres_between(const Position& a, const Position& b) {
    constexpr double earth_radius = 6371008.8;
    const auto rad = [](double degrees) { return degrees * 3.14159265358979323846 / 180.0; };
    const double dlat = rad(b.latitude - a.latitude);
    const double dlon = rad(b.longitude - a.longitude);
    const double h = std::sin(dlat / 2) * std::sin(dlat / 2) +
                     std::cos(rad(a.latitude)) * std::cos(rad(b.latitude)) * std::sin(dlon / 2) * std::sin(dlon / 2);
    return 2.0 * earth_radius * std::asin(std::sqrt(h));
}

/* "YYYY:MM:DD HH:MM:SS" as a count of seconds since the epoch of that calendar, whatever the
   zone: only differences matter here. (days_from_civil by Howard Hinnant.) */
std::int64_t seconds_of(const std::string& text) {
    const auto number = [&](std::size_t at) { return std::stoll(text.substr(at, 2)); };
    const std::int64_t year = std::stoll(text.substr(0, 4));
    const std::int64_t month = number(5);
    const std::int64_t day = number(8);
    const std::int64_t y = year - (month <= 2 ? 1 : 0);
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::int64_t year_of_era = y - era * 400;
    const std::int64_t day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const std::int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    const std::int64_t days = era * 146097 + day_of_era - 719468;
    return days * 86400 + number(11) * 3600 + number(14) * 60 + number(17);
}

/* The local wall clock as the same count of seconds. */
std::int64_t local_seconds_now() {
    const std::time_t now = std::time(nullptr);
#ifdef _MSC_VER
    std::tm buffer{};
    static_cast<void>(::localtime_s(&buffer, &now));
    const std::tm* local = &buffer;
#else
    const std::tm* local = std::localtime(&now);
#endif
    REQUIRE(local != nullptr);
    return seconds_of(std::format("{:04}:{:02}:{:02} {:02}:{:02}:{:02}", local->tm_year + 1900, local->tm_mon + 1,
                                  local->tm_mday, local->tm_hour, local->tm_min, local->tm_sec));
}

bool looks_like_exif_time(const std::string& text) {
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

bool looks_like_utc_offset(const std::string& text) {
    const auto digits = [](const std::string& part) {
        return std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    return text.size() == 6 && (text[0] == '+' || text[0] == '-') && text[3] == ':' && digits(text.substr(1, 2)) &&
           digits(text.substr(4, 2));
}

/* The five tags the writer stamps a moment into (plus the DateTime of IFD0): they are what
   differs between two runs, everything else has to be the same bytes. */
bool is_time_tag(std::uint16_t tag) {
    return tag == 0x0132 || tag == 0x9003 || tag == 0x9004 || tag == 0x9010 || tag == 0x9011 || tag == 0x9012;
}

bool same_entry(const ExifEntry& a, const ExifEntry& b) {
    return a.type == b.type && a.count == b.count && a.bytes == b.bytes;
}

/* The EXIF blob v1.1.0 wrote for this preset and image size: ExifData built field by field
   from the preset, the way process_file() did before the variation existed. */
std::map<std::uint16_t, ExifEntry> v1_1_0_entries(int width, int height) {
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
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
    exif.orientation = 1;
    exif.pixel_x_dimension = static_cast<std::uint32_t>(width);
    exif.pixel_y_dimension = static_cast<std::uint32_t>(height);
    const std::vector<std::uint8_t> blob = aw::spoofiq::io::MetadataIO::build_exif_blob(exif);
    std::map<std::uint16_t, ExifEntry> entries;
    const ExifReader reader = ExifReader::from_blob(blob);
    const auto ifd0 = reader.read_ifd(8);
    const auto exif_ifd = reader.read_ifd(reader.u32(entry(*ifd0, spoofiq_test::TAG_EXIF_IFD_POINTER).bytes));
    const auto gps_ifd = reader.read_ifd(reader.u32(entry(*ifd0, spoofiq_test::TAG_GPS_IFD_POINTER).bytes));
    collect(ifd0, entries);
    collect(exif_ifd, entries);
    collect(gps_ifd, entries);
    return entries;
}

Options varied(const Variation& variation) {
    return Options{.variation = variation};
}

} // namespace

TEST_CASE("Without a variation a batch writes the preset's position and the moment of processing, as in v1.1.0",
          "[batch][variation]") {
    using aw::spoofiq::tests::support::output_name;
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
    CHECK_FALSE(Variation{}.is_active());
    CHECK_FALSE(Variation{}.varies_gps());
    CHECK_FALSE(Variation{}.varies_time());
    CHECK(Variation{}.validation_error().empty());

    /* Every file gets the preset, and no time of its own: the writer stamps "now" into it. */
    for (const int index : {1, 2, 7, 100, 9999}) {
        const ExifData exif = BatchOrchestrator::metadata_for(preset, Options{}, index);
        CHECK(exif.latitude == static_cast<float>(preset.base_latitude));
        CHECK(exif.longitude == static_cast<float>(preset.base_longitude));
        CHECK(exif.datetime.empty());
        CHECK(exif.datetime_original.empty());
        CHECK(exif.datetime_digitized.empty());
        CHECK(exif.gps_datetime.empty());
        CHECK(exif.make == preset.make);
        CHECK(exif.lens_model == preset.lens_model);
        CHECK(exif.fnumber == preset.f_number);
    }

    TempDir dir("no_variation");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    make_inputs(in, 3);
    Run run;
    const std::int64_t before = local_seconds_now();
    const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                         preset, Options{}, run.cancel, run.processed);
    const std::int64_t after = local_seconds_now();
    REQUIRE(result);
    CHECK(result->success_count == 3);

    /* The same tags with the same bytes as v1.1.0 wrote them, except the moment itself, which
       is "now" once per file, in all three time tags. No tag was added. */
    for (int index = 1; index <= 3; ++index) {
        const OutputMetadata metadata = read_output(out / output_name(index));
        REQUIRE(metadata.position.has_value());
        CHECK(metadata.position->latitude == Catch::Approx(preset.base_latitude).margin(1e-6));
        CHECK(metadata.position->longitude == Catch::Approx(preset.base_longitude).margin(1e-6));
        CHECK(metadata.taken == metadata.original);
        CHECK(metadata.taken == metadata.digitized);
        CHECK(looks_like_exif_time(metadata.taken));
        CHECK(looks_like_utc_offset(metadata.offset));
        const std::int64_t stamped = seconds_of(metadata.taken);
        CHECK(stamped >= before - 1);
        CHECK(stamped <= after + 1);

        const std::map<std::uint16_t, ExifEntry> expected = v1_1_0_entries(20 + index - 1, 24);
        REQUIRE(metadata.entries.size() == expected.size());
        for (const auto& [tag, expected_entry] : expected) {
            INFO(std::format("tag 0x{:04X}", tag));
            REQUIRE(metadata.entries.contains(tag));
            if (is_time_tag(tag)) {
                CHECK(metadata.entries.at(tag).type == expected_entry.type);
            } else {
                CHECK(same_entry(metadata.entries.at(tag), expected_entry));
            }
        }
    }
}

TEST_CASE("Each file after the first carries a time shifted by exactly N seconds", "[batch][variation]") {
    using aw::spoofiq::tests::support::output_name;
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
    const Variation forward{.base_datetime = "2024-09-30T14:23:45", .shift_timestamp = true, .shift_seconds = 30};

    SECTION("Through metadata_for(): the first file is the base, every index after it adds the shift") {
        const char* const expected[]{"2024:09:30 14:23:45", "2024:09:30 14:24:15", "2024:09:30 14:24:45",
                                     "2024:09:30 14:25:15"};
        for (int index = 1; index <= 4; ++index) {
            const ExifData exif = BatchOrchestrator::metadata_for(preset, varied(forward), index);
            CHECK(exif.datetime == expected[index - 1]);
            CHECK(exif.datetime_original == expected[index - 1]);
            CHECK(exif.datetime_digitized == expected[index - 1]);
            CHECK(exif.gps_datetime == expected[index - 1]);
        }
    }

    SECTION("A negative shift goes back in time") {
        const Variation back{.base_datetime = "2024-09-30 14:23:45", .shift_timestamp = true, .shift_seconds = -3600};
        const ExifData first = BatchOrchestrator::metadata_for(preset, varied(back), 1);
        const ExifData second = BatchOrchestrator::metadata_for(preset, varied(back), 2);
        const ExifData third = BatchOrchestrator::metadata_for(preset, varied(back), 3);
        CHECK(first.datetime == "2024:09:30 14:23:45");
        CHECK(second.datetime == "2024:09:30 13:23:45");
        CHECK(third.datetime == "2024:09:30 12:23:45");
    }

    SECTION("The base belongs to the start index of the batch, whatever it is") {
        Options options = varied(forward);
        options.start_index = 100;
        CHECK(BatchOrchestrator::metadata_for(preset, options, 100).datetime == "2024:09:30 14:23:45");
        CHECK(BatchOrchestrator::metadata_for(preset, options, 103).datetime == "2024:09:30 14:25:15");
        CHECK(BatchOrchestrator::metadata_for(preset, options, 101).datetime == "2024:09:30 14:24:15");
    }

    SECTION("Days, months and years roll over, and the extreme shifts stay exact") {
        const Variation new_year{.base_datetime = "2024-12-31T23:59:50", .shift_timestamp = true, .shift_seconds = 20};
        CHECK(BatchOrchestrator::metadata_for(preset, varied(new_year), 1).datetime == "2024:12:31 23:59:50");
        CHECK(BatchOrchestrator::metadata_for(preset, varied(new_year), 2).datetime == "2025:01:01 00:00:10");
        CHECK(BatchOrchestrator::metadata_for(preset, varied(new_year), 3).datetime == "2025:01:01 00:00:30");

        const Variation day(Variation{.base_datetime = "2024-01-31T12:00:00",
                                      .shift_timestamp = true,
                                      .shift_seconds = Variation::max_shift_seconds});
        CHECK(BatchOrchestrator::metadata_for(preset, varied(day), 1).datetime == "2024:01:31 12:00:00");
        CHECK(BatchOrchestrator::metadata_for(preset, varied(day), 2).datetime == "2024:02:01 12:00:00");
        CHECK(BatchOrchestrator::metadata_for(preset, varied(day), 32).datetime == "2024:03:02 12:00:00");
        Variation back = day;
        back.shift_seconds = -Variation::max_shift_seconds;
        CHECK(BatchOrchestrator::metadata_for(preset, varied(back), 2).datetime == "2024:01:30 12:00:00");
    }

    SECTION("A base time alone gives every file the same time, the oldest v1.0.0 option made real") {
        const Variation fixed{.base_datetime = "2024-09-30T14:23:45"};
        for (const int index : {1, 2, 3, 4000}) {
            CHECK(BatchOrchestrator::metadata_for(preset, varied(fixed), index).datetime == "2024:09:30 14:23:45");
        }
        CHECK(fixed.varies_time());
        CHECK_FALSE(fixed.varies_gps());
        CHECK(fixed.is_active());
    }

    SECTION("Written into the files: all three EXIF times and the UTC offset follow") {
        TempDir dir("shift_run");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        make_inputs(in, 4);
        Run run;
        const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                             preset, varied(forward), run.cancel, run.processed);
        REQUIRE(result);
        CHECK(result->success_count == 4);
        const char* const expected[]{"2024:09:30 14:23:45", "2024:09:30 14:24:15", "2024:09:30 14:24:45",
                                     "2024:09:30 14:25:15"};
        for (int index = 1; index <= 4; ++index) {
            const OutputMetadata metadata = read_output(out / output_name(index));
            CHECK(metadata.taken == expected[index - 1]);
            CHECK(metadata.original == expected[index - 1]);
            CHECK(metadata.digitized == expected[index - 1]);
            CHECK(looks_like_utc_offset(metadata.offset));
            CHECK(metadata.offset == read_output(out / output_name(1)).offset); // no zone change in two minutes
        }
        /* The position is not varied: still the preset's. */
        CHECK(read_output(out / output_name(3)).position->latitude == Catch::Approx(preset.base_latitude).margin(1e-6));
    }
}

TEST_CASE("The jitter moves each file by at most N seconds, either way", "[batch][variation]") {
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
    const Variation jitter{.base_datetime = "2024-09-30T14:23:45", .jitter_seconds = 300, .seed = 7};
    CHECK(jitter.varies_time());
    CHECK_FALSE(jitter.varies_gps());
    const std::int64_t base = seconds_of("2024:09:30 14:23:45");
    int positive = 0;
    int negative = 0;
    int zero = 0;
    int far = 0;
    std::int64_t total_magnitude = 0;
    constexpr int files = 600;
    for (int index = 1; index <= files; ++index) {
        const ExifData exif = BatchOrchestrator::metadata_for(preset, varied(jitter), index);
        const std::int64_t delta = seconds_of(exif.datetime) - base;
        INFO("index " << index << " has " << exif.datetime);
        CHECK(delta >= -300);
        CHECK(delta <= 300);
        CHECK(exif.datetime_original == exif.datetime);
        CHECK(exif.gps_datetime == exif.datetime);
        positive += delta > 0 ? 1 : 0;
        negative += delta < 0 ? 1 : 0;
        zero += delta == 0 ? 1 : 0;
        far += std::fabs(static_cast<double>(delta)) > 150 ? 1 : 0;
        total_magnitude += delta < 0 ? -delta : delta;
    }
    /* Uniform over the 601 values of -300..300: about half either side, about half beyond half
       the amplitude, a mean magnitude near 150. */
    CHECK(positive > files / 4);
    CHECK(negative > files / 4);
    CHECK(zero <= 5);
    CHECK(far > files * 45 / 100);
    CHECK(far < files * 55 / 100);
    const double mean_magnitude = static_cast<double>(total_magnitude) / files;
    CHECK(mean_magnitude > 140.0);
    CHECK(mean_magnitude < 160.0);

    SECTION("Jitter and shift add up") {
        const Variation both{.base_datetime = "2024-09-30T14:23:45",
                             .shift_timestamp = true,
                             .shift_seconds = 60,
                             .jitter_seconds = 10,
                             .seed = 3};
        for (int index = 1; index <= 50; ++index) {
            const std::int64_t delta =
                seconds_of(BatchOrchestrator::metadata_for(preset, varied(both), index).datetime) - base;
            CHECK(delta >= 60 * (index - 1) - 10);
            CHECK(delta <= 60 * (index - 1) + 10);
        }
    }

    SECTION("The largest jitter stays inside its bounds") {
        const Variation large{
            .base_datetime = "2024-09-30T14:23:45", .jitter_seconds = Variation::max_jitter_seconds, .seed = 1};
        bool low = false;
        bool high = false;
        for (int index = 1; index <= 200; ++index) {
            const std::int64_t delta =
                seconds_of(BatchOrchestrator::metadata_for(preset, varied(large), index).datetime) - base;
            CHECK(delta >= -3600);
            CHECK(delta <= 3600);
            low = low || delta < -3000;
            high = high || delta > 3000;
        }
        CHECK(low);
        CHECK(high);
    }

    SECTION("A jitter of 0 varies nothing") {
        CHECK_FALSE(Variation{.jitter_seconds = 0}.varies_time());
        CHECK_FALSE(Variation{.jitter_seconds = 0}.is_active());
    }
}

TEST_CASE("A varied position is always inside the radius and spread over the whole disc", "[batch][variation]") {
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
    const Position centre{preset.base_latitude, preset.base_longitude};

    /* A metre of slack: the coordinates travel through float (four metres at this latitude's
       seventh digit) and the writer's 1/10000 of an arcsecond. */
    const auto check_disc = [&](int radius, int seed, int files) {
        Variation gps{.randomize_gps = true, .gps_radius_meters = radius};
        gps.seed = seed;
        CHECK(gps.varies_gps());
        CHECK_FALSE(gps.varies_time());
        int beyond_half = 0;
        int distinct = 0;
        double total = 0.0;
        std::optional<Position> previous;
        double max_distance = 0.0;
        for (int index = 1; index <= files; ++index) {
            const ExifData exif = BatchOrchestrator::metadata_for(preset, varied(gps), index);
            const Position point{exif.latitude, exif.longitude};
            const double distance = metres_between(centre, point);
            INFO("index " << index << " is " << distance << " m from the preset");
            CHECK(distance <= static_cast<double>(radius) + 1.0);
            CHECK(std::fabs(point.latitude) <= 90.0);
            CHECK(std::fabs(point.longitude) <= 180.0);
            /* The time is not varied: the writer still stamps "now". */
            CHECK(exif.datetime.empty());
            CHECK(exif.gps_datetime.empty());
            max_distance = std::max(max_distance, distance);
            beyond_half += distance > radius / 2.0 ? 1 : 0;
            total += distance;
            if (!previous || metres_between(*previous, point) > 0.5) {
                ++distinct;
            }
            previous = point;
        }
        /* Uniform over the disc: a quarter of the points lie within half the radius, so three
           quarters lie beyond it, and the mean distance is two thirds of the radius. */
        CHECK(beyond_half > files * 65 / 100);
        CHECK(beyond_half < files * 85 / 100);
        CHECK(total / files > radius * 0.60);
        CHECK(total / files < radius * 0.73);
        CHECK(max_distance > radius * 0.95);
        CHECK(distinct > files / 2);
    };

    SECTION("250 m") {
        check_disc(250, 42, 400);
    }
    SECTION("the largest radius, 5000 m") {
        check_disc(5000, 1, 300);
    }
    SECTION("ten metres, where the float coordinates get coarse") {
        check_disc(10, 5, 200);
    }
    SECTION("A preset at a pole: the latitude is capped at 90, nothing goes past it") {
        DevicePreset pole = preset;
        pole.base_latitude = 89.99999;
        pole.base_longitude = 10.0;
        Variation gps{.randomize_gps = true, .gps_radius_meters = 400};
        gps.seed = 8;
        const Position north{pole.base_latitude, pole.base_longitude};
        for (int index = 1; index <= 200; ++index) {
            const ExifData exif = BatchOrchestrator::metadata_for(pole, varied(gps), index);
            CHECK(exif.latitude <= 90.0f);
            CHECK(exif.latitude >= 89.99f);
            CHECK(metres_between(north, {exif.latitude, exif.longitude}) <= 401.0);
        }
    }
    SECTION("A preset that is not a place keeps its coordinates: the writer leaves the GPS IFD out") {
        DevicePreset nowhere = preset;
        nowhere.base_latitude = 100.0;
        Variation gps{.randomize_gps = true, .gps_radius_meters = 400};
        gps.seed = 8;
        for (const int index : {1, 2, 3}) {
            const ExifData exif = BatchOrchestrator::metadata_for(nowhere, varied(gps), index);
            CHECK(exif.latitude == 100.0f);
            CHECK(exif.longitude == static_cast<float>(nowhere.base_longitude));
        }
        TempDir dir("nowhere");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        make_inputs(in, 2);
        Run run;
        const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                             nowhere, varied(gps), run.cancel, run.processed);
        REQUIRE(result);
        CHECK(result->success_count == 2);
        CHECK_FALSE(read_output(out / aw::spoofiq::tests::support::output_name(1)).position.has_value());
    }

    SECTION("Twice the radius moves every point twice as far: the disc just grows") {
        Variation small{.randomize_gps = true, .gps_radius_meters = 250};
        small.seed = 21;
        Variation large = small;
        large.gps_radius_meters = 500;
        for (const int index : {1, 2, 3, 17, 100}) {
            const ExifData a = BatchOrchestrator::metadata_for(preset, varied(small), index);
            const ExifData b = BatchOrchestrator::metadata_for(preset, varied(large), index);
            CHECK((static_cast<double>(b.latitude) - centre.latitude) ==
                  Catch::Approx(2.0 * (static_cast<double>(a.latitude) - centre.latitude)).epsilon(0.05));
            CHECK((static_cast<double>(b.longitude) - centre.longitude) ==
                  Catch::Approx(2.0 * (static_cast<double>(a.longitude) - centre.longitude)).epsilon(0.05));
        }
    }

    SECTION("Written into the files through the EXIF writer") {
        using aw::spoofiq::tests::support::output_name;
        TempDir dir("gps_run");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        make_inputs(in, 40);
        Variation gps{.randomize_gps = true, .gps_radius_meters = 50};
        gps.seed = 3;
        Run run;
        const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                             preset, varied(gps), run.cancel, run.processed);
        REQUIRE(result);
        CHECK(result->success_count == 40);
        int distinct = 0;
        std::optional<Position> previous;
        for (int index = 1; index <= 40; ++index) {
            const OutputMetadata metadata = read_output(out / output_name(index));
            REQUIRE(metadata.position.has_value());
            const double distance = metres_between(centre, *metadata.position);
            INFO("IMG_" << index << " is " << distance << " m from the preset");
            CHECK(distance <= 51.0);
            if (!previous || metres_between(*previous, *metadata.position) > 1.0) {
                ++distinct;
            }
            previous = *metadata.position;
        }
        CHECK(distinct > 30);
        /* The same position as metadata_for() computed for that index. */
        const ExifData expected = BatchOrchestrator::metadata_for(preset, varied(gps), 7);
        const OutputMetadata seventh = read_output(out / output_name(7));
        CHECK(seventh.position->latitude == Catch::Approx(static_cast<double>(expected.latitude)).margin(1e-6));
        CHECK(seventh.position->longitude == Catch::Approx(static_cast<double>(expected.longitude)).margin(1e-6));
    }
}

TEST_CASE("The same seed writes the same files; a file's variation depends on its index only", "[batch][variation]") {
    using aw::spoofiq::tests::support::output_name;
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();
    Variation everything{.randomize_gps = true,
                         .gps_radius_meters = 200,
                         .base_datetime = "2024-09-30T14:23:45",
                         .shift_timestamp = true,
                         .shift_seconds = 30,
                         .jitter_seconds = 20,
                         .seed = 11};
    CHECK(everything.varies_gps());
    CHECK(everything.varies_time());

    SECTION("metadata_for() is a pure function of the settings and the index") {
        for (int index = 1; index <= 50; ++index) {
            const ExifData a = BatchOrchestrator::metadata_for(preset, varied(everything), index);
            const ExifData b = BatchOrchestrator::metadata_for(preset, varied(everything), index);
            CHECK(a.latitude == b.latitude);
            CHECK(a.longitude == b.longitude);
            CHECK(a.datetime == b.datetime);
        }
    }

    SECTION("Another seed gives other points and other jitter") {
        Variation other = everything;
        other.seed = 12;
        int same_position = 0;
        int same_time = 0;
        for (int index = 1; index <= 50; ++index) {
            const ExifData a = BatchOrchestrator::metadata_for(preset, varied(everything), index);
            const ExifData b = BatchOrchestrator::metadata_for(preset, varied(other), index);
            same_position += a.latitude == b.latitude && a.longitude == b.longitude ? 1 : 0;
            same_time += a.datetime == b.datetime ? 1 : 0;
        }
        CHECK(same_position == 0);
        CHECK(same_time <= 3); // 41 jitter values per index: a few coincidences are expected
    }

    SECTION("Two batches with the same seed write byte-identical files") {
        TempDir dir("same_seed");
        const fs::path in = dir.path() / "in";
        fs::create_directories(in);
        const std::vector<fs::path> inputs = make_inputs(in, 6);
        for (const char* const folder : {"first", "second"}) {
            const fs::path out = dir.path() / folder;
            fs::create_directories(out);
            Run run;
            const auto result =
                BatchOrchestrator::process_batch(inputs, out, preset, varied(everything), run.cancel, run.processed);
            REQUIRE(result);
            CHECK(result->success_count == 6);
        }
        for (int index = 1; index <= 6; ++index) {
            /* Compared through a digest: a failure then says how the files differ, and does not
               print a JPEG into Catch2's text layout. */
            const std::string difference = aw::spoofiq::tests::support::file_difference(
                dir.path() / "first" / output_name(index), dir.path() / "second" / output_name(index));
            INFO(difference);
            CHECK(difference.empty());
        }
    }

    SECTION("What failed or was skipped before a file does not move its variation: it follows the index") {
        /* No jitter here, so that the times are exact: index i is base + (i - 1) * 30 s. */
        Variation shifted = everything;
        shifted.jitter_seconds = 0;
        TempDir dir("index_only");
        const fs::path in = dir.path() / "in";
        fs::create_directories(in);
        const std::vector<fs::path> inputs = make_inputs(in, 4); // photo_00 .. photo_03
        /* The same photos with the second one broken: it takes no index, photo_02 lands on IMG_0002. */
        const fs::path broken_in = dir.path() / "broken_in";
        fs::create_directories(broken_in);
        make_inputs(broken_in, 4);
        aw::spoofiq::tests::support::write_corrupt_image(broken_in / "photo_01.jpg");
        const fs::path clean = dir.path() / "clean";
        const fs::path gappy = dir.path() / "gappy";
        const fs::path skipping = dir.path() / "skipping";
        for (const fs::path& out : {clean, gappy, skipping}) {
            fs::create_directories(out);
        }
        Run run;
        REQUIRE(BatchOrchestrator::process_batch(inputs, clean, preset, varied(shifted), run.cancel, run.processed));
        auto gappy_result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(broken_in).value(),
                                                             gappy, preset, varied(shifted), run.cancel, run.processed);
        REQUIRE(gappy_result);
        CHECK(gappy_result->success_count == 3);
        CHECK(gappy_result->error_count == 1);
        /* IMG_0002 is taken in the third folder: with skip_existing photo_01 goes to IMG_0003. */
        write_sentinel(skipping / output_name(2));
        Options skip = varied(shifted);
        skip.skip_existing = true;
        REQUIRE(BatchOrchestrator::process_batch(inputs, skipping, preset, skip, run.cancel, run.processed));

        const auto same_metadata = [](const fs::path& a, const fs::path& b) {
            const OutputMetadata x = read_output(a);
            const OutputMetadata y = read_output(b);
            CHECK(x.taken == y.taken);
            CHECK(x.original == y.original);
            CHECK(x.position->latitude == y.position->latitude);
            CHECK(x.position->longitude == y.position->longitude);
        };
        /* Another image under it (photo_02 instead of photo_01), the same metadata: that of index 2. */
        same_metadata(gappy / output_name(2), clean / output_name(2));
        same_metadata(gappy / output_name(3), clean / output_name(3));
        same_metadata(skipping / output_name(3), clean / output_name(3));
        same_metadata(skipping / output_name(4), clean / output_name(4));
        CHECK(read_output(clean / output_name(2)).taken == "2024:09:30 14:24:15");
        CHECK(read_output(clean / output_name(3)).taken == "2024:09:30 14:24:45");
        /* The images are where their names say: photo_02 (width 22) in the gappy folder's IMG_0002. */
        CHECK(aw::spoofiq::tests::support::width_of(gappy / output_name(2)) == 22);
        CHECK(aw::spoofiq::tests::support::width_of(clean / output_name(2)) == 21);
    }
}

TEST_CASE("Without a seed the batch takes one from the clock, and a base time is the moment it starts",
          "[batch][variation]") {
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();

    SECTION("start() fixes the seed and the base moment once, for the batch") {
        Variation gps{.randomize_gps = true, .gps_radius_meters = 10};
        CHECK(gps.seed == 0);
        REQUIRE(gps.start());
        CHECK(gps.batch_seed != 0);
        CHECK(gps.batch_seed <= static_cast<std::uint32_t>(Variation::max_seed));
        CHECK(gps.batch_seed % 2 == 1); // never 0, which says "none yet"
        REQUIRE(gps.batch_base.has_value());
        const std::int64_t before = std::time(nullptr);
        CHECK(*gps.batch_base >= before - 1);
        const std::uint32_t seed = gps.batch_seed;
        const std::time_t base = *gps.batch_base;
        REQUIRE(gps.start());
        CHECK(gps.batch_seed == seed); // a second start changes nothing
        CHECK(*gps.batch_base == base);
        CHECK(gps.seed == 0); // what was given is kept as it was
    }

    SECTION("A given seed is the one used") {
        Variation gps{.randomize_gps = true, .gps_radius_meters = 10, .seed = 123456};
        REQUIRE(gps.start());
        CHECK(gps.batch_seed == 123456);
    }

    SECTION("A given base time is the moment the files count from") {
        Variation timed{.base_datetime = "2024-09-30T14:23:45", .shift_timestamp = true, .shift_seconds = 1};
        REQUIRE(timed.start());
        REQUIRE(timed.batch_base.has_value());
        CHECK(aw::spoofiq::io::MetadataIO::format_local_datetime(*timed.batch_base) == "2024:09:30 14:23:45");
    }

    SECTION("Every file of a batch counts from one moment, however long the batch takes") {
        using aw::spoofiq::tests::support::output_name;
        TempDir dir("one_base");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        make_inputs(in, 5);
        Variation timed{.shift_timestamp = true, .shift_seconds = 7}; // no base: the moment the batch started
        const std::int64_t before = local_seconds_now();
        Run run;
        const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                             preset, varied(timed), run.cancel, run.processed);
        const std::int64_t after = local_seconds_now();
        REQUIRE(result);
        const std::int64_t first = seconds_of(read_output(out / output_name(1)).taken);
        CHECK(first >= before - 1);
        CHECK(first <= after + 1);
        for (int index = 2; index <= 5; ++index) {
            CHECK(seconds_of(read_output(out / output_name(index)).taken) == first + 7 * (index - 1));
        }
    }
}

TEST_CASE("A variation that cannot be used fails the batch before anything is written", "[batch][variation]") {
    const DevicePreset preset = aw::spoofiq::tests::support::test_preset();

    struct Bad {
        const char* name;
        Variation variation;
        const char* expected;
    };
    /* max_seed + 1 does not fit an int: what a larger number becomes is not a seed either. */
    const int beyond_max_seed = static_cast<int>(static_cast<long long>(Variation::max_seed) + 1LL);
    const Bad bad[]{
        {"no radius", Variation{.randomize_gps = true, .gps_radius_meters = 0}, "radius"},
        {"radius too large", Variation{.randomize_gps = true, .gps_radius_meters = 5001}, "outside 0 to 5000"},
        {"negative radius", Variation{.gps_radius_meters = -5}, "outside 0 to 5000"},
        {"shift of zero", Variation{.shift_timestamp = true, .shift_seconds = 0}, "shift"},
        {"shift too large", Variation{.shift_timestamp = true, .shift_seconds = 86401}, "outside -86400 to 86400"},
        {"negative jitter", Variation{.jitter_seconds = -1}, "outside 0 to 3600"},
        {"jitter too large", Variation{.jitter_seconds = 3601}, "outside 0 to 3600"},
        {"negative seed", Variation{.seed = -5}, "seed"},
        {"seed too large", Variation{.seed = beyond_max_seed}, "seed"},
        {"base is a word", Variation{.base_datetime = "yesterday"}, "Invalid base time"},
        {"base is a date that does not exist", Variation{.base_datetime = "2024-02-30T10:00:00"}, "Invalid base time"},
        {"base before 1970", Variation{.base_datetime = "1969-07-20T20:17:40"}, "Invalid base time"},
        {"base without a time", Variation{.base_datetime = "2024-09-30"}, "Invalid base time"},
        {"base with a day that is not one", Variation{.base_datetime = "2024-13-01T00:00:00"}, "Invalid base time"},
    };
    for (const Bad& item : bad) {
        INFO(item.name);
        CHECK(item.variation.validation_error().contains(item.expected));
    }
    CHECK(Variation{.base_datetime = "2024-02-29T12:00:00"}.validation_error().empty()); // a leap day is a day
    CHECK(Variation{.base_datetime = "2023-02-29T12:00:00"}.validation_error().contains("Invalid base time"));
    /* The bounds themselves are fine. */
    CHECK(Variation{.randomize_gps = true,
                    .gps_radius_meters = 5000,
                    .shift_timestamp = true,
                    .shift_seconds = -86400,
                    .jitter_seconds = 3600,
                    .seed = Variation::max_seed}
              .validation_error()
              .empty());

    SECTION("process_batch() returns the reason and writes nothing") {
        TempDir dir("bad_variation");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        make_inputs(in, 3);
        Variation broken{.base_datetime = "not a time", .shift_timestamp = true};
        Run run;
        const auto result = BatchOrchestrator::process_batch(BatchOrchestrator::collect_image_files(in).value(), out,
                                                             preset, varied(broken), run.cancel, run.processed);
        REQUIRE_FALSE(result);
        CHECK(result.error().contains("Invalid base time"));
        CHECK(result.error().contains("not a time"));
        CHECK(aw::spoofiq::tests::support::list_files(out).empty());
        CHECK(run.processed.load() == 0);
    }

    SECTION("A file processed on its own fails with the reason and takes no index") {
        TempDir dir("bad_variation_one");
        const fs::path in = dir.path() / "in";
        const fs::path out = dir.path() / "out";
        fs::create_directories(in);
        fs::create_directories(out);
        const std::vector<fs::path> inputs = make_inputs(in, 2);
        Variation broken{.randomize_gps = true, .gps_radius_meters = -1};
        const auto outcome = BatchOrchestrator::process_one(inputs.front(), out, preset, varied(broken), 1);
        CHECK(outcome.status == BatchOrchestrator::FileStatus::failed);
        CHECK(outcome.error.contains("radius"));
        CHECK(outcome.next_index == 1);
        CHECK(aw::spoofiq::tests::support::list_files(out).empty());
    }

    SECTION("metadata_for() leaves the preset alone when the variation cannot be used") {
        Variation broken{.base_datetime = "not a time", .shift_timestamp = true};
        const ExifData exif = BatchOrchestrator::metadata_for(preset, varied(broken), 4);
        CHECK(exif.datetime.empty());
        CHECK(exif.latitude == static_cast<float>(preset.base_latitude));
    }
}
