/* F-4: what a drop onto the window is for the batch, decided without a window.
   ui::classify_dropped_paths() sorts the paths GLFW hands over into the folder of the input
   and the images of the next batch; the panel (tests/batch_panel_input_tests.cpp) only shows
   the result. The paths and the conversions around them are the same on every platform:
   GLFW and ImGui speak UTF-8, std::filesystem::path reads narrow text in the ANSI code page
   on Windows. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/ui/dropped_input.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::TempDir;
using aw::spoofiq::tests::support::write_image;
using aw::spoofiq::ui::DroppedInput;
using Kind = DroppedInput::Kind;

std::vector<std::string> names(const std::vector<fs::path>& paths) {
    std::vector<std::string> result;
    for (const fs::path& path : paths) {
        result.push_back(path.filename().string());
    }
    return result;
}

/* A folder with two images, a TIFF and a text file; the drop in the tests picks from it. */
struct Loose {
    fs::path jpg;
    fs::path png;
    fs::path bmp;
    fs::path upper;
    fs::path tif;
    fs::path txt;
};

Loose make_loose(const fs::path& folder) {
    fs::create_directories(folder);
    Loose files;
    files.jpg = folder / "x.jpg";
    files.png = folder / "y.png";
    files.bmp = folder / "z.bmp";
    files.upper = folder / "Photo.JPG";
    files.tif = folder / "scan.tif";
    files.txt = folder / "notes.txt";
    write_image(files.jpg, 1);
    write_image(files.png, 2, Format::png);
    write_image(files.bmp, 3, Format::bmp);
    write_image(files.upper, 4);
    {
        std::ofstream out(files.tif, std::ios::binary);
        out << "not a tiff";
    }
    {
        std::ofstream out(files.txt, std::ios::binary);
        out << "not an image";
    }
    return files;
}

} // namespace

TEST_CASE("An empty drop is ignored and changes nothing", "[ui][drop]") {
    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({});
    CHECK(dropped.kind == Kind::ignored);
    CHECK_FALSE(dropped.changes_input());
    CHECK(dropped.files.empty());
    CHECK(dropped.unsupported == 0);
}

TEST_CASE("One dropped folder is the input folder", "[ui][drop]") {
    TempDir dir("drop_folder");
    const fs::path folder = dir.path() / "pictures";
    const Loose files = make_loose(folder);
    REQUIRE(fs::create_directory(dir.path() / "empty"));

    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({folder});
    CHECK(dropped.kind == Kind::folder);
    CHECK(dropped.changes_input());
    CHECK(dropped.folder == folder);
    CHECK(dropped.files.empty());
    CHECK(dropped.unsupported == 0);

    /* Whatever is in it, even nothing: the folder scan is the panel's business. */
    const DroppedInput empty = aw::spoofiq::ui::classify_dropped_paths({dir.path() / "empty"});
    CHECK(empty.kind == Kind::folder);
    CHECK(empty.unsupported == 0);
    CHECK(files.jpg.filename() == "x.jpg"); // the folder was filled
}

TEST_CASE("A drop of files keeps the images, sorted, and counts the rest", "[ui][drop]") {
    TempDir dir("drop_files");
    const fs::path folder = dir.path() / "loose";
    const Loose files = make_loose(folder);
    REQUIRE(fs::create_directory(dir.path() / "other"));

    /* In the order a file manager might hand them over, with everything that is not an input
       among them: a TIFF, a text file, another folder, a path that is not there. */
    const DroppedInput dropped =
        aw::spoofiq::ui::classify_dropped_paths({files.tif, files.png, dir.path() / "other", files.upper,
                                                 dir.path() / "gone.jpg", files.txt, files.jpg, files.bmp});
    CHECK(dropped.kind == Kind::files);
    CHECK(dropped.changes_input());
    CHECK(dropped.folder.empty());
    /* Case-insensitive, like the folder scan; in sorted path order, whatever the drop order. */
    CHECK(names(dropped.files) == std::vector<std::string>{"Photo.JPG", "x.jpg", "y.png", "z.bmp"});
    CHECK(dropped.unsupported == 4);
}

TEST_CASE("A drop of files inside a folder does not make that folder the input", "[ui][drop]") {
    TempDir dir("drop_mixed");
    const fs::path folder = dir.path() / "loose";
    const fs::path other = dir.path() / "other";
    REQUIRE(fs::create_directory(other));
    const Loose files = make_loose(folder);

    /* A folder next to files is one of several paths: it is not read, it is counted. */
    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({folder, files.jpg, other});
    CHECK(dropped.kind == Kind::files);
    CHECK(dropped.folder.empty());
    CHECK(dropped.files == std::vector<fs::path>{files.jpg});
    CHECK(dropped.unsupported == 2);

    /* Two folders are not "a dropped folder" either. */
    const DroppedInput two = aw::spoofiq::ui::classify_dropped_paths({folder, other});
    CHECK(two.kind == Kind::ignored);
    CHECK(two.unsupported == 2);
}

TEST_CASE("A drop of only unsupported files is ignored and counts them", "[ui][drop]") {
    TempDir dir("drop_unsupported");
    const fs::path folder = dir.path() / "loose";
    const Loose files = make_loose(folder);

    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({files.tif, files.txt});
    CHECK(dropped.kind == Kind::ignored);
    CHECK_FALSE(dropped.changes_input());
    CHECK(dropped.files.empty());
    CHECK(dropped.unsupported == 2);
}

TEST_CASE("Paths that do not exist are unsupported, whatever they are called", "[ui][drop]") {
    TempDir dir("drop_missing");
    const fs::path gone_jpg = dir.path() / "missing.jpg";
    const fs::path gone_folder = dir.path() / "missing_folder";
    REQUIRE_FALSE(fs::exists(gone_jpg));
    REQUIRE_FALSE(fs::exists(gone_folder));

    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({gone_jpg, gone_folder});
    CHECK(dropped.kind == Kind::ignored);
    CHECK(dropped.files.empty());
    CHECK(dropped.unsupported == 2);
}

TEST_CASE("A dropped image counts whatever its name starts with", "[ui][drop]") {
    TempDir dir("drop_hidden");
    const fs::path folder = dir.path() / "loose";
    const Loose files = make_loose(folder);
    /* The folder scan leaves a dot-prefixed file alone; a drop is the user naming the file. */
    const fs::path hidden = folder / ".holiday.jpg";
    write_image(hidden, 5);

    const DroppedInput dropped = aw::spoofiq::ui::classify_dropped_paths({hidden, files.jpg});
    CHECK(dropped.kind == Kind::files);
    CHECK(names(dropped.files) == std::vector<std::string>{".holiday.jpg", "x.jpg"});
    CHECK(dropped.unsupported == 0);
}

TEST_CASE("UTF-8 text and paths convert into each other, names in any language included", "[ui][drop]") {
    using aw::spoofiq::ui::path_from_utf8;
    using aw::spoofiq::ui::utf8_from_path;

    const std::string_view utf8 = "/tmp/Bilder/Urlaub caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC.jpg";
    const fs::path path = path_from_utf8(utf8);
    CHECK(utf8_from_path(path) == utf8);
    CHECK(utf8_from_path(path.filename()) == utf8.substr(utf8.rfind('/') + 1)); // the name, as UTF-8

    CHECK(utf8_from_path(path_from_utf8("")) == "");
    /* The display form of a path is what the interface needs, never an empty string for a
       name the ANSI code page has no character for (it used to go through path::string()). */
    CHECK(utf8_from_path(fs::path{}) == "");
}
