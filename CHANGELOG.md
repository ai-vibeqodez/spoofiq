# Changelog

All notable changes to Spoofiq are documented here.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.0.0/).

---

## [1.0.0] - 2026-11-25

### Fixed
- C4267: size_t → int conversion in batch_orchestrator.cpp (explicit cast)
- C4100: Unused parameter `total_files` removed from BatchOrchestrator::process_batch
- C4244: unsigned char → char in media_file.cpp lambda (explicit cast)
- GCC -Wsign-compare in image_processor.cpp (cast multiplication to size_t)
- **Critical:** ImageIO::load() was not populating image.data; stbi_load data is now copied to vector

### Changed
- Global warnings-as-errors: `-DSPOOFIQ_WARNINGS_AS_ERRORS=ON` in CMakeLists.txt
- Catch2 integration: Manual `add_test()` registration (v3 does not auto-export catch_discover_tests)
- CMakePresets now pass `-DGLFW_BUILD_WAYLAND=OFF` to avoid wayland-scanner dependency on fresh Linux

### Added
- Catch2 v3.4.0 test framework with 46 assertions (now builds on debug-gcc, debug-clang)

### Status
- ✅ Linux GCC build: 0 warnings, all tests pass
- ✅ Linux Clang build: 0 warnings, all tests pass
- ✅ Smoke test: 5/5 images processed, IMG_XXXX sequence generated, EXIF injected
- ✅ Documentation: README updated with build presets, troubleshooting, dev notes
- 🚧 Windows MSVC: Presets configured; CI validation in progress
- 📋 Release binaries: Awaiting CI pipeline output

---

## [Unreleased]

### Fixed
- The `OPTIONS` passed to `aw_fetch_dependency()` were silently dropped (it only applies quoted `"VAR value"` strings), so for example `GLFW_BUILD_WAYLAND=OFF` never reached GLFW on Linux; every `OPTIONS` block now uses the form the helper applies, with unchanged values
- The EXIF block of every output image was structurally invalid: it held only Make, Model, Orientation and Software followed by two IFD pointers into nothing (the segment ended before both of them), and the lens, exposure, date and GPS data of the preset never reached the file. `MetadataIO::build_exif_blob` now writes a complete little-endian TIFF block — IFD0, an Exif IFD (ExifVersion, DateTimeOriginal/Digitized with their UTC offsets, FNumber, ISOSpeedRatings, FocalLength, FocalLengthIn35mmFilm, PixelXDimension/PixelYDimension, LensMake, LensModel) and a GPS IFD (GPSVersionID, latitude and longitude with their references) — with every offset inside the segment and the entries of each directory sorted by tag; values that are not set are left out
- Portrait photos came out sideways: the pixels were written as stored and the Orientation tag always said 1. The EXIF Orientation of a JPEG source (all eight values, mirrored ones included) is now applied to the pixels, so the output is upright and carries Orientation 1, and the ICC profile of a JPEG source is carried over into an APP2 segment
- A failed write was reported as success and left a 0-byte or truncated `IMG_*.jpg` behind (full disk, target not replaceable): `ImageProcessor::process` ignored the result of its final write and of `close()`. It now encodes in memory and writes through a unique `<name>.tmp-<pid>-<counter>` file in the output directory, checks the write, the flush and the close, and renames it over the target only once it is complete; on any failure the temporary file is removed and the error is returned. The shared `.temp.jpg` in the output folder is gone. `write_json_report` and `ConfigManager::save` still write unchecked
- The EXIF APP1 segment was placed in front of the JFIF APP0, and injecting into a JPEG that already had EXIF produced a second EXIF segment instead of replacing the old one; the segment now follows a leading JFIF APP0 and replaces what it describes
- GUI batch processing produced no files: `AsyncBatchProcessor::process_batch_async` kept references to the stack of `BatchSpooferPanel::start_batch_processing()` after it returned (stack-use-after-return under ASan); the batch now owns everything it needs (`proc::BatchRequest`) (CODE-10)
- Batch events never reached the panels: the `Subscription` handles returned by `IEventBus::subscribe()` were discarded, which unsubscribes at once; they are members now and the events go through a thread-safe inbox that `render()` drains once per frame, so ImGui state is only touched on the UI thread (CODE-11)
- `TaskExecutor::spawn` dropped its task and `shutdown()` waited for nothing; spawned tasks are now tracked and `shutdown(timeout)` waits for them (returns `false` on timeout) and asks running batches to stop after their current file, so closing the window during a batch no longer kills the worker mid-write (CODE-12)
- The "async" batch was a shell around the synchronous one and published a single progress event; it now processes one file per pool task and publishes `ProgressEvent` and `FileFinishedEvent` per file, then `BatchCompletedEvent` or `BatchCancelledEvent` with the totals (CODE-12)
- A file named `IMG_test.jpg` in the output folder crashed `find_next_index` (`std::stoi`), and the folder scan of the batch panel threw on unreadable folders while running on every frame; both are non-throwing now and the file count is cached until the folder text changes (CODE-14 b/c)
- A failed file no longer leaves a gap in the `IMG_XXXX` numbering, and a failed write cannot leave a truncated output behind (CODE-15)
- The progress bar was full as soon as processing started (0-100 passed where ImGui expects 0-1)
- `ImGuiConsoleSink::get_logs()`/`clear_logs()` read the log buffer without the sink's lock while pool threads wrote to it, and the logger could be initialised twice from two threads; the buffer is locked and the logger is created on first use in a thread-safe way (CODE-17)
- New and duplicated presets could get the id of an existing one, which made "the selected preset" ambiguous
- A config file with a field of the wrong type, or invalid JSON, terminated the application on start (`from_json` threw and `ConfigManager::load()` did not catch): the loader never throws now and returns usable settings together with a list of problems — the GUI logs them and uses the default for each broken field, the CLI reports them and exits 1 (CODE-14 a)
- `ConfigManager::save()` ignored a failed write and wrote straight into the config file, so an interrupted write could destroy the settings: it writes to a temporary file next to the config and renames it over the old file only once the write succeeded, and reports what it could not do; a first run whose default config cannot be saved is a warning, not an error
- The CLI was silent until the final summary: `--cli` now logs every processed file to stdout and warnings and errors to stderr; "Report written to" is printed only when the report file was really written (a failed report is an error with exit 1; the report is written through a temporary file, so a failed write leaves the previous report as it was), and an unknown option is an error with the usage line instead of being ignored; `--help` and `--version` are not errors: they print and exit 0 wherever they are on the command line (CODE-16)
- `spoofiq_app.exe --cli`, `--help` and `--version` printed nothing when started from a console on Windows, because the executable is linked with `/SUBSYSTEM:WINDOWS`: the process attaches to the console of its parent and reopens `CONOUT$` for stdout and stderr before the first line of output (CODE-3; not verified on Windows yet, see QA-2)

### Changed
- EXIF timestamps: `ExifData` no longer defaults to a fixed date (`2024:09:30 14:23:45`). Files that are not given a timestamp are stamped with the moment of processing in local time, and the `OffsetTime*` tags carry the UTC offset; a timestamp given as ISO 8601 (`2024-09-30T14:23:45`) is rewritten to the EXIF form
- Orientation, ICC and JPEG quality are now a documented behaviour of the image pipeline: the output is always upright with Orientation 1, keeps the ICC profile of a JPEG source, and is encoded at quality 95 (full chroma resolution in stb_image_write) — the quality is a parameter of `ImageProcessor::process` and `ImageIO::encode_jpeg`
- Image files are read through `std::ifstream` and decoded from memory instead of through `stbi_load(path.string())`, which keeps names outside the ANSI code page working on Windows; `ImageIO::save_jpeg` and `save_png` write through the same checked temporary-file-and-rename path
- Planning moved to a prioritized backlog under `todo/` (v1.0.0 exit criteria, P0–P2 tasks, QA checklists)
- Overwrite policy: an existing `IMG_XXXX.jpg` is never overwritten. With "Skip existing" on, the image is written to the next free index and the existing file is left alone; with it off, that input fails with an error naming the file and the batch continues with the next input (CODE-15)
- Inputs are processed in sorted path order whatever order the file system returns them in, and hidden (dot-prefixed) files are not inputs (CODE-15)
- Batch events carry a `batch_id` and a `sequence` number, because the event bus delivers them concurrently and unordered; `BatchCancelledEvent` reports how many files were processed (CODE-17)
- One shared settings object (`ui::AppContext`) is owned by the application and passed to the batch, presets and appearance panels, instead of three copies that overwrote each other's changes on save (CODE-18)
- The CLI runs through `BatchOrchestrator::collect_image_files()` and the `Options` overload of `BatchOrchestrator::process_batch()`, so `--skip-existing` does what it says and the CLI follows the numbering and overwrite policy of the GUI (sorted inputs, never overwrite, no gaps); the old `process_batch(..., int start_index, ...)` overload is gone

### Added
- Catch2 tests for the EXIF writer, the image pipeline end to end (JPEG, PNG, BMP, the bundled fixture), all eight orientations, the ICC carry-over and failed writes (`tests/metadata_io_tests.cpp`, `tests/image_processor_tests.cpp`), checked with an independent test-only TIFF/EXIF reader in `tests/exif_test_parser.hpp`
- Batch tests: `tests/batch_orchestrator_tests.cpp` (numbering policy, sorted order, corrupt input, cancellation) and `tests/batch_pipeline_tests.cpp` (the async batch driven the way the panel drives it, executor shutdown, event inbox, log sink, shared settings); test images are generated in code (TEST-3, TEST-10)
- `BatchOrchestrator::collect_image_files()` and the `Options` overload of `BatchOrchestrator::process_batch()` (start index and `skip_existing`) for callers such as the CLI
- CLI tests (`tests/cli_tests.cpp`: every documented option, the error cases and exit codes, the report, the overwrite policy, TIFF, a malformed config) and config loading tests (`tests/config_load_tests.cpp`), driving `cli::run_cli_main()` and `ConfigManager::load()` with throw-away folders (TEST-4, the config part of TEST-9 and the `--report` part of TEST-3)
- `aw_cmake_modules` fallback now fetches `ai-warevo/template_cpp` (pinned to `v0.6.10`) instead of the non-existent `adembudak/template_cpp`, so a fresh clone configures without a sibling `../template_cpp` checkout; a local checkout is still preferred when present
- Pinned the FetchContent dependencies that still tracked moving branches: `aw_tpl` → `v4.2.8` and `aw_tobus` → `v0.5.8` (the newest releases still consumable through FetchContent), `stb` → commit `2186693` (upstream has no tags). Delete `build/` once after pulling: `aw_fetch_dependency()` reuses an existing `build/<preset>/_deps/*-src` checkout without updating it

### Removed
- Outdated plan files: `PHASE_1_STATUS.md`, `PHASE_2_PLAN.md`, `PHASE_3_QA.md`, `RELEASE_PLAN.md`
- The options that did nothing (CODE-2): the CLI flags `--randomize-gps`, `--gps-radius`, `--custom-datetime`, `--shift-timestamp`, `--shift-seconds` (a script that still passes one gets a clear error), the GUI controls for the current time, a custom datetime, the timestamp shift and the GPS embedding/randomization, and their settings fields. They come back in v1.1.0 as real features; a config file that still has their keys loads as before
- `.tif`/`.tiff` as input formats (CODE-1): the decoder has no TIFF support, so such files were picked up and then failed with "Invalid image data". They are no longer inputs; the CLI reports how many TIFF files it ignored and the GUI shows them as not processed

### Planned for v1.1 & Beyond
- GPS coordinate randomization
- Timestamp jitter and shifting
- File browser with native OS dialogs
- Video processing (MP4/MOV)

---

## [0.5.0] - Beta 2

### Added - Beta 2 (v0.5.0)
- **Production-ready image batch processor**
- Three-tab UI: Batch Spoofer, Presets & Devices, Console
- Device preset management with add/edit/delete/duplicate
- JSON persistence for settings and presets
- Real-time event bus integration (tobus)
- Batch processing with multi-file input (newline-separated paths)
- Progress tracking with cancel button
- Error dialogs for input validation
- spdlog-based logging system with live console viewer
- 46 passing test assertions (Catch2 v3)

### Technical
- C++23 strict (std::expected, std::format, std::filesystem)
- CMake FetchContent: imgui v1.91.8-docking, nlohmann/json v3.11.3, spdlog v1.14.1, aw_tpl v3.1.0, aw_tobus, stb
- Modular OBJECT libraries for incremental compilation
- stb_image/stb_image_write for image I/O via FetchContent
- Manual EXIF structure building (TIFF/EXIF spec)
- Atomic IMG_XXXX sequence generation
- Thread-safe batch processing with CancellationToken

### Known Limitations
- Video processing deferred (requires TagLib integration)
- File browser deferred (requires nativefiledialog-extended)
- GPS randomization deferred (manual coordinates only)
- Timestamp randomization deferred (current time only)
- Image format conversion deferred (RGB images fully supported)

---

## [0.4.0] - Alpha 3

### Added - Alpha 3 (v0.4.0)
- Presets & Devices panel
- Add/edit/delete device presets
- JSON preset persistence via ConfigManager
- Hardcoded iPhone 16 Pro Max default

---

## [0.3.0] - Alpha 2

### Added - Alpha 2 (v0.3.0)
- ConfigManager with nlohmann/json
- AppSettings structure (last_input_dir, export settings, presets)
- JSON load/save to ~/.config/spoofiq/config.json

---

## [0.2.0] - Alpha 1

### Added - Alpha 1 (v0.2.0)
- Modular architecture: 8 OBJECT libraries
- core/types: PanelId, DrawCommand, IPanel, PanelRegistry, OverlayCanvas
- io: image_io (stb), metadata_io (EXIF builder)
- proc: image_processor, video_processor stubs
- UI fullscreen dockspace with 3 tabs

---

## [0.1.0] - MVP

### Added - MVP (v0.1.0)
- Initial Dear ImGui desktop app
- GLFW/OpenGL host
- Basic window with ESC to quit
- CMake build system with FetchContent
- Catch2 v3 test framework

---

[0.5.0]: https://github.com/yourusername/spoofiq/releases/tag/v0.5.0
[0.4.0]: https://github.com/yourusername/spoofiq/releases/tag/v0.4.0
[0.3.0]: https://github.com/yourusername/spoofiq/releases/tag/v0.3.0
[0.2.0]: https://github.com/yourusername/spoofiq/releases/tag/v0.2.0
[0.1.0]: https://github.com/yourusername/spoofiq/releases/tag/v0.1.0
