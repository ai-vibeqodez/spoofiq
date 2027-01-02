# Changelog

All notable changes to Spoofiq are documented here.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.0.0/). New work goes under `## [Unreleased]`, in `### Added`, `### Changed`, `### Fixed` or `### Removed`, and becomes a dated entry at release. Work that is only planned is tracked in [`todo/`](todo/README.md), not here.

---

## [Unreleased]

### Added

- GPS randomization and timestamp shifting for a batch (F-1, F-2), as real functions on both paths: the options of v1.0.0 that did nothing and were removed in #8 are back. `proc::MetadataVariation` (`include/aw/spoofiq/proc/metadata_variation.hpp`) is the model and `BatchOrchestrator` applies it to every file before the image pipeline. **GPS**: with `--randomize-gps` the file at `IMG_{index}` gets a random point inside `--gps-radius` (1 to 5000 m) of the preset's position, uniform over the disc. **Time**: the file at `index` carries the base time (`--custom-datetime <ISO-8601>`, local time; the moment the batch started without it) plus `--shift-seconds` for every index after the start index of the batch (`--shift-timestamp`; negative goes back) plus a random whole number of seconds in ±`--timestamp-jitter` (1 to 3600); the three EXIF times, their UTC offsets and `gps_datetime` follow. Every random choice is a pure function of the seed and the output index, so `--gps-seed <N>` writes the same files again whatever path the batch takes and whatever files failed before (the variation follows the index); without a seed the batch draws one from the clock and the log says which. Nothing enabled: the output is that of v1.1.0
- The CLI refuses a variation option that would change nothing instead of ignoring it: `--randomize-gps` needs `--gps-radius` (nothing is guessed) and the other way round, `--shift-timestamp` and `--shift-seconds` need each other and the shift must not be 0, `--timestamp-jitter 0` is an error, and `--gps-seed` is an error without `--randomize-gps` or `--timestamp-jitter`. The "removed option" error is gone. A base time that does not exist (February 30th, before 1970) is an error with the expected format in the message
- A **"3. Metadata variation"** block in the Batch Spoofer tab, between the quick settings and the run: *Vary GPS position* with its radius, *Base time* (typed; empty is the moment of processing), *Shift timestamp per file* with a signed slider, *Jitter* and the seed. A variation the batch cannot use is said when START is pressed. Ten strings in the six languages; the run section is "4. Execution & Progress" now
- A `metadata_variation` object in `config.json` (`randomize_gps`, `gps_radius_meters`, `base_datetime`, `shift_timestamp`, `shift_seconds`, `jitter_seconds`, `seed`), off by default: a file of v1.1.0 has no such key and loads unchanged, and the keys of the v1.0.0 options stay ignored
- Core library API: `proc::MetadataVariation`, `BatchOrchestrator::Options::variation`, `BatchOrchestrator::metadata_for()`, `io::MetadataIO::format_local_datetime()` and `io::MetadataIO::parse_local_datetime()` (strict: a time that does not exist is `nullopt`)
- Tests of all of it: 19 test cases (148 in all, the folder picker's below included) — the default path tag for tag and byte for byte against v1.1.0's construction, exact and bounded shifts and jitter, positions inside the radius through the EXIF writer, byte-identical runs from one seed on the batch path and on the panel's path, the CLI options with every error message, the config object, and the new keys in every language
- A **Browse...** button next to the folder field of the Batch Spoofer tab. It opens the folder dialog of the operating system (tinyfiledialogs v3.22.2, fetched at build time from its git repository on SourceForge) and puts the chosen folder into the field, where it is saved as the input folder of the next start. On Windows that is the shell's folder browser; on Linux it is a dialog program of the desktop (zenity, kdialog, matedialog or qarma), which nothing here installs or links: without one the button opens a notice instead and the typed path works as before. Replaces the "(v1.1: file browser)" placeholder
- Drag-and-drop onto the window: a dropped folder becomes the input folder; dropped image files (`.jpg`, `.jpeg`, `.png`, `.bmp`) are exactly the input of the next batch, written into the folder of the first dropped file in name order (or its subfolder), with a row "N file(s) dropped. Output folder: ..." and a **Clear** button. The folder field is ignored until the list is cleared, a folder is chosen or one is dropped; other dropped files are counted like the TIFFs of a folder. The list lasts for the session
- Tests of the input of the batch panel without a window (15 test cases): the classification of a drop (a folder, images, unsupported files, paths that do not exist) and the panel itself in an ImGui context, its buttons pressed through their ImGui IDs with a scripted folder dialog, a batch started from dropped files
- UI library API: `ui::FolderPicker` (the folder dialog as an interface; `native_folder_picker()` is the one of the operating system), `ui::classify_dropped_paths()` and `ui::DroppedInput`, `ui::path_from_utf8()` and `ui::utf8_from_path()`, `UiRoot::queue_dropped_paths()` and `BatchSpooferPanel::apply_drop()`

### Changed

- README's roadmap has one `v1.2.0` bullet; REL-3 is recorded as done (released as v1.1.0 on 2027-01-01), and CODE-2 and F-1/F-2 are ticked in `todo/`
- The Japanese, Korean and Simplified Chinese font subsets are cut again (`tools/subset_fonts.py`, after reproducing the committed ones byte for byte) so that the new strings of the metadata variation and of the folder picker have their glyphs
- The folder field of the batch panel is read as UTF-8 when it becomes a path, on Windows too, where a folder with a character outside the ANSI code page was not found again
- The interface keeps a 16 px margin from the border of its window in every tab: the header, the tab bar, the separators, the full-width fields and the buttons no longer run from border to border, and a text that fills a line ends at that margin instead of being cut off. The window shows a scrollbar now, only when a tab is taller than it (the Batch Spoofer tab is, at 900x640): the bar sits in that margin at the right edge and covers nothing, so the rest of the tab is seen to be there and is reached without looking for the mouse wheel. In the Presets tab the two columns begin at the same height and the lines under their titles end with the column
- The Batch Spoofer tab fits a 1280x720 window at first start, in every language: its START button is in view without scrolling, and stays there with both switches of the "Metadata variation" block turned on. The room above the section titles is 12 px instead of a blank line, the frames in the tabs are 28 px tall instead of 32, and the radius and the shift slider sit on the row of their switch. In a smaller window (900x640) the tab still scrolls, and the window shows its scrollbar then

### Fixed

- `ExifData::gps_datetime` said `2024:09:30 14:23:45` for every file since v1.0.0, a constant from the Python prototype. It is the date of the file's timestamp now: a batch that gives a file its time sets it with the three EXIF times; otherwise it is empty, since the writer stamps the moment of processing. It was never written as a tag and still is not
- The labels of the **3. Metadata variation** block in the Batch Spoofer tab ran to the right edge of the window and were cut off there ("Base time:", "Jitter (+/- s):", "Seed (0 = new each batch):"), in every language and at every window width, and the hint under *Base time* sat right under the field. The labels of a tab keep the inset of the text inside a frame from the window border now, and the hints under a field (*Base time* and the folder) have a row spacing more room above and below and wrap in a narrow window instead of being cut off

---

## [1.1.0] - 2026-12-31

Version 1.1.0 carries what was planned as the v1.0.1 fix release — complete EXIF, working batch processing, safe writes, CI and the release pipeline — and the localization of the interface in six languages.

### Added

- Localization of the interface in English, Russian, German, Simplified Chinese, Japanese and Korean: the translations are JSON files under `locales/`, embedded into the executable at build time and looked up by key, with a fallback to English for a missing key. The tabs, panels, dialogs, status lines and Console log lines are translated; the CLI and the log file stay English. Nobody has looked at the translated interface on a real display yet: CI renders its first frame in every language under Xvfb (I18N-4)
- A language selector in the **Appearance** tab, and a `language` setting in `config.json` (`en`, `ru`, `de`, `zh-CN`, `ja`, `ko`): an alias such as `zh-cn` is brought into that spelling when the file is read, and an unknown value starts as English
- A font atlas per language, and the fonts to fill it: four subsets of Noto Sans CJK (SIL Open Font License 1.1; `assets/fonts/`, 224 760 bytes in all) are embedded into the executable like the translations, so no font has to be on the machine and the archives carry none. Japanese, Korean, Simplified Chinese and Russian are drawn from the subset of their script — Latin included, so one line is one typeface — and their atlas builds in 8 to 16 ms with 64 to 128 KB of texture, where the whole blocks of a system font took 0.5 to 1.3 s and 4 to 8 MB; English and German keep the font of the system and fall back to the subset where there is none. The atlas and the translations switch together between two frames
- `SPOOFIQ_FONT_PATH` and `SPOOFIQ_CJK_FONT_PATH` load the Latin part, or the script blocks of a CJK language (every ideograph, for file names the subsets do not cover), from a font file instead; a file that is missing or is no font is ignored
- `tools/subset_fonts.py`: regenerates the subsets and their `.ranges` files from the official Noto Sans CJK release (`Sans2.004`, SHA-256 pinned in the script), reproducibly
- `SPOOFIQ_LOCALE_DIR`: a directory whose `<code>.json` files replace the embedded locales, in any build; debug builds also read `./locales` from the working directory, so a translation can be edited without a rebuild
- Tests of the localization: every English key in every locale with the same placeholders, every format key filled, the English locale printable ASCII, the `language` setting normalized, glyph ranges that cover every translation, atlas rebuilds deferred to the frame boundary, stable tab identities across languages, the labeled widgets inline in a wide window and wrapped in a narrow one; the atlas of every language built from the bundled fonts, with a glyph that has ink for every code point of every translation and of every selector label (a translation with a character its subset lacks fails the build, which is the signal to run the subset script), and the two font variables replacing a part of the bundle; and an opt-in check (`spoofiq_tests "[fonts-real]"`) that goes through font files from the environment
- CI: the Linux baseline check opens the window once per language under Xvfb, at its first start and from a config file that holds nothing but `language`, and keeps the first frames as the artifact `gui-first-frame`; its rendering container gets no CJK font (DejaVu comes along with fontconfig), so the Japanese, Korean and Chinese frames show glyphs that exist nowhere on the system
- Build: on MSVC the targets of the project compile with `/utf-8`
- The Linux release binaries are built on an Ubuntu 22.04 baseline and tried where they have to start: `.github/docker/Dockerfile.release-linux-22.04` is built on the CI runner by `reusable__common__linux_baseline.yml`, which builds the Linux archives in it and fails unless every binary needs no glibc above 2.35 and no libstdc++ version, and — in plain `ubuntu:22.04` and `ubuntu:24.04` containers with only the runtime packages — loads, prints its version, converts an image with `--cli`, passes the test suite and opens its window under Xvfb (the first frames are kept as a workflow artifact). Every pull request and push to `main` runs the check with GCC; the release workflow runs it with both toolchains and takes its Linux archives from it
- A release workflow, `on_wfd__release` (run by hand on `main`): takes the version and these notes from the top section of this file, builds every preset with the tests and the sanitizers, and publishes three archives — `spoofiq-X.Y.Z-linux-gcc-15.tar.gz`, `spoofiq-X.Y.Z-linux-clang-22-libstdcxx.tar.gz` and `spoofiq-X.Y.Z-windows-msvc.zip`, each with the executable and a `README-INSTALL.txt` — plus `checksums.txt` (SHA-256); it then tags `vX.Y.Z` and opens the GitHub Release with those files and the notes. Everything but that last step was rehearsed in a dry run
- Continuous integration on every pull request and push to `main`: `make lint` (clang-format 22), eight builds — GCC 15 and Clang 22 (libstdc++ and libc++) on Linux, MSVC on Windows, each in Debug and Release — the tests of the Debug presets and a coverage floor of 80 % of the lines (82.5 % measured). A weekly run repeats the tests under ASan + UBSan and under TSan
- `Makefile` targets for CI and local use: `build`, `test` and `configure` (with `PRESET`), `lint`, `format`, `format-staged`, `coverage`, `asan`, `tsan`, `dist`, `deps` and `clean`
- The presets `gcc-15-coverage`, `gcc-15-asan` and `gcc-15-tsan`, and tests in `msvc-debug`
- Windows: `spoofiq_app.exe` started with `--cli`, `--help` or `--version` from a console prints to that console (the executable is a GUI application and has no console of its own). Not verified on Windows yet
- Automated tests behind one `ctest` test (Catch2 v3.6.0, 88 test cases): the EXIF writer, the image pipeline end to end (JPEG, PNG, BMP, all eight orientations, the ICC carry-over, failed and interrupted writes), the batch orchestrator (numbering policy, sorted order, corrupt input, cancellation), the batch pipeline (events, executor shutdown, event inbox, log sink), every CLI option with its exit codes, the JSON report and what a run leaves behind in `--out-dir`, config loading and saving, the saved appearance applied to an ImGui context, and a guard that fails on a character the default font cannot draw in a UI string or a built-in preset
- Core library API: `io::write_file_atomically()`, `ImageIO::encode_jpeg()`, `Image::apply_exif_orientation()`, `MetadataIO::read_jpeg_metadata()` and `MetadataIO::inject_icc_profile()`, and `ExifData` fields for the orientation, the pixel size and the 35 mm focal length
- UI library API: `ui::apply_saved_appearance()`, `ui::apply_theme()`, `ui::apply_accent_color()` and `ui::apply_ui_scale()` (`include/aw/spoofiq/ui/appearance.hpp`) — the look of the Appearance tab as functions of their own, shared by the tab and the startup and callable without a window
- `BatchOrchestrator::collect_image_files()` and `BatchOrchestrator::Options` (start index, `skip_existing`) with a matching `process_batch()` overload, for callers such as the CLI
- `include/aw/spoofiq/event_bus/batch_event_inbox.hpp`: a thread-safe inbox that hands batch events to the UI thread in publication order

### Changed

- UI strings in C++ are keys (`core::tr("tab.batch")`): the text lives in the locale files only, and the ASCII guard of #15 checks the keys
- Widgets with translated labels keep a stable ImGui ID whatever the language, so the selected tab and the widget state survive a switch; buttons take the width of their text, labeled controls wrap or stack in a narrow window, and the presets tab goes to one column when two do not fit
- CI: the test suite runs under ASan + UBSan and under TSan on every pull request and push to `main`, as in the weekly run, and the batch tests twenty more times per sanitizer; a new test floods one event inbox from six concurrent batches while the consumer drains (#18, [todo/code-quality.md](todo/code-quality.md) → CODE-28)
- The Linux release archives need glibc 2.35 or newer instead of 2.43, and no libstdc++ version at all: they are no longer taken from the CI matrix, whose Ubuntu 26.04 containers produce binaries that start only on a system as new as theirs, but built on an Ubuntu 22.04 baseline with the new CMake option `SPOOFIQ_STATIC_CXX_RUNTIME` (OFF by default; GCC and Clang on Linux), which links libstdc++ and libgcc statically into `spoofiq_app` and `spoofiq_tests` while glibc, libGL and the X11 libraries stay dynamic. With it, the archives start on Ubuntu 22.04 and 24.04, Debian 12, Fedora 37 and newer and RHEL 10 — not on RHEL 9, whose glibc is 2.34. The archive names are unchanged; `README-INSTALL.txt` of a Linux archive states the glibc the binary needs and the distributions that have it, read from the binary
- Overwrite and numbering policy, the same in the GUI and the CLI: an existing `IMG_XXXX.jpg` is never overwritten. With "Skip existing" (`--skip-existing`) the image goes to the next free index; without it that input fails with an error naming the file and the batch continues with the next input. A failed input takes no index, so the numbering has no gaps; inputs are processed in sorted name order whatever the file system returns, and hidden (dot-prefixed) files are not inputs
- The CLI runs through the same batch orchestrator as the GUI, so it follows that policy and its `--start-index` and `--skip-existing` options
- CLI options take their value as the next argument (`--start-index 100`) or after `=` (`--preset=iphone_16_pro_max`); an option given twice, a missing value and a `--start-index` outside 1 to 9999 are errors
- EXIF timestamps: files that are not given a timestamp are stamped with the moment of processing in local time, with the UTC offset in the `OffsetTime*` tags, instead of one fixed date for the whole batch; a timestamp in the ISO 8601 spelling (`2024-09-30T14:23:45`) is rewritten to the EXIF form
- Orientation, ICC profile and JPEG quality of the output are a documented behaviour of the image pipeline (README): the output is upright with Orientation 1, keeps the ICC profile of a JPEG source and is encoded at quality 95, which is a parameter of `ImageProcessor::process()` and `ImageIO::encode_jpeg()`
- Image files are read through `std::ifstream` and decoded from memory, which keeps file names outside the ANSI code page working on Windows; `ImageIO::save_jpeg()` and `save_png()` write through the same checked temporary-file-and-rename path as the pipeline
- Batch events carry a `batch_id` and a `sequence` number, because the event bus delivers them concurrently and unordered, and `BatchCancelledEvent` reports how many files were processed
- The built-in presets name the lens the way an iPhone does, in ASCII: `iPhone 16 Pro Max back triple camera 6.77mm f/1.78` instead of `Main: ƒ/1.78 mm; Ultra Wide: ƒ/2.2 mm; Telephoto: ƒ/2.8 mm`. The string is shown in the Presets tab and written into the EXIF `LensModel` tag; a config file written by 1.0.0 keeps its old text until the preset is edited
- Build: the presets carry the names of the org's CI matrix, modelled on `template_cpp` v0.6.10: `gcc-15-debug`, `gcc-15-release`, `clang-22-libcxx-debug`, `clang-22-libcxx-release`, `clang-22-libstdcxx-debug`, `clang-22-libstdcxx-release`, `msvc-debug`, `msvc-release`, plus the generic `dev`, `debug` and `release`. The old names (`debug-gcc`, `release-gcc`, `debug-clang`, `release-clang`, `debug-clang-libcxx`, `release-clang-libcxx`, `debug-msvc`, `release-msvc`, `clang18-libcxx`) are gone, the build directory is `build/<preset>`, and the `*-release` presets still build no tests while every other preset does
- Build: warnings are errors. `SPOOFIQ_WARNINGS_AS_ERRORS` is ON by default (`-DSPOOFIQ_WARNINGS_AS_ERRORS=OFF` is the opt-out; a build tree configured before this keeps the `OFF` of its cache) and reaches every target of the project for the first time — the object libraries behind `spoofiq_core`, `spoofiq_ui`, `spoofiq_app`, `spoofiq_overlay` and `spoofiq_tests` (which had no warning flags at all): `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror` on GCC and Clang, `/W4 /WX` on MSVC
- Build: the Windows executable is not code-signed (there is no certificate yet). A build used to fail whenever the certificate "AI-Warevo Code Signing" was missing; signing now runs only with `-DSPOOFIQ_CODE_SIGNING=ON` (certificate name in `SPOOFIQ_CODE_SIGN_CERTIFICATE`), and the executable is built unsigned otherwise
- Build: `aw_cmake_modules` is fetched from `ai-warevo/template_cpp` at tag `v0.6.10` (a local `../template_cpp` checkout is still preferred), and the dependencies that tracked moving branches are pinned: `aw_tpl` v4.2.8, `aw_tobus` v0.5.8 and stb at commit `2186693` (upstream has no tags). After pulling a changed pin, delete `build/` once: an existing `build/<preset>/_deps` checkout is reused as it is
- Build: spdlog is pinned to v1.17.0 (bundled fmt 12.1.0) instead of v1.14.1, which does not compile with Clang 22; the logger is unchanged
- Build: `spoofiq_app` has an install rule (`cmake --install build/<preset> --prefix <dir>`), which `make dist` uses for the release artifacts
- Code style: `src`, `include` and `tests` are formatted with clang-format 22, which `make lint` enforces; the tree had never been formatted to its own `.clang-format`
- README, `AGENTS.md` and `docs/ARCHITECTURE.md` describe the code on `main` again: the build state, presets and dependency pins, the CLI options and exit codes, the settings file, the supported formats and the image pipeline, the module list, the threading model, the release procedure, the state of CI and the known limitations; the planning moved to a prioritized backlog under `todo/`

### Fixed

- Every output image carries a complete, valid EXIF block: IFD0, an Exif IFD (ExifVersion, DateTimeOriginal/Digitized with their UTC offsets, FNumber, ISOSpeedRatings, FocalLength, FocalLengthIn35mmFilm, PixelXDimension/PixelYDimension, LensMake, LensModel) and a GPS IFD (GPSVersionID, latitude and longitude with their references), with every offset inside the segment and the entries of each directory sorted by tag; values that are not set are left out. Until now the block held only Make, Model, Orientation and Software followed by two IFD pointers into nothing, and the lens, exposure, date and GPS data of the preset never reached the file
- The EXIF segment was placed in front of the JFIF APP0, and injecting into a JPEG that already had EXIF produced a second EXIF segment; the segment now follows a leading JFIF APP0 and replaces what it describes
- Portrait photos came out sideways: the EXIF Orientation of a JPEG source (all eight values, mirrored ones included) is now applied to the pixels, so the output is upright and carries Orientation 1
- The ICC profile of a JPEG source was dropped; it is now carried over into an APP2 segment (kept for RGB JPEGs, nothing is added for sources without one)
- A failed write was reported as success and left a 0-byte or truncated `IMG_*.jpg` behind (full disk, target not replaceable). Images, the JSON report and the config file are now written through a unique temporary file next to the target, with the write, the flush and the close checked, and renamed over the target only once it is complete; on any failure the temporary file is removed and the error is returned, so a failed file leaves neither a truncated output nor a gap in the numbering
- GUI batch processing produced no files: the batch read its inputs from the stack of the panel after that had returned. It now owns everything it needs (`proc::BatchRequest`)
- Batch events never reached the panels, and pool threads wrote panel state and the log buffer while the UI thread read them: subscriptions are kept alive, the events go through a thread-safe inbox (`BatchEventInbox`) that `render()` drains once per frame so ImGui is only touched on the UI thread, the log buffer is guarded by the sink's lock and the logger is created on first use in a thread-safe way
- The "async" batch was a shell around the synchronous one and published a single progress event; it now processes one file per pool task and publishes `ProgressEvent` and `FileFinishedEvent` per file, then `BatchCompletedEvent` or `BatchCancelledEvent` with the totals
- Closing the window during a batch killed the worker mid-write: `TaskExecutor::spawn()` tracks its tasks and `shutdown(timeout)` waits for them (and returns `false` on a timeout) after asking running batches to stop after their current file
- The progress bar was full as soon as processing started (0-100 was passed where ImGui expects 0-1)
- A file named `IMG_test.jpg` in the output folder crashed the batch (`std::stoi`), and the folder scan of the batch panel threw on unreadable folders while running on every frame; both are non-throwing now and the file count is cached until the folder text changes
- Changing the theme could roll back a preset edited in another tab, because the three panels held three copies of the settings and each saved its own; one shared settings object (`ui::AppContext`) is owned by the application
- New and duplicated presets could get the id of an existing one, which made "the selected preset" ambiguous
- A config file with a field of the wrong type, or invalid JSON, terminated the application on start: the loader never throws now and returns usable settings together with a list of problems — the GUI logs them and uses the default for each broken field, the CLI reports them and exits 1. A first run whose default config cannot be saved is a warning, not an error
- `--skip-existing` was accepted and ignored, and an existing `IMG_XXXX.jpg` was silently overwritten; both follow the overwrite policy described above now
- The CLI was silent until the final summary and announced the report even when it could not be written: it now logs every processed file to stdout and warnings and errors to stderr, and "Report written to" is printed only when the report file was really written (a failed report is an error with exit 1)
- An unknown option was ignored silently; it is an error with the usage line (exit 1), and a removed option is named as such
- `--help` and `--version` were an error inside a `--cli` run although the usage line pointed at them: they print to stdout and exit 0 wherever they are on the command line (`-h` and `-v` too)
- `--cli` left an empty `--out-dir` behind when nothing was processed (unknown preset, nothing to process in the input folder, or every image failed). The output directory is created only once there are images to process, and one the run created itself is removed again when nothing was written into it; what was written, a report included, keeps it, and a directory that existed before is never removed
- The theme, accent color and UI scale saved in the config were not applied at startup: "Midnight" started as "Dark", and the accent color and the scale took effect only after their control was touched. The saved appearance is now applied before the first frame (`ui::apply_saved_appearance()`), a `ui_scale` outside 0.8–1.5 in the file is brought back into that range, and a theme name that is none of the three starts as Dark. The GUI start itself has not been run by hand yet; the function is tested headless with an ImGui context
- The title over the tabs read "spoofiq ?": the em dash is not in ImGui's default font, which draws `?` for it. The interface shows ASCII only now (a hyphen in the title), and a test fails on a UI string or a built-in preset with a character outside printable ASCII
- A fresh clone did not configure without a sibling `../template_cpp` checkout: the `aw_cmake_modules` fallback pointed at a repository that does not exist
- Every CI run failed before any job started: the four workflows called `reusable-pr-fast.yml`, `reusable-matrix.yml`, `reusable-sanitizers.yml`, `reusable-coverage-badge.yml` and `reusable-release.yml`, files that had been renamed in `ai-warevo/.github`, and the weekly one passed a literal `-D{{CMAKE_NAMESPACE}}_BUILD_TESTS=ON`
- The Clang presets did not build: `debug-clang` stopped inside the pinned spdlog 1.14.1 (`consteval` errors in its bundled fmt 10.2.1 with Clang 22), and the `*-clang-libcxx` and `clang18-libcxx` presets were documented as broken. They are replaced by the `clang-22-libcxx-*` and `clang-22-libstdcxx-*` presets of the org template, which build and pass their tests in CI
- The `OPTIONS` passed to `aw_fetch_dependency()` were silently dropped (it only applies quoted `"VAR value"` strings), so for example `GLFW_BUILD_WAYLAND=OFF` never reached GLFW on Linux and a machine without `wayland-scanner` stopped at configure; every `OPTIONS` block now uses the form the helper applies, with unchanged values
- Two Catch2 versions were fetched into one build: v3.4.0 from `tests/CMakeLists.txt` and v3.6.0 from the root; only the root fetches now
- MSVC, which had never compiled this code, found two things under `/W4 /WX`: `std::localtime`/`std::gmtime` are deprecated there (the EXIF timestamps use `localtime_s`/`gmtime_s` on MSVC now), and a test variable was unused on Windows
- A CLI test looked on stdout for the warning about a default config that could not be created; the CLI writes warnings to stderr. The branch of that test runs only for a non-root user, which the CI containers never use, so it failed the first sanitizer runs on a hosted runner (ASan and TSan alike) and nothing else

### Removed

- The options that did nothing: the CLI flags `--randomize-gps`, `--gps-radius`, `--custom-datetime`, `--shift-timestamp` and `--shift-seconds` (a script that still passes one gets an error that says so), the GUI controls for the current time, a custom datetime, the timestamp shift and the GPS embedding/randomization, and their settings fields. They may come back in a later version as real features; a config file that still has their keys loads as before
- `.tif`/`.tiff` as input formats: the decoder has no TIFF support, so such files were picked up and then failed with "Invalid image data". They are no longer inputs; the CLI reports how many TIFF files it ignored and the GUI shows them as not processed
- `BatchOrchestrator::process_batch()` without `Options` (the overload that took a plain start index); callers use the `Options` overload
- Outdated plan files: `PHASE_1_STATUS.md`, `PHASE_2_PLAN.md`, `PHASE_3_QA.md`, `RELEASE_PLAN.md`
---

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
- Catch2 v3.6.0 test framework with 46 assertions (now builds on debug-gcc, debug-clang)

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

No version before v1.0.1 has a git tag or a GitHub Release; tags are created by CI ([todo/ci-release.md](todo/ci-release.md) → REL-6).
