/* TEST-4: the CLI (cli_parser, cli_runner), and with it the remaining parts of
   TEST-3 (the --report JSON counts) and TEST-9 (a malformed config or an odd
   file name ends in an error message, never in terminate). Everything here
   drives run_cli_main(), which is what main() calls, with stdout and stderr
   captured. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/cli/cli_parser.hpp>
#include <aw/spoofiq/cli/cli_runner.hpp>
#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "exif_test_parser.hpp"

#ifndef _WIN32
#include <unistd.h> // geteuid(): root is not stopped by a read-only folder
#endif

namespace {

namespace cli = aw::spoofiq::cli;
namespace fs = std::filesystem;
using aw::spoofiq::tests::support::Arguments;
using aw::spoofiq::tests::support::CapturedOutput;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::ScopedEnv;
using aw::spoofiq::tests::support::TempDir;

struct Run {
    int exit_code = -1;
    std::string out;
    std::string err;
};

std::size_t count(const std::string& text, const std::string_view needle) {
    std::size_t found = 0;
    for (auto pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + needle.size())) {
        ++found;
    }
    return found;
}

/* Runs a `--cli` command the way main() does, with stdout and stderr captured. */
Run run_command(const Arguments& arguments) {
    struct ConsoleOff {
        ~ConsoleOff() { aw::spoofiq::Logger::enable_console_output(false); }
    } console_off;

    std::vector<char*> argv = arguments.argv();
    Run run;
    CapturedOutput captured;
    run.exit_code = cli::run_cli_main(arguments.argc(), argv.data());
    run.out = captured.out();
    run.err = captured.err();
    return run;
}

std::expected<cli::CliConfig, std::string> parse(const Arguments& arguments) {
    std::vector<char*> argv = arguments.argv();
    return cli::parse_cli_args(arguments.argc(), argv.data());
}

/* A throw-away HOME (the default presets are created there), an input and an output folder. */
class Scenario {
public:
    Scenario() {
        fs::create_directories(in_);
        fs::create_directories(out_);
    }

    [[nodiscard]] const fs::path& in() const { return in_; }
    [[nodiscard]] const fs::path& out() const { return out_; }
    [[nodiscard]] fs::path config_path() const { return aw::spoofiq::ConfigManager::get_config_path(); }

    /* `count` JPEGs named photo_00.jpg .., plus whatever `extra` adds. */
    void make_images(const int count, int size = 24) {
        for (int i = 0; i < count; ++i) {
            aw::spoofiq::tests::support::write_image(in_ / std::format("photo_{:02d}.jpg", i), i, Format::jpeg, size);
        }
    }

    /* `spoofiq --cli --path-to-folder <in> --out-dir <out> --preset=iphone_16_pro_max`, before options are appended. */
    [[nodiscard]] Arguments command() const {
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add(in_.string())
            .add("--out-dir")
            .add(out_.string())
            .add("--preset=iphone_16_pro_max");
        return arguments;
    }

private:
    TempDir dir_{"cli"};
    ScopedEnv env_{ScopedEnv::config_home(dir_.path())};
    fs::path in_ = dir_.path() / "in";
    fs::path out_ = dir_.path() / "out";
};

void write_file(const fs::path& path, const std::string_view text) {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }
    std::ofstream out(path, std::ios::binary);
    out << text;
    REQUIRE(out.good());
}

std::string file_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("Every documented option parses, and the help lists only options the parser accepts", "[cli][parser]") {
    std::ostringstream help;
    cli::print_help("spoofiq", help);
    const std::string text = help.str();
    CHECK(text.contains("Spoofiq"));

    /* Every --option the help mentions is one the program knows. */
    std::vector<std::string> mentioned;
    for (auto pos = text.find("--"); pos != std::string::npos; pos = text.find("--", pos + 2)) {
        auto end = pos + 2;
        while (end < text.size() && (std::islower(static_cast<unsigned char>(text[end])) != 0 || text[end] == '-')) {
            ++end;
        }
        mentioned.push_back(text.substr(pos, end - pos));
    }
    REQUIRE_FALSE(mentioned.empty());
    for (const auto& name : mentioned) {
        INFO("option mentioned in the help: " << name);
        CHECK(cli::is_known_option(name));
    }

    const std::vector<std::string> documented{
        "--cli",           "--path-to-folder",  "--out-dir",    "--preset",   "--start-index",     "--skip-existing",
        "--report",        "--randomize-gps",   "--gps-radius", "--gps-seed", "--custom-datetime", "--shift-timestamp",
        "--shift-seconds", "--timestamp-jitter"};
    for (const auto& name : documented) {
        INFO(name);
        CHECK(cli::is_known_option(name));
        CHECK(text.contains(name));
    }

    /* The options that did nothing in v1.0.0 are back as real ones (F-1, F-2). */
    CHECK(text.contains("1 to 5000"));
    CHECK(text.contains("-86400 to 86400"));
    CHECK(text.contains("1 to 3600"));
    CHECK(text.contains("2024-09-30T14:23:45"));

    std::ostringstream usage;
    cli::print_usage("spoofiq", usage);
    CHECK(usage.str().contains("Usage: spoofiq --cli --path-to-folder <path> --out-dir <path> --preset=<preset_id>"));
}

TEST_CASE("--help and --version are answered with exit 0, whatever else is on the line", "[cli]") {
    /* A HOME without a config file: run_command() must not create one for these. */
    Scenario scenario;

    struct Case {
        const char* name;
        std::vector<std::string> arguments;
        bool version;
    };
    const Case cases[]{
        {"help", {"--help"}, false},
        {"short help", {"-h"}, false},
        {"version", {"--version"}, true},
        {"short version", {"-v"}, true},
        {"help in CLI mode", {"--cli", "--help"}, false},
        {"help before the required options", {"--cli", "--path-to-folder", "--help"}, false},
        {"version next to an unknown option", {"--cli", "--turbo", "--version"}, true},
    };
    for (const auto& item : cases) {
        INFO(item.name);
        Arguments arguments("spoofiq");
        for (const auto& argument : item.arguments) {
            arguments.add(argument);
        }
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 0);
        CHECK(run.err.empty());
        if (item.version) {
            CHECK(count(run.out, "\n") == 1);
            CHECK(run.out.starts_with("Spoofiq "));
            CHECK_FALSE(run.out.contains("unknown"));
        } else {
            CHECK(run.out.contains("USAGE:"));
            CHECK(cli::is_known_option("--help"));
        }
    }
    /* Nothing was started for them: the config file is not even created. */
    CHECK_FALSE(fs::exists(scenario.config_path()));

    /* The parser alone does not take them for options of a run: it says who answers them. */
    const auto direct = parse(Arguments("spoofiq").add("--cli").add("--help"));
    REQUIRE_FALSE(direct);
    CHECK(direct.error().contains("--help"));
    CHECK(direct.error().contains("exit 0"));

    /* A misspelled one, or one with a value, is an error like any other. */
    const Run misspelled = run_command(Arguments("spoofiq").add("--cli").add("--helper"));
    CHECK(misspelled.exit_code == 1);
    CHECK(misspelled.err.contains("Unknown option --helper"));
    CHECK(misspelled.out.empty());

    const Run valued = run_command(Arguments("spoofiq").add("--cli").add("--help=all"));
    CHECK(valued.exit_code == 1);
    CHECK(valued.err.contains("Option --help does not take a value"));
    CHECK(valued.out.empty());
}

TEST_CASE("Options are read from the next argument or after an equals sign", "[cli][parser]") {
    TempDir dir("cli_values");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);

    Arguments spaced("spoofiq");
    spaced.add("--cli")
        .add("--path-to-folder")
        .add(in.string())
        .add("--out-dir")
        .add(out.string())
        .add("--preset")
        .add("abc")
        .add("--start-index")
        .add("5")
        .add("--skip-existing")
        .add("--report")
        .add("r.json");
    const auto space_separated = parse(spaced);
    REQUIRE(space_separated);
    CHECK(space_separated->input_folder == in);
    CHECK(space_separated->output_dir == out);
    CHECK(space_separated->preset_id == "abc");
    CHECK(space_separated->start_index == 5);
    CHECK(space_separated->skip_existing_files);
    CHECK(space_separated->report_path == fs::path("r.json"));

    Arguments equals("spoofiq");
    equals.add("--cli")
        .add("--path-to-folder=" + in.string())
        .add("--out-dir=" + out.string())
        .add("--preset=abc")
        .add("--start-index=12")
        .add("--report=r.json");
    const auto with_equals = parse(equals);
    REQUIRE(with_equals);
    CHECK(with_equals->input_folder == in);
    CHECK(with_equals->output_dir == out);
    CHECK(with_equals->preset_id == "abc");
    CHECK(with_equals->start_index == 12);
    CHECK_FALSE(with_equals->skip_existing_files);
    CHECK(with_equals->report_path == fs::path("r.json"));

    /* Parsing creates nothing: the output folder is made when the batch runs. */
    CHECK_FALSE(fs::exists(out));
}

TEST_CASE("An unknown, repeated, incomplete or invalid option is an error", "[cli][parser]") {
    TempDir dir("cli_errors");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    const fs::path file = dir.path() / "afile.txt";
    fs::create_directories(in);
    write_file(file, "not a folder");

    struct Case {
        const char* name;
        std::vector<std::string> arguments;
        std::string_view expected;
    };
    const Case cases[]{
        {"unknown flag", {"--cli", "--turbo"}, "Unknown option --turbo"},
        {"stray argument", {"--cli", "images"}, "Unexpected argument 'images'"},
        {"nothing", {"--cli"}, "Missing required argument: --path-to-folder <path>"},
        {"no output dir", {"--cli", "--path-to-folder", in.string()}, "Missing required argument: --out-dir <path>"},
        {"no preset",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string()},
         "Missing required argument: --preset=<preset_id>"},
        {"given twice",
         {"--cli", "--path-to-folder", in.string(), "--path-to-folder", in.string(), "--out-dir", out.string(),
          "--preset=abc"},
         "Option --path-to-folder is given twice"},
        {"value missing",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--report"},
         "Missing value for --report"},
        {"value empty",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset="},
         "Missing value for --preset"},
        {"value looks like an option",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--report",
          "--skip-existing"},
         "Missing value for --report"},
        {"flag with a value",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--skip-existing=yes"},
         "Option --skip-existing does not take a value"},
        {"input folder missing",
         {"--cli", "--path-to-folder", (dir.path() / "missing").string(), "--out-dir", out.string(), "--preset=abc"},
         "Input folder does not exist"},
        {"input folder is a file",
         {"--cli", "--path-to-folder", file.string(), "--out-dir", out.string(), "--preset=abc"},
         "Input path is not a directory"},
        {"output path is a file",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", file.string(), "--preset=abc"},
         "Output path is not a directory"},
        {"start index zero",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--start-index=0"},
         "Invalid start index 0"},
        {"start index too large",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--start-index=10000"},
         "Invalid start index 10000"},
        {"start index text",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--start-index=abc"},
         "Invalid start index abc"},
        {"start index negative",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--start-index=-3"},
         "Invalid start index -3"},
        {"start index trailing junk",
         {"--cli", "--path-to-folder", in.string(), "--out-dir", out.string(), "--preset=abc", "--start-index=5x"},
         "Invalid start index 5x"},
    };

    for (const auto& test : cases) {
        INFO(test.name);
        Arguments arguments("spoofiq");
        for (const auto& argument : test.arguments) {
            arguments.add(argument);
        }
        const auto config = parse(arguments);
        REQUIRE_FALSE(config);
        CHECK(config.error().contains(test.expected));
    }
}

TEST_CASE("A bad command line prints the error and the usage and exits 1", "[cli][run]") {
    Scenario scenario;
    scenario.make_images(2);

    {
        Arguments arguments = scenario.command();
        arguments.add("--turbo");
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Error: Unknown option --turbo"));
        CHECK(run.err.contains("Usage: spoofiq --cli"));
    }
    {
        Arguments arguments("spoofiq");
        arguments.add("--cli");
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Error: Missing required argument: --path-to-folder <path>"));
        CHECK(run.err.contains("Usage:"));
    }
    CHECK(aw::spoofiq::tests::support::list_files(scenario.out()).empty());
}

TEST_CASE("A successful run exits 0 and shows the per-file log on stdout", "[cli][run]") {
    Scenario scenario;
    scenario.make_images(3);

    const Run run = run_command(scenario.command());

    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 3));
    CHECK(count(run.out, "Processed: photo_") == 3);
    CHECK(run.out.contains("Processed: photo_00.jpg -> IMG_0001.jpg"));
    CHECK(run.out.contains("Processed: photo_02.jpg -> IMG_0003.jpg"));
    CHECK(run.out.contains("Batch processing completed"));
    CHECK(run.out.contains("  Total files: 3"));
    CHECK(run.out.contains("  Successful: 3"));
    CHECK(run.out.contains("  Failed: 0"));
    CHECK(run.err.empty());
    CHECK_FALSE(run.out.contains("Report written to")); // no --report given
}

TEST_CASE("An unknown preset, a missing folder or an empty folder exits 1 with a message", "[cli][run]") {
    Scenario scenario;
    scenario.make_images(2);

    {
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add(scenario.in().string())
            .add("--out-dir")
            .add(scenario.out().string())
            .add("--preset=no_such_preset");
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Unknown preset: no_such_preset"));
        CHECK(run.err.contains("iphone_16_pro_max")); // what is available
        CHECK(aw::spoofiq::tests::support::list_files(scenario.out()).empty());
    }
    {
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add("/no/such/folder")
            .add("--out-dir")
            .add(scenario.out().string())
            .add("--preset=iphone_16_pro_max");
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Input folder does not exist"));
        CHECK(run.err.contains("Usage:"));
    }
    {
        const fs::path empty = scenario.in().parent_path() / "empty";
        fs::create_directories(empty);
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add(empty.string())
            .add("--out-dir")
            .add(scenario.out().string())
            .add("--preset=iphone_16_pro_max");
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("No supported image files found"));
        CHECK(run.err.contains(".jpg, .jpeg, .png, .bmp"));
    }
}

TEST_CASE("A file that fails makes the run exit 1 and is listed on stderr", "[cli][run]") {
    Scenario scenario;
    scenario.make_images(2);
    aw::spoofiq::tests::support::write_corrupt_image(scenario.in() / "broken.jpg");

    const Run run = run_command(scenario.command());

    CHECK(run.exit_code == 1);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 2)); // the two good ones, no gap
    CHECK(run.out.contains("  Successful: 2"));
    CHECK(run.out.contains("  Failed: 1"));
    CHECK(run.err.contains("[error] Failed: broken.jpg"));
    CHECK(run.err.contains("Errors encountered:"));
    CHECK(run.err.contains("  - Failed: broken.jpg"));
}

TEST_CASE("--report writes the documented JSON and is only announced when it was written", "[cli][report]") {
    Scenario scenario;
    scenario.make_images(2);
    aw::spoofiq::tests::support::write_corrupt_image(scenario.in() / "broken.jpg");
    const fs::path report = scenario.out().parent_path() / "report.json";

    Arguments arguments = scenario.command();
    arguments.add("--report").add(report.string());
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 1); // one file failed
    CHECK(run.out.contains("Report written to"));

    const auto json = aw::spoofiq::tests::support::read_json(report);
    REQUIRE_FALSE(json.is_discarded());
    CHECK(json["total_files"] == 3);
    CHECK(json["success_count"] == 2);
    CHECK(json["error_count"] == 1);
    REQUIRE(json["errors"].is_array());
    REQUIRE(json["errors"].size() == 1);
    CHECK(json["errors"][0].get<std::string>().contains("broken.jpg"));
}

TEST_CASE("A report that cannot be written is reported and makes the run exit 1", "[cli][report]") {
    Scenario scenario;
    scenario.make_images(2);

    /* A directory where the report should go: it cannot be opened for writing. */
    const fs::path report_dir = scenario.out().parent_path() / "report_is_a_directory";
    fs::create_directories(report_dir);
    {
        Arguments arguments = scenario.command();
        arguments.add("--report").add(report_dir.string());
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Could not write the report to"));
        CHECK_FALSE(run.out.contains("Report written to"));
        /* The images themselves were processed before that. */
        CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 2));
    }

    /* A folder that does not exist: the report is not created along the way. */
    {
        Arguments arguments = scenario.command();
        arguments.add("--report").add((scenario.out().parent_path() / "no_such_dir" / "report.json").string());
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Could not write the report to"));
        CHECK_FALSE(fs::exists(scenario.out().parent_path() / "no_such_dir"));
    }
}

TEST_CASE("A report that opens fine but cannot be written is reported, and the file is left alone", "[cli][report]") {
    Scenario scenario;
    scenario.make_images(2);

    /* /dev/full (Linux, macOS) opens like a file and fails every write with "no space left". */
    const fs::path full_disk("/dev/full");
    std::error_code ec;
    if (!fs::exists(full_disk, ec)) {
        SKIP("this platform has no /dev/full");
    }
    const fs::file_type type_before = fs::status(full_disk, ec).type();

    Arguments arguments = scenario.command();
    arguments.add("--report").add(full_disk.string());
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 1);
    CHECK(run.err.contains("Could not write the report to /dev/full"));
    CHECK_FALSE(run.out.contains("Report written to"));
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 2)); // the images were processed

    /* It was there before the run, so the failed attempt does not remove it. */
    CHECK(fs::exists(full_disk, ec));
    CHECK(fs::status(full_disk, ec).type() == type_before);
}

#if !defined(_WIN32)
/* CODE-13, the report half: written through a temporary file, so a write that fails halfway
   neither truncates the previous report nor leaves half of a new one. */
TEST_CASE("A report that cannot be written in full leaves the previous report and no partial file", "[cli][report]") {
    Scenario scenario;
    /* Inputs that fail: their messages make the report a few hundred bytes long, and nothing
       else in the run writes a file. */
    for (int i = 0; i < 3; ++i) {
        write_file(scenario.in() / std::format("broken_{}.jpg", i), "this is not an image");
    }
    const fs::path report = scenario.out().parent_path() / "report.json";
    Arguments arguments = scenario.command();
    arguments.add("--report").add(report.string());

    const Run first = run_command(arguments);
    REQUIRE(first.exit_code == 1); // the inputs fail, the report is still written
    REQUIRE(first.out.contains("Report written to"));
    const std::string before = file_text(report);
    REQUIRE(before.contains("\"error_count\": 3"));

    /* No mount in a unit test: RLIMIT_FSIZE fails every byte past the limit, as a full disk does. */
    {
        const aw::spoofiq::tests::support::FileSizeLimit limit(100);
        const Run run = run_command(arguments);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Could not write the report to"));
        CHECK(run.err.contains("(write)"));
        CHECK_FALSE(run.out.contains("Report written to"));
    }

    CHECK(file_text(report) == before);
    for (const auto& name : aw::spoofiq::tests::support::list_files(report.parent_path())) {
        INFO("file next to the report: " << name);
        CHECK_FALSE(name.contains(".tmp-"));
    }
}
#endif

TEST_CASE("--skip-existing leaves an existing IMG_XXXX file alone; without it that file is an error", "[cli][policy]") {
    using aw::spoofiq::tests::support::list_files;
    using aw::spoofiq::tests::support::output_name;
    Scenario scenario;
    scenario.make_images(3);
    const std::string sentinel = "sentinel: this file was here before the batch ran";
    write_file(scenario.out() / output_name(2), sentinel);

    Arguments skipping = scenario.command();
    skipping.add("--skip-existing");
    const Run run = run_command(skipping);

    CHECK(run.exit_code == 0);
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg", "IMG_0004.jpg"};
    CHECK(list_files(scenario.out()) == expected);
    CHECK(aw::spoofiq::tests::support::width_of(scenario.out() / output_name(1)) == 20); // photo_00
    CHECK(aw::spoofiq::tests::support::width_of(scenario.out() / output_name(3)) == 21); // photo_01 went past IMG_0002
    CHECK(aw::spoofiq::tests::support::width_of(scenario.out() / output_name(4)) == 22); // photo_02
    std::ifstream sentinel_file(scenario.out() / output_name(2), std::ios::binary);
    const std::string kept{std::istreambuf_iterator<char>(sentinel_file), std::istreambuf_iterator<char>()};
    CHECK(kept == sentinel);

    /* Without the flag the same situation is an error for that file, and still no overwrite. */
    TempDir second("cli_policy_off");
    ScopedEnv second_env = ScopedEnv::config_home(second.path());
    const fs::path in2 = second.path() / "in";
    const fs::path out2 = second.path() / "out";
    fs::create_directories(in2);
    fs::create_directories(out2);
    for (int i = 0; i < 3; ++i) {
        aw::spoofiq::tests::support::write_image(in2 / std::format("photo_{:02d}.jpg", i), i);
    }
    write_file(out2 / output_name(2), sentinel);

    Arguments strict("spoofiq");
    strict.add("--cli")
        .add("--path-to-folder")
        .add(in2.string())
        .add("--out-dir")
        .add(out2.string())
        .add("--preset=iphone_16_pro_max");
    const Run failed = run_command(strict);

    CHECK(failed.exit_code == 1);
    CHECK(failed.err.contains("IMG_0002.jpg already exists"));
    const std::vector<std::string> strict_expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_0003.jpg"};
    CHECK(list_files(out2) == strict_expected);
    CHECK(aw::spoofiq::tests::support::width_of(out2 / output_name(1)) == 20);
    CHECK(aw::spoofiq::tests::support::width_of(out2 / output_name(3)) == 22); // photo_02, the failed one took no index
    std::ifstream sentinel_file2(out2 / output_name(2), std::ios::binary);
    const std::string kept2{std::istreambuf_iterator<char>(sentinel_file2), std::istreambuf_iterator<char>()};
    CHECK(kept2 == sentinel);
}

TEST_CASE("--start-index is honoured by the CLI", "[cli][run]") {
    Scenario scenario;
    scenario.make_images(2);

    Arguments arguments = scenario.command();
    arguments.add("--start-index").add("100");
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::image_size(scenario.out() / "IMG_0100.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::image_size(scenario.out() / "IMG_0101.jpg").has_value());
    CHECK(aw::spoofiq::tests::support::list_files(scenario.out()).size() == 2);
}

TEST_CASE("TIFF files are not processed: they are reported and skipped", "[cli][tiff]") {
    Scenario scenario;
    scenario.make_images(1);
    write_file(scenario.in() / "scan.tif", "not really a tiff");
    write_file(scenario.in() / "photo.TIFF", "not really a tiff either");

    const Run run = run_command(scenario.command());

    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 1));
    CHECK(run.err.contains("Ignoring 2 TIFF file(s), which cannot be decoded"));
    CHECK(run.err.contains("photo.TIFF"));
    CHECK(run.err.contains("scan.tif"));

    /* Only TIFF in the folder: nothing to process, and the supported formats are named. */
    const fs::path only_tiff = scenario.in().parent_path() / "only_tiff";
    fs::create_directories(only_tiff);
    write_file(only_tiff / "a.tif", "tiff");
    Arguments arguments("spoofiq");
    arguments.add("--cli")
        .add("--path-to-folder")
        .add(only_tiff.string())
        .add("--out-dir")
        .add(scenario.out().string())
        .add("--preset=iphone_16_pro_max");
    const Run nothing = run_command(arguments);
    CHECK(nothing.exit_code == 1);
    CHECK(nothing.err.contains("No supported image files found"));
    CHECK(nothing.err.contains("Ignoring 1 TIFF file(s)"));
}

/* CODE-25. The output folder used to be created before the input folder was read, so a
   folder without a supported image ended with exit 1 and a new, empty output folder. */
TEST_CASE("A run that writes nothing leaves no output folder behind", "[cli][run][out-dir]") {
    using aw::spoofiq::tests::support::is_contiguous_output;
    TempDir keeper("cli_outdir");
    const ScopedEnv env = ScopedEnv::config_home(keeper.path());

    const fs::path empty = keeper.path() / "empty";
    const fs::path only_tiff = keeper.path() / "only_tiff";
    const fs::path images = keeper.path() / "images";
    const fs::path broken = keeper.path() / "broken";
    for (const fs::path& folder : {empty, only_tiff, images, broken}) {
        fs::create_directories(folder);
    }
    write_file(only_tiff / "a.tif", "tiff");
    aw::spoofiq::tests::support::write_image(images / "a.jpg", 0);
    for (const char* const name : {"a.jpg", "b.jpg"}) {
        aw::spoofiq::tests::support::write_corrupt_image(broken / name);
    }

    /* Not created here: whether a run makes them is the question. */
    const fs::path out = keeper.path() / "out";
    const fs::path deep = keeper.path() / "deep" / "er" / "out";
    CHECK_FALSE(fs::exists(out));

    /* `spoofiq --cli --path-to-folder <in> --out-dir <out> --preset=<preset> [--report <report>]` */
    const auto run_on = [&](const fs::path& input, const fs::path& output,
                            const std::string& preset = "iphone_16_pro_max",
                            const std::optional<fs::path>& report = std::nullopt) {
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add(input.string())
            .add("--out-dir")
            .add(output.string())
            .add("--preset=" + preset);
        if (report) {
            arguments.add("--report").add(report->string());
        }
        return run_command(arguments);
    };

    SECTION("Nothing to process, or no such preset: exit 1, and no folder is made") {
        const Run no_images = run_on(empty, out);
        CHECK(no_images.exit_code == 1);
        CHECK(no_images.err.contains("No supported image files found"));
        CHECK_FALSE(fs::exists(out));

        const Run tiff_only = run_on(only_tiff, deep);
        CHECK(tiff_only.exit_code == 1);
        CHECK(tiff_only.err.contains("No supported image files found"));
        CHECK_FALSE(fs::exists(keeper.path() / "deep")); // not even the first folder of the path

        const Run no_preset = run_on(images, out, "no_such_preset");
        CHECK(no_preset.exit_code == 1);
        CHECK(no_preset.err.contains("Unknown preset"));
        CHECK_FALSE(fs::exists(out));
    }

    SECTION("Images to process: the folder is made, with the path to it") {
        const Run run = run_on(images, deep);
        CHECK(run.exit_code == 0);
        CHECK(is_contiguous_output(deep, 1));
    }

    SECTION("Every image fails: the folder the run made goes away again, with the path to it") {
        const fs::path gone = keeper.path() / "gone" / "out";
        const Run run = run_on(broken, gone);
        CHECK(run.exit_code == 1);
        CHECK(run.out.contains("  Failed: 2"));
        CHECK_FALSE(fs::exists(keeper.path() / "gone"));
    }

    SECTION("A report written into that folder keeps it") {
        const Run run = run_on(broken, out, "iphone_16_pro_max", out / "report.json");
        CHECK(run.exit_code == 1);
        CHECK(run.out.contains("Report written to"));
        const std::vector<std::string> expected{"report.json"};
        CHECK(aw::spoofiq::tests::support::list_files(out) == expected);
    }

    SECTION("An output folder that was there before is not the run's to remove") {
        fs::create_directories(out);
        const Run all_failed = run_on(broken, out);
        CHECK(all_failed.exit_code == 1);
        CHECK(all_failed.out.contains("  Failed: 2"));
        CHECK(fs::is_directory(out));
        CHECK(fs::is_empty(out));

        const Run no_images = run_on(empty, out);
        CHECK(no_images.exit_code == 1);
        CHECK(fs::is_directory(out));
    }

#if !defined(_WIN32)
    SECTION("An output path that cannot be made leaves nothing of it behind either") {
        /* No file system takes a folder name of 300 characters. The path is made one folder
           at a time, so the first one exists by the time the second one fails. */
        const fs::path impossible = keeper.path() / "half" / std::string(300, 'a') / "out";
        const Run run = run_on(images, impossible);
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Failed to create output directory"));
        CHECK_FALSE(fs::exists(keeper.path() / "half"));
    }
#endif
}

TEST_CASE("A malformed config ends in a clear error and exit 1, never in a crash", "[cli][config]") {
    Scenario scenario;
    scenario.make_images(1);

    const auto run_with_config = [&](const std::string_view text) {
        write_file(scenario.config_path(), text);
        fs::remove_all(scenario.out());
        return run_command(scenario.command());
    };

    {
        const Run run = run_with_config(R"({ "manual_start_index": "abc" })");
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Error: the config file could not be read properly:"));
        CHECK(run.err.contains("manual_start_index: expected an integer, found a string"));
        CHECK(run.err.contains("Fix or delete the file, then run again."));
        CHECK_FALSE(fs::exists(scenario.out())); // nothing was started
    }
    {
        const Run run = run_with_config(
            R"({ "presets": [ { "id": "iphone_16_pro_max", "name": "Half broken", "iso": "fifty" } ] })");
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("presets[0].iso: expected an integer, found a string"));
        CHECK(run.err.contains("Could not write") == false);
    }
    {
        const Run run = run_with_config("{ not json");
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("is not valid JSON"));
    }

    /* A well-formed file that simply has other presets is not a broken config: the preset is unknown. */
    {
        const Run run = run_with_config(R"({ "presets": [ { "id": "something_else" } ] })");
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("Unknown preset: iphone_16_pro_max"));
        CHECK(run.err.contains("something_else"));
        CHECK_FALSE(run.err.contains("could not be read properly"));
    }

    /* A file with problems that do not matter is still a problem to fix, not something to guess on. */
    {
        const Run run = run_with_config(R"({ "theme": 5 })");
        CHECK(run.exit_code == 1);
        CHECK(run.err.contains("theme: expected a string, found an integer"));
    }
}

TEST_CASE("A default config that cannot be created is a warning, not an error", "[cli][config]") {
    TempDir keeper("cli_readonly");
    const fs::path in = keeper.path() / "in";
    const fs::path out = keeper.path() / "out";
    fs::create_directories(in);
    aw::spoofiq::tests::support::write_image(in / "a.jpg", 0);

#ifdef _WIN32
    SKIP("read-only folders are not modelled the same way on Windows");
#else
    /* A read-only HOME: the default config cannot be written there, the batch can still run. */
    const fs::path readonly_home = keeper.path() / "home";
    fs::create_directories(readonly_home);
    const auto env = ScopedEnv::config_home(readonly_home);
    const bool was_root = ::geteuid() == 0; // root ignores the permission bits
    if (!was_root) {
        fs::permissions(readonly_home, fs::perms::owner_read | fs::perms::owner_exec);
    }

    Arguments arguments("spoofiq");
    arguments.add("--cli")
        .add("--path-to-folder")
        .add(in.string())
        .add("--out-dir")
        .add(out.string())
        .add("--preset=iphone_16_pro_max");
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(out, 1));
    if (was_root) {
        CHECK(fs::exists(readonly_home / ".spoofiq" / "config.json")); // root could write after all
    } else {
        /* The console sink writes warnings to stderr, and this one is a warning. */
        CHECK(run.err.contains("could not create"));
        CHECK_FALSE(fs::exists(readonly_home / ".spoofiq"));
    }
#endif
}

TEST_CASE("An odd file in the output folder or an unreadable input ends in an error, never in a crash",
          "[cli][robust]") {
    Scenario scenario;
    scenario.make_images(2);
    const std::string odd_one = "not an output of this tool, and not an index either";
    write_file(scenario.out() / "IMG_test.jpg", odd_one);
    write_file(scenario.out() / "IMG_12.jpg", "nor is this");

    /* IMG_test.jpg used to end in std::stoi. */
    const Run run = run_command(scenario.command());
    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::width_of(scenario.out() / "IMG_0001.jpg") == 20);
    CHECK(aw::spoofiq::tests::support::width_of(scenario.out() / "IMG_0002.jpg") == 21);
    const std::vector<std::string> expected{"IMG_0001.jpg", "IMG_0002.jpg", "IMG_12.jpg", "IMG_test.jpg"};
    CHECK(aw::spoofiq::tests::support::list_files(scenario.out()) == expected); // the odd files are untouched

    /* The input path is a file. */
    Arguments arguments("spoofiq");
    arguments.add("--cli")
        .add("--path-to-folder")
        .add((scenario.in() / "photo_00.jpg").string())
        .add("--out-dir")
        .add(scenario.out().string())
        .add("--preset=iphone_16_pro_max");
    const Run not_a_folder = run_command(arguments);
    CHECK(not_a_folder.exit_code == 1);
    CHECK(not_a_folder.err.contains("not a directory"));
}

TEST_CASE("Paths with spaces, non-ASCII names and trailing slashes work", "[cli][paths]") {
    TempDir keeper("cli_paths");
    const fs::path in = keeper.path() / "my photos 2026";
    const fs::path out = keeper.path() / "out put";
    fs::create_directories(in);
    aw::spoofiq::tests::support::write_image(in / "holiday photo 1.jpg", 0);
#ifndef _WIN32
    /* Windows argv is the ANSI code page today (CODE-20); only the narrow form is checked there. */
    aw::spoofiq::tests::support::write_image(in / " zdjęcię.jpg", 1); // Polish
    aw::spoofiq::tests::support::write_image(in / "写真.jpg", 2);     // CJK
    aw::spoofiq::tests::support::write_image(in / "снимок.jpg", 3);   // Cyrillic
#endif
    const auto env = ScopedEnv::config_home(keeper.path());
    const std::size_t expected = aw::spoofiq::tests::support::list_files(in).size();

    const std::string in_with_slash = in.string() + "/";
    Arguments arguments("spoofiq");
    arguments.add("--cli")
        .add("--path-to-folder")
        .add(in_with_slash)
        .add("--out-dir")
        .add(out.string() + "/")
        .add("--preset=iphone_16_pro_max");
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 0);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(out, static_cast<int>(expected)));
}

/* ---------- the variation options (F-1, F-2) ---------- */

namespace {

/* GPS position (decimal degrees, signed) and the time of IFD0 of an output file. */
struct OutputPositionTime {
    std::optional<std::pair<double, double>> position;
    std::string taken;
};

OutputPositionTime position_and_time(const fs::path& file) {
    const std::string bytes = file_text(file);
    const spoofiq_test::ExifReader reader = spoofiq_test::ExifReader::from_jpeg(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
    const auto ifd0 = reader.read_ifd(8);
    REQUIRE(ifd0.has_value());
    OutputPositionTime result;
    const spoofiq_test::ExifEntry* taken = ifd0->find(spoofiq_test::TAG_DATETIME);
    REQUIRE(taken != nullptr);
    result.taken = spoofiq_test::ExifReader::ascii(*taken);
    if (const spoofiq_test::ExifEntry* pointer = ifd0->find(spoofiq_test::TAG_GPS_IFD_POINTER)) {
        const auto gps = reader.read_ifd(reader.u32(pointer->bytes));
        REQUIRE(gps.has_value());
        const auto decimal = [&](std::uint16_t tag) {
            const spoofiq_test::ExifEntry* value = gps->find(tag);
            REQUIRE(value != nullptr);
            return reader.rational(*value, 0) + reader.rational(*value, 1) / 60.0 + reader.rational(*value, 2) / 3600.0;
        };
        const spoofiq_test::ExifEntry* latitude_ref = gps->find(spoofiq_test::TAG_GPS_LATITUDE_REF);
        const spoofiq_test::ExifEntry* longitude_ref = gps->find(spoofiq_test::TAG_GPS_LONGITUDE_REF);
        REQUIRE(latitude_ref != nullptr);
        REQUIRE(longitude_ref != nullptr);
        const double latitude = decimal(spoofiq_test::TAG_GPS_LATITUDE);
        const double longitude = decimal(spoofiq_test::TAG_GPS_LONGITUDE);
        const bool south = spoofiq_test::ExifReader::ascii(*latitude_ref) == "S";
        const bool west = spoofiq_test::ExifReader::ascii(*longitude_ref) == "W";
        result.position = std::pair{south ? -latitude : latitude, west ? -longitude : longitude};
    }
    return result;
}

/* "YYYY:MM:DD HH:MM:SS" as seconds of that calendar (days_from_civil, Howard Hinnant). */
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

/* `command` with `extra` appended. */
Arguments command_with(const Arguments& command, const std::vector<std::string>& extra) {
    Arguments arguments = command;
    for (const std::string& argument : extra) {
        arguments.add(argument);
    }
    return arguments;
}

/* What the log of a run without --gps-seed names after `hint`: the seed it drew. */
std::string seed_after(const Run& run, const std::string_view hint) {
    const auto at = run.out.find(hint);
    INFO(run.out);
    REQUIRE(at != std::string::npos);
    std::string number;
    for (std::size_t i = at + hint.size(); i < run.out.size() && std::isdigit(static_cast<unsigned char>(run.out[i]));
         ++i) {
        number += run.out[i];
    }
    REQUIRE_FALSE(number.empty());
    return number;
}

} // namespace

TEST_CASE("The variation options parse in both spellings and fill the variation", "[cli][parser][variation]") {
    TempDir dir("cli_variation");
    const fs::path in = dir.path() / "in";
    fs::create_directories(in);
    const auto parse_with = [&](const std::vector<std::string>& extra) {
        Arguments arguments("spoofiq");
        arguments.add("--cli").add("--path-to-folder").add(in.string()).add("--out-dir").add("out").add("--preset=abc");
        return parse(command_with(arguments, extra));
    };

    /* One at a time as the next argument, a negative one included. */
    const auto spaced =
        parse_with({"--randomize-gps", "--gps-radius", "250", "--gps-seed", "42", "--custom-datetime",
                    "2024-09-30T14:23:45", "--shift-timestamp", "--shift-seconds", "-60", "--timestamp-jitter", "30"});
    REQUIRE(spaced);
    CHECK(spaced->variation.randomize_gps);
    CHECK(spaced->variation.gps_radius_meters == 250);
    CHECK(spaced->variation.seed == 42);
    CHECK(spaced->variation.base_datetime == "2024-09-30T14:23:45");
    CHECK(spaced->variation.shift_timestamp);
    CHECK(spaced->variation.shift_seconds == -60);
    CHECK(spaced->variation.jitter_seconds == 30);
    CHECK(spaced->variation.is_active());

    /* After an equals sign, with the bounds and the EXIF spelling of the time. */
    const auto equals = parse_with({"--randomize-gps", "--gps-radius=5000", "--gps-seed=2147483647",
                                    "--custom-datetime=2024:09:30 14:23:45", "--shift-timestamp",
                                    "--shift-seconds=-86400", "--timestamp-jitter=3600"});
    REQUIRE(equals);
    CHECK(equals->variation.gps_radius_meters == 5000);
    CHECK(equals->variation.seed == 2147483647);
    CHECK(equals->variation.base_datetime == "2024:09:30 14:23:45");
    CHECK(equals->variation.shift_seconds == -86400);
    CHECK(equals->variation.jitter_seconds == 3600);

    /* On its own, the time and the jitter are whole features; the radius and the shift need their switch. */
    const auto only_time = parse_with({"--custom-datetime", "2024-02-29T12:00:00+02:00"}); // a leap day, zone cut off
    REQUIRE(only_time);
    CHECK(only_time->variation.base_datetime == "2024-02-29T12:00:00+02:00");
    CHECK(only_time->variation.varies_time());
    CHECK_FALSE(only_time->variation.varies_gps());
    const auto only_jitter = parse_with({"--timestamp-jitter", "1"});
    REQUIRE(only_jitter);
    CHECK(only_jitter->variation.jitter_seconds == 1);
    CHECK(only_jitter->variation.varies_time());
    CHECK_FALSE(only_jitter->variation.shift_timestamp);

    /* Nothing given: the variation is off, and the rest of the run is as before. */
    const auto plain = parse_with({});
    REQUIRE(plain);
    CHECK_FALSE(plain->variation.is_active());
    CHECK_FALSE(plain->variation.randomize_gps);
    CHECK(plain->variation.base_datetime.empty());
    CHECK(plain->variation.seed == 0);
    CHECK(plain->preset_id == "abc");
    CHECK(plain->start_index == 1);

    /* A time that does not exist is not accepted. */
    for (const char* const bad : {"2024-02-30T10:00:00", "2023-02-29T00:00:00", "2024-13-01T00:00:00", "2024-09-30",
                                  "1969-07-20T20:17:40", "yesterday", "2024-09-30T25:00:00"}) {
        INFO(bad);
        const auto config = parse_with({"--custom-datetime", bad});
        REQUIRE_FALSE(config);
        CHECK(config.error().contains("Invalid custom datetime"));
        CHECK(config.error().contains(bad));
    }
}

TEST_CASE("A variation option that would do nothing, or a value out of range, is an error",
          "[cli][parser][variation]") {
    Scenario scenario;
    const fs::path out = scenario.out();
    const auto fails = [&](const std::vector<std::string>& extra, const std::string_view expected) {
        INFO(extra.front());
        const auto config = parse(command_with(scenario.command(), extra));
        REQUIRE_FALSE(config);
        CHECK(config.error().contains(expected));
    };

    /* The pairs: a switch needs its size, a size needs its switch, a seed needs a draw. */
    fails({"--randomize-gps"}, "--randomize-gps needs --gps-radius <METERS> (1 to 5000)");
    fails({"--gps-radius", "250"}, "--gps-radius does nothing without --randomize-gps");
    fails({"--gps-radius", "0"}, "--gps-radius does nothing without --randomize-gps");
    fails({"--randomize-gps", "--gps-radius", "0"}, "--randomize-gps needs a --gps-radius above 0");
    fails({"--shift-timestamp"}, "--shift-timestamp needs --shift-seconds <N> (-86400 to 86400, other than 0)");
    fails({"--shift-seconds", "30"}, "--shift-seconds does nothing without --shift-timestamp");
    fails({"--shift-timestamp", "--shift-seconds=0"}, "--shift-timestamp needs a --shift-seconds other than 0");
    fails({"--timestamp-jitter", "0"}, "--timestamp-jitter 0 does nothing: expected 1 to 3600");
    fails({"--gps-seed", "7"}, "--gps-seed does nothing without --randomize-gps or --timestamp-jitter");
    fails({"--custom-datetime", "2024-09-30T14:23:45", "--gps-seed", "7"},
          "--gps-seed does nothing without --randomize-gps or --timestamp-jitter");

    /* Values: whole numbers in range, nothing else. */
    fails({"--randomize-gps", "--gps-radius", "5001"},
          "Invalid GPS radius 5001: expected a whole number from 0 to 5000");
    fails({"--randomize-gps", "--gps-radius", "-5"}, "Invalid GPS radius -5");
    fails({"--randomize-gps", "--gps-radius", "2.5"}, "Invalid GPS radius 2.5");
    fails({"--randomize-gps", "--gps-radius", "abc"}, "Invalid GPS radius abc");
    fails({"--randomize-gps", "--gps-seed", "0"}, "Invalid GPS seed 0: expected a whole number from 1 to 2147483647");
    fails({"--randomize-gps", "--gps-seed", "-1"}, "Invalid GPS seed -1");
    fails({"--randomize-gps", "--gps-seed", "2147483648"}, "Invalid GPS seed 2147483648");
    fails({"--shift-timestamp", "--shift-seconds", "86401"},
          "Invalid shift seconds 86401: expected a whole number from -86400 to 86400");
    fails({"--shift-timestamp", "--shift-seconds", "-86401"}, "Invalid shift seconds -86401");
    fails({"--shift-timestamp", "--shift-seconds", "one"}, "Invalid shift seconds one");
    fails({"--timestamp-jitter", "3601"}, "Invalid timestamp jitter 3601: expected a whole number from 0 to 3600");
    fails({"--timestamp-jitter", "-1"}, "Invalid timestamp jitter -1");

    /* The grammar of every option holds for these too. */
    fails({"--randomize-gps", "--gps-radius", "10", "--gps-radius", "20"}, "Option --gps-radius is given twice");
    fails({"--randomize-gps=yes"}, "Option --randomize-gps does not take a value");
    fails({"--shift-timestamp=1"}, "Option --shift-timestamp does not take a value");
    fails({"--randomize-gps", "--gps-radius"}, "Missing value for --gps-radius");
    fails({"--randomize-gps", "--gps-radius", "--shift-timestamp"}, "Missing value for --gps-radius");

    /* Through the program: exit 1, the error and the usage, and nothing started. */
    const Run run = run_command(command_with(scenario.command(), {"--randomize-gps"}));
    CHECK(run.exit_code == 1);
    CHECK(run.err.contains("Error: --randomize-gps needs --gps-radius <METERS> (1 to 5000)"));
    CHECK(run.err.contains("Usage: spoofiq --cli"));
    CHECK(run.out.empty());
    CHECK(aw::spoofiq::tests::support::list_files(out).empty());

    /* A variation option is no longer "unknown": what a misspelt one says is the plain message. */
    const Run unknown = run_command(command_with(scenario.command(), {"--randomise-gps"}));
    CHECK(unknown.exit_code == 1);
    CHECK(unknown.err.contains("Error: Unknown option --randomise-gps"));
    CHECK_FALSE(unknown.err.contains("removed"));
}

TEST_CASE("A run with the variation options writes varied files and the same report", "[cli][run][variation]") {
    using aw::spoofiq::tests::support::output_name;
    Scenario scenario;
    scenario.make_images(4);
    const fs::path report = scenario.out().parent_path() / "report.json";

    Arguments arguments = scenario.command();
    arguments.add("--randomize-gps")
        .add("--gps-radius")
        .add("100")
        .add("--gps-seed")
        .add("77")
        .add("--custom-datetime")
        .add("2024-09-30T14:23:45")
        .add("--shift-timestamp")
        .add("--shift-seconds")
        .add("90")
        .add("--timestamp-jitter")
        .add("15")
        .add("--report")
        .add(report.string());
    const Run run = run_command(arguments);

    CHECK(run.exit_code == 0);
    CHECK(run.err.empty());
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(scenario.out(), 4));
    /* The log says what was varied, with which seed: the run can be repeated from it. */
    CHECK(run.out.contains(
        "Metadata variation: GPS within 100 m of the preset's position, base time 2024:09:30 14:23:45"));
    CHECK(run.out.contains("+90 s per file"));
    CHECK(run.out.contains("jitter of up to 15 s either way"));
    CHECK(run.out.contains("seed 77"));
    CHECK_FALSE(run.out.contains("the same files again")); // said only of a seed the run drew

    /* The position of the default preset, which the config created in the throw-away HOME. */
    const std::pair<double, double> centre{37.3349, -122.0090};
    const std::int64_t base = seconds_of("2024:09:30 14:23:45");
    int distinct = 0;
    std::optional<std::pair<double, double>> previous;
    for (int index = 1; index <= 4; ++index) {
        const OutputPositionTime metadata = position_and_time(scenario.out() / output_name(index));
        REQUIRE(metadata.position.has_value());
        const auto [latitude, longitude] = *metadata.position;
        const double north = (latitude - centre.first) * 111320.0;
        const double east =
            (longitude - centre.second) * 111320.0 * std::cos(centre.first * 3.14159265358979323846 / 180.0);
        const double distance = std::sqrt(north * north + east * east);
        INFO("IMG_" << index << " is " << distance << " m from the preset");
        CHECK(distance <= 101.0);
        const std::int64_t expected = base + 90 * (index - 1);
        CHECK(seconds_of(metadata.taken) >= expected - 15);
        CHECK(seconds_of(metadata.taken) <= expected + 15);
        if (!previous || *previous != *metadata.position) {
            ++distinct;
        }
        previous = *metadata.position;
    }
    CHECK(distinct == 4);

    /* The report is the documented one: the same keys and counts as without the options. */
    const auto json = aw::spoofiq::tests::support::read_json(report);
    REQUIRE_FALSE(json.is_discarded());
    REQUIRE(json.is_object());
    CHECK(json.size() == 4);
    CHECK(json["total_files"] == 4);
    CHECK(json["success_count"] == 4);
    CHECK(json["error_count"] == 0);
    CHECK(json["errors"].is_array());
    CHECK(json["errors"].empty());
}

TEST_CASE("A run without --gps-seed names the seed it drew, and that seed writes the same files again",
          "[cli][run][variation]") {
    using aw::spoofiq::tests::support::file_difference;
    using aw::spoofiq::tests::support::output_name;
    Scenario scenario;
    scenario.make_images(3);
    /* Every run counts from one base time. A run with the GPS varied and no --custom-datetime
       leaves the three EXIF times empty, and the writer stamps each file with the second in
       which it was written (resolve_datetimes, src/io/metadata_io.cpp): two runs with one seed
       whose writes fall into different seconds write different files (TEST-12). */
    const auto run_into = [&](const fs::path& out, const std::optional<std::string>& seed) {
        Arguments arguments("spoofiq");
        arguments.add("--cli")
            .add("--path-to-folder")
            .add(scenario.in().string())
            .add("--out-dir")
            .add(out.string())
            .add("--preset=iphone_16_pro_max")
            .add("--randomize-gps")
            .add("--gps-radius")
            .add("100")
            .add("--custom-datetime")
            .add("2024-09-30T14:23:45");
        if (seed) {
            arguments.add("--gps-seed").add(*seed);
        }
        return run_command(arguments);
    };

    constexpr std::string_view hint = "the same files again: --gps-seed ";
    const fs::path first = scenario.out() / "first";
    const Run drawn = run_into(first, std::nullopt);
    REQUIRE(drawn.exit_code == 0);
    const std::string number = seed_after(drawn, hint);
    CHECK(drawn.out.contains("seed " + number));

    /* The same files to the byte, compared through file_difference(): the bytes themselves
       must not reach a CHECK, where they crash Catch2's text layout. */
    const fs::path second = scenario.out() / "second";
    const Run repeated = run_into(second, number);
    REQUIRE(repeated.exit_code == 0);
    CHECK_FALSE(repeated.out.contains(hint));
    for (int index = 1; index <= 3; ++index) {
        const std::string difference = file_difference(first / output_name(index), second / output_name(index));
        INFO(difference);
        CHECK(difference.empty());
    }

    /* A run that draws its own seed again names another one, and its batch is another one's.
       Not every file has to differ: the position is a float, and at this radius two seeds give
       the file at one index the same point about once in 100 000. */
    const fs::path third = scenario.out() / "third";
    const Run other = run_into(third, std::nullopt);
    REQUIRE(other.exit_code == 0);
    CHECK(seed_after(other, hint) != number);
    int same = 0;
    for (int index = 1; index <= 3; ++index) {
        same += file_difference(first / output_name(index), third / output_name(index)).empty() ? 1 : 0;
    }
    CHECK(same < 3);
}
