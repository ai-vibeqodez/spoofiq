/* TEST-3: batch orchestrator — numbering, sorted order, the overwrite policy,
   corrupt input and cancellation, without any threading or UI. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/proc/batch_orchestrator.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using aw::spoofiq::proc::BatchOrchestrator;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::TempDir;
using Options = BatchOrchestrator::Options;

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
    { std::ofstream(in / "notes.txt") << "not an image"; }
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
        const auto size = aw::spoofiq::tests::support::image_size(out / aw::spoofiq::tests::support::output_name(index));
        REQUIRE(size.has_value());
        CHECK(size->first == 20 + (index - 1));
        CHECK(size->second == 24);
    }
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg", "IMG_0004.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(out) == expected);  // no temp file left behind
    CHECK(BatchOrchestrator::find_next_index(out) == 5);
}

TEST_CASE("Batch honours the start index", "[batch][orchestrator]") {
    TempDir dir("start_index");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";  // the caller creates the output folder (CLI and panel do)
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
    { std::ofstream(in / "empty.png", std::ios::binary); }  // zero bytes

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
    const auto result = BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{.start_index = 1, .skip_existing = true},
                                                         run.cancel, run.processed);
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
    const auto result = BatchOrchestrator::process_batch(inputs, out, aw::spoofiq::tests::support::test_preset(),
                                                         Options{.start_index = 1, .skip_existing = false},
                                                         run.cancel, run.processed);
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
        { std::ofstream(out / name) << "x"; }
    }
    fs::create_directories(out / "IMG_0300.jpg");  // a folder with such a name is not an output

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
        const auto size = aw::spoofiq::tests::support::image_size(out / aw::spoofiq::tests::support::output_name(index));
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
    CHECK_FALSE(BatchOrchestrator::collect_image_files(dir.path() / "file.jpg").has_value());  // a file, not a folder
    CHECK(BatchOrchestrator::collect_image_files(dir.path() / "file.jpg").error().contains("Cannot read folder"));

    /* Extensions match regardless of case; anything else is not an input. */
    CHECK(BatchOrchestrator::is_supported_image("photo.JPG"));
    CHECK_FALSE(BatchOrchestrator::is_supported_image("photo.TIFF"));  // TIFF cannot be decoded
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
    { std::ofstream(in / "scan.tif", std::ios::binary) << "not really a tiff"; }
    { std::ofstream(in / "photo.TIFF", std::ios::binary) << "not really a tiff either"; }

    /* The decoder has no TIFF support, so a TIFF is never collected, whatever its content. */
    CHECK(std::ranges::find(BatchOrchestrator::supported_extensions(), ".tif") == BatchOrchestrator::supported_extensions().end());
    CHECK(BatchOrchestrator::supported_extensions() == std::vector<std::string>{".jpg", ".jpeg", ".png", ".bmp"});

    std::vector<fs::path> unsupported;
    const auto inputs = BatchOrchestrator::collect_image_files(in, &unsupported);
    REQUIRE(inputs);
    REQUIRE(inputs->size() == 2);
    CHECK((*inputs)[0].filename() == "a.jpg");
    CHECK((*inputs)[1].filename() == "b.png");
    REQUIRE(unsupported.size() == 2);
    CHECK(unsupported[0].filename() == "photo.TIFF");  // sorted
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
