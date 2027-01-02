# Spoofiq

**Professional image batch processor for iOS metadata spoofing**

Spoofiq is a C++23 native desktop application for batch-processing images and embedding authentic Apple iPhone EXIF metadata. Built with Dear ImGui for a responsive, fullscreen dockable interface.

**Current state**: v1.1.0 (2026-12-31) — the fixes of the v1.0.1 scope (complete EXIF, working batch processing, safe writes), CI, the release pipeline and the localization in six languages. Binaries of v1.1.0 are on the [Releases](../../releases) page (Linux and Windows archives with `checksums.txt`, built by the release workflow); for the work since, build from source (see [Build](#build)).

**Platforms**: Windows and Linux. macOS is not supported in 1.0.x (no preset, no CI job, never run there).

**What is verified, and where** (state of 2026-12-26: the CI of [PR #12](https://github.com/ai-warevo/spoofiq/pull/12), [run 51921413990](https://github.com/ai-warevo/spoofiq/actions/runs/51921413990), its first run on `main`, [run 51929500800](https://github.com/ai-warevo/spoofiq/actions/runs/51929500800), and the `dry_run` of the release workflow from [PR #13](https://github.com/ai-warevo/spoofiq/pull/13), [run 51934998639](https://github.com/ai-vibeqodez/spoofiq/actions/runs/51934998639) on `ubuntu-26.04` containers and runners and `windows-latest`; the tests since 2026-12-27, with the ASCII guard: the CI of [PR #15](https://github.com/ai-warevo/spoofiq/pull/15), [run 52066144739](https://github.com/ai-warevo/spoofiq/actions/runs/52066144739); the localization since 2026-12-28: the CI of [PR #16](https://github.com/ai-warevo/spoofiq/pull/16), [run 52296656712](https://github.com/ai-warevo/spoofiq/actions/runs/52296656712)):

- ✅ Linux, GCC 15 and Clang 22 (with libstdc++ and with libc++), Debug and Release: every target, `spoofiq_app` included, builds from a fresh clone with 0 warnings (warnings are errors)
- ✅ Tests: 149 test cases pass with GCC 15, Clang 22 + libstdc++, Clang 22 + libc++ and MSVC (the metadata variation in the CI of [PR #23](https://github.com/ai-warevo/spoofiq/pull/23), [run 53249058580](https://github.com/ai-warevo/spoofiq/actions/runs/53249058580), and the layout of the Batch Spoofer tab in the CI of [PR #24](https://github.com/ai-warevo/spoofiq/pull/24), [run 53287264291](https://github.com/ai-warevo/spoofiq/actions/runs/53287264291), both green on all 14 jobs: the eight builds, ASan + UBSan, TSan, the coverage floor and the Linux baseline check; the same suite clean under both sanitizers on one headless machine); the font tests build the atlas of every language from the fonts the executable carries and need no font on the machine (the opt-in check with font files of your own, `[fonts-real]`, is skipped without its variables)
- ✅ Windows MSVC (Visual Studio 2026), Debug and Release: `spoofiq_app.exe` builds with `/W4 /WX`, `spoofiq_tests.exe` passes in Debug
- ✅ ASan + UBSan and TSan: the test suite runs clean on a hosted runner, in the sanitizer jobs of the release workflow's dry run and of the first weekly run on `main` ([run 52231056432](https://github.com/ai-warevo/spoofiq/actions/runs/52231056432), 2026-12-28; both sanitizers green, nothing reported)
- ✅ Localization (PR #16): the six languages are embedded and complete (every English key in every locale, the placeholders equal, the English locale ASCII), the window opens in each of them under Xvfb on Ubuntu 22.04 and 24.04 (frames in the artifact `gui-first-frame` of the run above), and since PR #17 the Japanese, Korean, Simplified Chinese and Russian glyphs come from font subsets the executable carries: that CI checks glyph by glyph in containers that hold no font at all (`spoofiq_tests "[fonts]"`) and renders the frames in a container without a CJK font. Coverage 84.5 % of the lines. Sanitizers, locally and headless only: ASan + UBSan clean in three runs; TSan clean in one of three runs of the batch tests, and what it reports in the others is in the batch pipeline, on `main` as well ([todo/code-quality.md](todo/code-quality.md) → CODE-28)
- ✅ Release workflow, everything but its last job: the version and the notes come from `CHANGELOG.md`, the three Release archives are built with `checksums.txt`, and the Linux binaries answer `spoofiq_app --version` with the version CI wrote
- ✅ The "Metadata variation" block renders in the six languages in the first frame the Linux baseline job captures (PR #23, artifact `gui-first-frame`, Ubuntu 22.04 and 24.04): the new glyphs of the regenerated subsets are there; nothing of it was clicked (the controls are covered at the API level, the block not at all)
- ✅ Folder picker and drag-and-drop (PR #22): the paths of a drop sorted without a window, the batch panel with dropped files, the Browse button and a batch started from dropped files pass headless with GCC 15, Clang 22 (libstdc++ and libc++), MSVC and under ASan + UBSan and TSan in the CI of PR #22 ([run 53249474399](https://github.com/ai-warevo/spoofiq/actions/runs/53249474399), 2027-01-02), and the window opens with the **Browse...** button on the row of the folder field in every language under Xvfb on Ubuntu 22.04 and 24.04 (frames in the artifact `gui-first-frame` of that run). The dialog of the operating system and a real drop were never used by hand (QA-1)
- 🚧 `spoofiq_app` has never been **used** by hand: CI builds it and, since the ubuntu-22.04 baseline, opens its window headlessly under Xvfb (Mesa's software renderer, on Ubuntu 22.04 and 24.04; the first frames are the workflow artifact `gui-first-frame`), but nobody has clicked through it. The batch panel, progress bar, console tab and window close are covered by tests at the API level only
- ✅ The last job of the release workflow, on 2027-01-01 ([run 53111933596](https://github.com/ai-warevo/spoofiq/actions/runs/53111933596)): the tag `v1.1.0` and the GitHub Release with the three archives and `checksums.txt` ([todo/ci-release.md](todo/ci-release.md) → REL-3)
- 🚧 Never run by hand: the Windows executable

---

## Features

✅ **Working:**
- **Batch processing**: JPG/JPEG/PNG/BMP → JPEG with a complete EXIF block (camera, dates, exposure, lens, GPS); multi-file input with `IMG_XXXX` sequence generation
- **Image pipeline**: the source orientation is applied to the pixels, the ICC profile is carried over, files are written atomically
- **Device presets**: manage camera/phone metadata profiles (add/edit/delete/duplicate) with JSON persistence
- **Real-time logging**: event bus integration with live console display
- **Progress tracking**: cancelable batch operations with per-file progress
- **Safe numbering**: an existing `IMG_XXXX.jpg` is never overwritten, inputs are processed in sorted order, a failed file leaves no gap
- **CLI mode**: for scripts and automation, with exit codes and a JSON report
- **Input validation**: folder existence, preset selection, file format checks
- **Metadata variation** (v1.2.0 work): each file of a batch can get a random position inside a radius around the preset's and a time of its own (a base time, a shift per file, a random jitter), reproducible from a seed; off by default
- **Folder picker and drag-and-drop**: pick the input folder in the dialog of the operating system (**Browse...**), or drop a folder or image files onto the window
- **C++23 strict**: std::expected, std::format, std::filesystem (no exceptions)
- **Six languages**: the interface in English, Russian, German, Simplified Chinese, Japanese and Korean, with the font atlas rebuilt per language from fonts the executable carries (236 KB of Noto Sans CJK subsets), so no font has to be installed
- 149 passing test cases (Catch2 v3.6.0; the check with font files of your own is skipped unless the font variables are set)

⏱️ **Planned (see [Roadmap](#roadmap)):**
- Video processing (MP4/MOV metadata injection)


---

## UI Overview

**Four-tab fullscreen interface:**

1. **Batch Spoofer**: choose the input (a folder: typed, picked with **Browse...** or dropped onto the window; or image files dropped onto the window) and a device preset, optionally vary position and time per file, start the batch, follow per-file progress, cancel
2. **Presets & Devices**: manage camera/phone metadata profiles
3. **Appearance**: theme, accent color, UI scale, language
4. **Console**: real-time log viewer with filtering and search

The language of the interface is English, Russian, German, Simplified Chinese, Japanese or Korean (v1.1.0 work; see [Localization](#development)). Press **ESC** to quit. A batch that is running when the window is closed stops after the file it is writing. In debug builds, **F12** toggles the ImGui style editor.

---

## Build

**Requirements:**
- C++23 compiler: GCC 15 or Clang 22 on Linux, and the MSVC of Visual Studio 2026 on Windows (what CI uses) — verified with GCC 15.2 and Clang 22.1
- CMake 3.25 or newer (`cmake_minimum_required` says 3.23, but the build uses keywords that need 3.25) — verified with 4.5; Ninja on Linux
- Linux: OpenGL headers and the X11 development headers; GLFW itself is fetched and built by CMake
- Everything else is fetched by CMake and pinned (see [Architecture](#architecture))

**Presets** (`CMakePresets.json`; the build directory is `build/<preset>`):

| Preset | Compiler | Config | Tests |
|--------|----------|--------|-------|
| `gcc-15-debug` | GCC 15 | Debug | yes |
| `gcc-15-release` | GCC 15 | Release | no |
| `clang-22-libstdcxx-debug`, `clang-22-libstdcxx-release` | Clang 22, libstdc++ | Debug, Release | yes, no |
| `clang-22-libcxx-debug`, `clang-22-libcxx-release` | Clang 22, libc++ | Debug, Release | yes, no |
| `msvc-debug`, `msvc-release` | MSVC (Visual Studio 18 2026 generator), Windows only | Debug, Release | yes, no |
| `dev`, `debug`, `release` | whatever `cc`/`c++` are on the system (`build/Debug`, `build/Release`) | Debug, Release | yes, no |
| `gcc-15-coverage`, `gcc-15-asan`, `gcc-15-tsan` | GCC 15 with `--coverage`, ASan + UBSan or TSan (`make coverage`, `make asan`, `make tsan`) | Debug | yes |

The `gcc-15-*` and `clang-22-*` presets need the compilers under exactly those names (`gcc-15`/`g++-15`, `clang-22`/`clang++-22`); the `msvc-*` presets exist on Windows only.

**Linux (GCC 15):**
```bash
sudo apt install libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev
# (or: make deps)

make build PRESET=gcc-15-debug              # cmake --preset + cmake --build --preset
./build/gcc-15-debug/spoofiq_app            # Run the app

# The same by hand:
cmake --preset gcc-15-debug
cmake --build build/gcc-15-debug
```

GLFW is built with its X11 backend only on Linux.

**Windows (MSVC, Visual Studio 2026):**
```cmd
cmake --preset msvc-debug
cmake --build build/msvc-debug --config Debug
.\build\msvc-debug\Debug\spoofiq_app.exe
```

The executable is not code-signed unless the build is configured with `-DSPOOFIQ_CODE_SIGNING=ON` and the certificate "AI-Warevo Code Signing" is in the certificate store.

**Linux release binaries (the ubuntu-22.04 baseline):** the Linux archives of a release are not built in the org's CI images (Ubuntu 26.04, glibc 2.43), because a binary linked there does not start on an older system. They are built in the image of [`.github/docker/Dockerfile.release-linux-22.04`](.github/docker/Dockerfile.release-linux-22.04) — `ubuntu:22.04` (glibc 2.35) with GCC 15 from the `ubuntu-toolchain-r` PPA, Clang 22 from `apt.llvm.org`, CMake 4.5.0 from the Kitware release tarball and the X11/OpenGL development packages — with `-DSPOOFIQ_STATIC_CXX_RUNTIME=ON`, which links libstdc++ and libgcc into `spoofiq_app` (and `spoofiq_tests`). glibc, libGL and the X11 libraries stay dynamic. The same build for a local check:

```bash
docker build -f .github/docker/Dockerfile.release-linux-22.04 -t spoofiq-release-linux-22.04 .github/docker
docker run --rm -v "$PWD":/work -w /work spoofiq-release-linux-22.04 \
  make dist PRESET=gcc-15-release CMAKE_ARGS=-DSPOOFIQ_STATIC_CXX_RUNTIME=ON
objdump -T build/dist/gcc-15-release/spoofiq_app | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1   # GLIBC_2.35
```

`SPOOFIQ_STATIC_CXX_RUNTIME` is OFF by default and is for GCC and Clang on Linux only (CMake stops otherwise).

**Tests (Linux):**
```bash
make test PRESET=gcc-15-debug               # ctest --preset
./build/gcc-15-debug/tests/spoofiq_tests    # the same tests, with the assertion count
```

One `ctest` test (`spoofiq_tests`): 149 test cases, about 230 000 assertions (Catch2 v3.6.0). Tests are built when `SPOOFIQ_BUILD_TESTS` is ON: in the `*-debug`, `gcc-15-coverage`, `gcc-15-asan`, `gcc-15-tsan` and `msvc-debug` presets and in a plain top-level build; the `*-release` presets turn them off. They cover configuration loading and saving, the EXIF writer, the image pipeline, the batch orchestrator, the async batch pipeline, the CLI (options, exit codes, the report, and what a run leaves behind in `--out-dir`), the metadata variation of a batch (the default path against v1.1.0's output, exact shifts, bounded jitter, positions inside the radius, byte-identical runs from one seed), the saved appearance (theme, accent color and UI scale applied to an ImGui context, which needs no window), the text of the interface (the string literals of the UI sources and the built-in presets are printable ASCII, and the atlas of every language has a glyph with ink for every code point of its translations, built from the bundled fonts), the input of the batch panel (a drop classified without a window, the panel drawn in an ImGui context with its buttons pressed through their ImGui IDs) and the layout of the Batch Spoofer tab (its frame read back from the draw lists at three window sizes and in two narrow ones with wide text); of the UI, the panel registry and the shared settings object are tested as well, and nothing that needs a window.

## Continuous integration

`.github/workflows/` calls the reusable workflows of `ai-warevo/.github`:

- Every pull request to `main` and every push to `main` (`on_pr__main.yml`, `on_push__main.yml`): `make lint` (clang-format 22, the tree is formatted with it), the eight presets of the table above built in the org's `ubuntu-26.04` containers and on `windows-latest` — `spoofiq_app` included — with the tests of the Debug presets, a coverage report with a floor of 80 % of the lines (84.5 % measured with the bundled fonts, 83.3 % with the localization, 82.5 % before; nothing is deployed), and the *Linux baseline* check of the release binaries (below) with GCC
- Every Monday 00:00 UTC and by hand (`on_schedule__weekly_deep.yml`): the tests under ASan + UBSan and under TSan, and coverage with the same floor. First run on `main` on 2026-12-28 ([run 52231056432](https://github.com/ai-warevo/spoofiq/actions/runs/52231056432)): both sanitizers and the coverage report green
- By hand on `main` (`on_wfd__release.yml`): makes a release from this CHANGELOG — see [Release procedure](#release-procedure). Rehearsed end to end except for its last job ([run 52044635856](https://github.com/ai-vibeqodez/spoofiq/actions/runs/52044635856), on a fork)

The org's Linux CI images carry no OpenGL/X11 headers, so the Linux jobs run `make deps` (apt-get) before `make build`.

**The Linux baseline check** (`reusable__common__linux_baseline.yml`, the job "Linux baseline"): builds the image of `.github/docker/Dockerfile.release-linux-22.04` on the runner (`docker build`; kept in the actions cache under a key made of the Dockerfile — 1.5 min to build, 1 min to restore), builds the GCC Release binary and the Debug tests in it with `SPOOFIQ_STATIC_CXX_RUNTIME=ON`, and fails unless

- every binary needs no `GLIBC_` symbol version above 2.35 and no `GLIBCXX_` version at all, and links neither `libstdc++` nor `libgcc_s`;
- in a plain `ubuntu:22.04` container and a plain `ubuntu:24.04` container with only the runtime packages installed (`libopengl0 libglx0 libgl1 libglu1-mesa libx11-6 libxrandr2 libxinerama1 libxcursor1 libxi6`; [`.github/scripts/linux-runtime-packages.sh`](.github/scripts/linux-runtime-packages.sh)), `ldd` finds every library, `spoofiq_app --version` prints, `--cli` converts `tests/fixtures/test_input.jpg`, and `spoofiq_tests` passes.

The release workflow runs the same job with both toolchains and takes its Linux archives from it. The job also opens the window of every Release binary under Xvfb with Mesa's software renderer in both containers (the window has to exist and the program still run 8 s later; the first frames are kept as the run's artifact `gui-first-frame`) — nothing is clicked there, and nobody has used the interface by hand (QA-1 to QA-3).

### Release procedure

1. On `main`, in one commit: rename `## [Unreleased]` in `CHANGELOG.md` to `## [X.Y.Z] - YYYY-MM-DD` and set `VERSION` to `X.Y.Z`. The workflow stops before building anything while the top section is still `[Unreleased]`, when the heading has no date, or when `VERSION` says another version.
2. Dispatch **on_wfd__release** on `main` (Actions → on_wfd__release → Run workflow). `dry_run` rehearses: everything runs but the last job, and the archives end up as the workflow artifact `release-archives`. `expected_version` (optional) stops the run before anything is built unless the CHANGELOG says exactly that version.
3. The workflow reads the version and the release notes from that CHANGELOG section, builds all eight presets (lint and the tests of the Debug presets included), runs the sanitizers, builds the two Linux binaries on the ubuntu-22.04 baseline with the C++ runtime linked in and tries them in plain `ubuntu:22.04` and `ubuntu:24.04` containers (the Linux baseline check above, with both toolchains), and packages exactly three presets: `spoofiq-X.Y.Z-linux-gcc-15.tar.gz`, `spoofiq-X.Y.Z-linux-clang-22-libstdcxx.tar.gz` and `spoofiq-X.Y.Z-windows-msvc.zip`, each with the executable and a `README-INSTALL.txt`, plus `checksums.txt` (SHA-256). No Debug build ships.
4. Without `dry_run`, it tags the commit it built as `vX.Y.Z` and opens the GitHub Release with those four files and the notes from the CHANGELOG, and nothing else. Tags and Releases come only from this workflow.
5. Add a new `## [Unreleased]` section on top for the next cycle.

The Linux archives need glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 37 and newer, RHEL 10, Ubuntu 24.04; not RHEL 9, which has 2.34) and the C libraries of the GUI; their `README-INSTALL.txt` names both from the binary itself. In CI they loaded, printed their version, converted an image with `--cli` and passed the test suite of the same build in plain `ubuntu:22.04` and `ubuntu:24.04` containers with only the runtime packages; on a physical installation of any distribution nobody has tried them. The Windows archive needs the Visual C++ 2015-2022 Redistributable, and the Windows executable is not code-signed ([todo/ci-release.md](todo/ci-release.md) → REL-2).

---

## Architecture

- **Core modules** (`spoofiq_core`, built from small object libraries): `core` types, `io` (image and EXIF/ICC metadata, atomic writes), `proc` (image processor, batch orchestrator, async batch processor, task executor, video stub), `config`, `cli`, `logging`, `event_bus`
- **UI layer** (`spoofiq_ui`): ImGui panels (batch_spoofer, presets, console, appearance) around one shared settings object
- **Dependencies (FetchContent, pinned in `CMakeLists.txt`)**:
  - **UI**: imgui (v1.91.8-docking), GLFW (3.4)
  - **Config**: nlohmann/json (v3.11.3)
  - **Logging**: spdlog (v1.17.0; v1.14.1 did not compile with Clang 22)
  - **ai-warevo libraries**: aw_tpl v4.2.8 (thread pool and tasks), aw_tobus v0.5.8 (event bus)
  - **Images**: stb_image + stb_image_write (commit `2186693`; upstream has no tags)
  - **Tests**: Catch2 (v3.6.0)
- **CMake modules**: aw_cmake_modules from [ai-warevo/template_cpp](https://github.com/ai-warevo/template_cpp) v0.6.10 — from a local `../template_cpp/cmake` checkout when present, otherwise fetched via FetchContent
- **EXIF**: manual TIFF/EXIF structure building (no external library)

See [ARCHITECTURE.md](docs/ARCHITECTURE.md) for module DAG, threading model and design decisions.

---

## Usage

### Help and Version

```bash
spoofiq_app --help          # Show help text
spoofiq_app -h              # Short form
spoofiq_app --version       # Show version
spoofiq_app -v              # Short form
```

Both also work next to the CLI arguments (`spoofiq_app --cli --help`): they print to stdout and exit 0 before anything is run.

### GUI Mode (Default)

Launch `spoofiq_app` with no arguments to open the GUI:

1. Go to **Presets & Devices** tab → the built-in presets are there; "iPhone 16 Pro Max" is selected by default
2. Go to **Batch Spoofer** tab:
   - Enter the folder path (one folder; the images directly inside it are processed in name order)
   - Optionally tick "Export to subfolder" (output goes to a subfolder of it instead), "Skip existing IMG_XXXX files" or "Auto-detect next index" (or set a manual start index)
   - Select preset from dropdown
   - Optionally vary the metadata per file (see [Metadata variation](#metadata-variation)): a random GPS position inside a radius, a base time with a shift and a jitter per file
   - Click **START BATCH PROCESSING** (the button shows how many files it found)
3. Output files: `IMG_0001.jpg`, `IMG_0002.jpg`, etc. — from the start index, by default the next free index after the highest `IMG_XXXX.jpg` in the output folder
4. Press **CANCEL** to stop after the current file
5. Check **Console** tab for detailed logs
6. In the **Appearance** tab, the language selector under the theme switches the whole interface (English, Russian, German, Simplified Chinese, Japanese, Korean); the choice is saved to `config.json` as `language`

The overwrite policy is the same as in CLI mode (see below).

**Choosing the input without typing:**

- **Browse...** opens the folder dialog of the operating system and puts the chosen folder into the field (it starts on the folder that is in the field). On Windows that is the shell's folder browser; on Linux it is a dialog program of the desktop, **zenity** (GNOME and most distributions), kdialog (KDE), matedialog or qarma: nothing is installed or linked for it. Without one the button opens a notice ("No folder dialog") instead, and the typed path works as before. The dialog is modal: the window draws nothing until it is closed.
- **Drop a folder** anywhere on the window: it becomes the input folder, like one chosen with Browse.
- **Drop image files** (`.jpg`, `.jpeg`, `.png`, `.bmp`, case-insensitive): they are exactly the input of the next batch, whatever the folder field says. The tab shows "N file(s) dropped. Output folder: ..." with a **Clear** button; the folder field is greyed out and ignored until you click Clear, choose a folder with Browse or drop one. The outputs are written into the folder of the first dropped file (in name order), or its subfolder with "Export to subfolder". A dropped file of another type (TIFF, video, anything else) is not processed and is counted, like the TIFFs of a folder. The list lasts for the session; it is not saved.
- A drop can arrive while another tab is open: the input changes all the same, and the Batch Spoofer tab shows it when you go there.

### CLI Mode (Agents & Automation)

Run `spoofiq_app` with `--cli` flag for headless batch processing without GUI:

**Basic usage:**
```bash
spoofiq_app --cli --path-to-folder /path/to/images --out-dir /path/to/output --preset=iphone_16_pro_max
```

**Command-line arguments:**
- `--cli` *(required)* — Enable CLI mode (no GUI/GLFW window)
- `--path-to-folder <path>` *(required)* — Input folder containing images (`.jpg`, `.jpeg`, `.png`, `.bmp`; every other file, TIFF included, is ignored). Only files directly inside the folder are read, in sorted name order
- `--out-dir <path>` *(required)* — Output directory. Created only when there is something to write (with the path to it); a run that fails before the first image, or writes no image, leaves no new directory behind (a `--report` placed inside it keeps it)
- `--preset=<preset_id>` *(required)* — Device preset ID (e.g., `iphone_16_pro_max`)
- `--start-index <N>` *(optional, default: 1)* — First index for the `IMG_XXXX` sequence (1 to 9999)
- `--skip-existing` *(optional flag)* — Leave an existing `IMG_XXXX.jpg` alone and write the image to the next free index
- `--report <path>` *(optional)* — Write JSON report to file
- `--randomize-gps` *(optional flag)* — Each file gets a random position inside `--gps-radius` of the preset's; needs `--gps-radius`
- `--gps-radius <METERS>` *(optional)* — Radius of `--randomize-gps`, 1 to 5000; needs `--randomize-gps`
- `--gps-seed <N>` *(optional)* — Seed of the random position and the jitter, 1 to 2147483647; a new one per run without it (the log says which). With `--randomize-gps` or `--timestamp-jitter`
- `--custom-datetime <ISO-8601>` *(optional)* — Time of the first file, local time (e.g. `2024-09-30T14:23:45`); the moment the batch started without it
- `--shift-timestamp` *(optional flag)* — Each file after the first is `--shift-seconds` later; needs `--shift-seconds` other than 0
- `--shift-seconds <N>` *(optional)* — Seconds between two files, −86400 to 86400, not 0 (negative: earlier); needs `--shift-timestamp`
- `--timestamp-jitter <SECONDS>` *(optional)* — Each file is moved by a random −N..+N seconds, 1 to 3600

An option with a value takes it as the next argument (`--start-index 100`) or after `=` (`--preset=iphone_16_pro_max`); an option given twice is an error. An unknown option, a missing required option or an invalid value is an error (exit 1), as is a config file that cannot be read.

**Metadata variation** (the options above, [F-1 and F-2](todo/post-1.0.md)): off by default, and a batch without it writes the preset's position and the moment of processing into every file, as in v1.1.0.

- **GPS**: the file written at `IMG_{index}` gets a random point inside the radius around the preset's position, uniformly over the disc (`r = R·sqrt(u)`, a uniform angle; metres become degrees with `dLat = north/111320` and `dLon = east/(111320·cos(lat))`). Near a pole the latitude is capped at 90; a preset whose position is not a place keeps it.
- **Time**: the file at `index` carries the base time, plus `shift_seconds` for every index after the start index of the batch, plus a random whole number of seconds in ±`jitter`. The three EXIF times, their UTC offsets (`OffsetTime*`) and `gps_datetime` all follow. The base time is a local wall-clock time read on the machine's zone, from 1970 on; a date that does not exist (`2024-02-30T10:00:00`) is refused.
- **Reproducible**: every random choice is a function of the seed, the output index and nothing else, so the same seed writes the same files whatever the path (the batch or the GUI's async one), whatever files failed or were skipped before, and in whatever order they come. The shift counts indexes, not files: a failed input takes no index, so the survivors stay evenly spaced. Without `--gps-seed` the run draws a seed from the clock and prints it (`the same files again: --gps-seed N`).
- **No option that does nothing**: `--randomize-gps` without `--gps-radius` is an error (`--randomize-gps needs --gps-radius <METERS> (1 to 5000): the radius is not guessed`), `--gps-radius` without `--randomize-gps` too (`does nothing without --randomize-gps`), likewise the `--shift-timestamp`/`--shift-seconds` pair (and a shift of 0 with the flag on), `--timestamp-jitter 0`, and `--gps-seed` without `--randomize-gps` or `--timestamp-jitter`. All of them exit 1 with the message and the usage, before anything is read.
- **In the GUI**: the block "3. Metadata variation" of the Batch Spoofer tab, persisted in `config.json` as `metadata_variation` (see [Settings](#settings)); a value the batch cannot use is said when START is pressed.
- **The JSON report is the same** whatever the options: counts and errors, nothing about the variation.

**Overwrite policy:** an existing `IMG_XXXX.jpg` is never overwritten. With `--skip-existing` the image goes to the next free index; without it, an input whose `IMG_XXXX.jpg` already exists fails with an error naming the file and the batch continues with the next input. A failed input takes no index, so the numbering has no gaps.

During the run every processed file is logged to stdout; warnings and errors (and the list of failed files) go to stderr.

**Exit codes:**
- `0` — Success: every file processed, and the report written if one was requested; also when `--help` or `--version` was printed
- `1` — Error: unknown or invalid option, unreadable config file, preset not found, folder not readable, at least one file failed, or the report could not be written

**Example with report:**
```bash
spoofiq_app --cli \
  --path-to-folder ./images \
  --out-dir ./output \
  --preset=iphone_16_pro_max \
  --start-index=100 \
  --report=./report.json
```

**Example with the metadata variation** (a position within 120 m and a time 45 s apart, jittered by up to 10 s, the same files again with the same seed):

```bash
spoofiq_app --cli \
  --path-to-folder ./images \
  --out-dir ./output \
  --preset=iphone_16_pro_max \
  --randomize-gps --gps-radius 120 \
  --custom-datetime 2024-09-30T14:23:45 \
  --shift-timestamp --shift-seconds 45 \
  --timestamp-jitter 10 \
  --gps-seed 7
```

**JSON Report Format:**
```json
{
  "total_files": 4,
  "success_count": 3,
  "error_count": 1,
  "errors": [
    "Failed: broken.jpg | Failed to load image: no SOF"
  ]
}
```
`total_files` counts the images that were attempted; each entry of `errors` names the input file and the reason it failed. The report is written through a temporary file, so a failed write leaves the previous report as it was.

---

## Troubleshooting

| Issue | Cause | Solution |
|-------|-------|----------|
| `cmake: command not found` | CMake not installed | `sudo apt install cmake` (Linux) or download from cmake.org (Windows) |
| `Could NOT find OpenGL` (missing: OPENGL_opengl_LIBRARY OPENGL_glx_LIBRARY OPENGL_INCLUDE_DIR) | GL headers missing | `sudo apt install libgl1-mesa-dev` |
| `Could NOT find X11`, or `RandR headers not found` from glfw | X11 development headers missing: GLFW is built with its X11 backend | `sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev` |
| `ctest`: `No tests were found!!!` | the `*-release` presets build no tests (`SPOOFIQ_BUILD_TESTS=OFF`) | use a `*-debug` preset, or configure with `-DSPOOFIQ_BUILD_TESTS=ON` |
| `make test` prints "builds no tests (SPOOFIQ_BUILD_TESTS=OFF)" | the same | use a `*-debug` preset |
| `CMAKE_C_COMPILER not found` / `g++-15: not found` / `clang++-22: not found` in a `gcc-15-*` or `clang-22-*` preset | the compiler is not installed under that name (Ubuntu 26.04: `gcc-15 g++-15`, or `clang-22 libc++-22-dev libc++abi-22-dev`, the packages of the org's CI images) | install it, or use the `debug`, `release` or `dev` presets, which take whatever `cc`/`c++` are |
| `Could NOT find OpenGL` in CI or `make deps` changes nothing | the org's `ci-cpp23` images have no OpenGL/X11 headers | the Linux jobs run `make deps` first; a GUI image exists only for `gcc-15` (`ci-cpp23-gui`) |
| `make lint` reports formatting differences | the tree is formatted with clang-format 22, which CI uses; other versions differ on a few constructs | `make format` with clang-format 22 (`CLANG_FORMAT=<path>` picks another binary) |
| Home directory read-only | the settings cannot be saved to `~/.spoofiq/` | the app still runs on the defaults and says so in the log; start it with a writable `HOME`, e.g. `HOME=/tmp ./spoofiq_app` |
| A character shows as `?` in the interface | it is outside the fonts the executable carries (an ideograph of a file name that the translations do not use, for instance), or, in English or German, outside the font of the system | start the app with `SPOOFIQ_CJK_FONT_PATH=<cjk font>`, which loads the whole script blocks from that file (`SPOOFIQ_FONT_PATH=<latin font>` for the Latin part); see [Localization](#development) |

---

## Development

**Compiler warnings:**
- Every target of the project, the tests included, compiles with `-Wall -Wextra -Wpedantic`, and warnings are errors: `SPOOFIQ_WARNINGS_AS_ERRORS` is ON by default, adding `-Wshadow -Wconversion -Werror` (`/W4` with `/WX` on MSVC) to the object libraries behind `spoofiq_core`, `spoofiq_ui`, `spoofiq_app`, `spoofiq_overlay` and `spoofiq_tests`. `-DSPOOFIQ_WARNINGS_AS_ERRORS=OFF` is the opt-out. GCC 15, Clang 22 (libstdc++ and libc++) and MSVC build everything with 0 warnings in CI, in Debug and Release. A build tree configured before #11 keeps the `OFF` in its cache: pass `-DSPOOFIQ_WARNINGS_AS_ERRORS=ON` once or delete `build/`
- clang-tidy is not run: `.clang-tidy` enables every check and the code has not been made clean under it ([todo/code-quality.md](todo/code-quality.md) → CODE-26)

**Code style:**
- The code is formatted with clang-format 22 (`.clang-format`): `make lint` checks it, `make format` applies it, `make format-staged` the staged files
- C++23 strict (std::expected, std::format, std::filesystem — no exceptions)
- Modular OBJECT libraries for incremental builds
- Event-driven via aw::tobus; async tasks via aw::tpl

**Dependencies:**
- All dependencies are pinned in `CMakeLists.txt`. After changing a pin, delete `build/` once: an existing `build/<preset>/_deps` checkout is reused as-is and is not moved to the new revision
- `OPTIONS` passed to `aw_fetch_dependency()` must be one quoted `"VAR value"` string per entry; an unquoted pair is silently dropped
- spdlog is pinned to v1.17.0 because v1.14.1 (bundled fmt 10.2.1) does not compile with Clang 22

**Testing:**
- Catch2 v3.6.0 with 149 test cases, run as one `ctest` test; the font tests build the atlas of every language from the bundled fonts and need no font on the machine, and one opt-in check with font files of your own is skipped unless `SPOOFIQ_FONT_PATH` or `SPOOFIQ_CJK_FONT_PATH` is set
- Run via `make test PRESET=gcc-15-debug`, `ctest --preset gcc-15-debug` or `./build/gcc-15-debug/tests/spoofiq_tests`
- `make asan` and `make tsan` build and run the same tests under ASan + UBSan and under TSan, `make coverage` measures them (needs `gcovr` and `gcov-15`; report in `build/coverage/`)

**Localization:**
- The interface is translated into six languages — `locales/en.json`, `de.json`, `ja.json`, `ko.json`, `ru.json` and `zh-CN.json` — which `cmake/embed_locales.cmake` embeds into the executable at build time as ASCII-escaped string literals (one `\xNN` per byte: every compiler produces the same bytes, and MSVC needs no BOM for them). `en.json` is the reference: every other locale defines every English key with the same `{}` placeholders, and tests fail otherwise
- Every string the GUI shows goes through `core::tr("key")` or `core::tr_format("key", args...)` (`include/aw/spoofiq/core/i18n.hpp`); a key missing from a language falls back to English, and a key missing everywhere is shown as the key. A string literal in a UI source that is not printable ASCII fails `tests/ui_ascii_tests.cpp`, so the translated text lives in the JSON files only. The CLI output and the log file stay English
- Widgets with translated labels take the visible text and a stable ImGui ID apart (`ui::stable_label()`, the `labeled_*` helpers of `include/aw/spoofiq/ui/widgets.hpp`), so the selected tab, the focus and the widget state survive a language switch. Buttons take the width of their text, and labeled controls wrap or stack in a narrow window
- Fonts: `include/aw/spoofiq/ui/font_manager.hpp` builds the font atlas for the active language alone, and the atlas and the translations switch together between two frames. The executable carries its fonts: four subsets of Noto Sans CJK (SIL Open Font License 1.1; `assets/fonts/`, with the license, a NOTICE and a README; 241 664 bytes in all: Latin and Cyrillic 28 120, Japanese 80 000, Korean 52 148, Simplified Chinese 81 396), embedded by `cmake/embed_fonts.cmake` the way the locales are, so the archives carry no font file and a machine needs none:

  | Languages | Font of the atlas |
  |------------|-------------------|
  | `ja`, `ko`, `zh-CN` | the bundled subset of the language, cut from the Regular weight of its regional face. It carries the Latin too, so one line is one typeface, and the atlas holds a few hundred glyphs: 12 to 16 ms and 128 KB to build, against 0.5 to 1.3 s and 4 to 8 MB for the whole blocks of a system font |
  | `ru` | the bundled Latin and Cyrillic subset: the same look on every machine, and Cyrillic where a Linux has no DejaVu Sans |
  | `en`, `de` | a font of the system, as before (Windows: Segoe UI, Tahoma, Arial; Linux: Noto Sans, DejaVu Sans, Liberation Sans), and the bundled subset where the system has none. ImGui's default font, which draws ASCII and Latin-1 only (not the German quotation marks), is left for a locale without a bundled font |

  A subset holds the characters of its locale and what a line of the interface needs next to them (ASCII, Latin-1, the general punctuation, a few symbols; the kana and the CJK punctuation for Japanese; the fullwidth forms for Simplified Chinese) and nothing else: an ideograph that a file name uses and the translations do not is drawn as `?`. `SPOOFIQ_CJK_FONT_PATH=<cjk font>` loads the script blocks of a CJK language from that file instead, every ideograph of it; `SPOOFIQ_FONT_PATH=<latin font>` the Latin part, in every language. A file that is missing or is no font is ignored. `tests/font_manager_tests.cpp` builds the atlas of every language from the bundled fonts, without an opt-in and without a system font, and fails on a code point of a translation its font lacks or that rasterizes blank: that is the signal to run `tools/subset_fonts.py`, which cuts the subsets again from the official release (its SHA-256 is pinned in the script) and writes the `.ranges` files next to them. In CI the Linux baseline job runs the font tests in containers that hold no font at all and opens the window in every language in a container without a CJK font (only the DejaVu that fontconfig brings along, with which English and German are drawn; first frames in the artifact `gui-first-frame`). The translations have still not been looked at on a real display, and nothing of this was run on Windows (I18N-4)
- Locale overrides: `SPOOFIQ_LOCALE_DIR=<dir>` loads every `<code>.json` of that directory over the embedded ones, in any build; debug builds also read `./locales` from the working directory, so a translation can be edited without a rebuild. Release builds do not read the working directory
- Font files of your own (opt-in): `SPOOFIQ_FONT_PATH=<latin font> SPOOFIQ_CJK_FONT_PATH=<cjk font> ./build/gcc-15-debug/tests/spoofiq_tests "[fonts-real]"` builds every language through the two files and fails on a missing glyph; the mandatory font tests above need neither

---

## Settings

Settings are stored in `config.json`, created on first start with the defaults and four built-in presets:
- **Linux**: `~/.spoofiq/config.json` (`$HOME/.spoofiq/config.json`; `XDG_CONFIG_HOME` is not consulted yet)
- **Windows**: `%APPDATA%\spoofiq\config.json` (or `%USERPROFILE%\AppData\Roaming\spoofiq\config.json` when `APPDATA` is unset)

A field of the wrong type, or invalid JSON, does not crash the application: the default is used for that field, the GUI logs a warning and starts, and the CLI reports the problems and exits 1. Keys of the removed GPS and timestamp options in an older file are ignored.

**AppSettings structure** (every key the file holds, with its default; the four built-in presets are `iphone_16_pro_max`, `iphone_15_pro`, `iphone_14_pro` and `iphone_13_pro`):
```json
{
  "last_input_directory": ".",
  "export_to_subfolder": false,
  "subfolder_name": "spoofiq_output",
  "skip_existing_files": false,
  "auto_detect_index": true,
  "manual_start_index": 1,
  "selected_preset_id": "iphone_16_pro_max",
  "theme": "Dark",
  "accent_color": [0.22, 0.74, 0.97],
  "ui_scale": 1.0,
  "language": "en",
  "metadata_variation": {
    "randomize_gps": false,
    "gps_radius_meters": 50,
    "base_datetime": "",
    "shift_timestamp": false,
    "shift_seconds": 60,
    "jitter_seconds": 0,
    "seed": 0
  },
  "presets": [
    {
      "id": "iphone_16_pro_max",
      "name": "iPhone 16 Pro Max",
      "make": "Apple",
      "model": "iPhone 16 Pro Max",
      "software": "iOS 18.1",
      "lens_model": "iPhone 16 Pro Max back triple camera 6.77mm f/1.78",
      "focal_length": 6.77,
      "focal_length_35mm": 24.0,
      "f_number": 1.78,
      "iso": 50,
      "base_latitude": 37.3349,
      "base_longitude": -122.009
    }
  ]
}
```

`export_to_subfolder`, `subfolder_name`, `skip_existing_files`, `auto_detect_index` and `manual_start_index` are the options of the Batch Spoofer tab; `selected_preset_id` is the preset selected there; the fields of a preset are what the tab **Presets & Devices** edits.

**Metadata variation settings** (`metadata_variation`, the same block of the Batch Spoofer tab; see [Metadata variation](#metadata-variation)):

- `randomize_gps` (default `false`): each file gets a random position inside `gps_radius_meters` of the preset's
- `gps_radius_meters` (default 50): 0 to 5000; the value the slider starts at once the switch is on
- `base_datetime` (default `""`): a local time such as `2024-09-30T14:23:45`; empty means the moment the batch started
- `shift_timestamp` (default `false`) with `shift_seconds` (default 60, the slider's start): −86400 to 86400, and not 0 while the shift is on
- `jitter_seconds` (default 0): each file is moved by a random −N..+N seconds, 0 to 3600; 0 is off
- `seed` (default 0): the seed of both random parts; 0 takes a new one per batch, and the Console tab says which

Everything off is the default, and a `config.json` of v1.1.0 (which has no `metadata_variation`) loads unchanged. A field of the wrong type keeps its default and is reported in place; a number outside its range is brought back into it. The keys of the v1.0.0 options (`randomize_gps`, `gps_radius_meters`, `custom_datetime`, `shift_seconds` at the top level of an old file) are still ignored, so no old file turns the feature on by itself.

**Appearance settings**:
- `theme`: "Dark", "Light", or "Midnight"
- `accent_color`: RGB array [0.0–1.0] for button/header tints
- `ui_scale`: 0.8-1.5 for DPI-friendly scaling
- `language`: one of `en`, `ru`, `de`, `zh-CN`, `ja`, `ko`. An alias such as `zh-cn` or `ja_jp` is brought into that spelling when the file is read; a value that is none of these (or a value that is not a string) starts as `en`

These four are applied when the application starts, not only after a change in the **Appearance** tab. A `theme` that is none of the three starts as "Dark", and a `ui_scale` outside 0.8–1.5 in the file is brought back into that range, so that a typo there cannot make the text unreadable.

---

## Supported Formats

**Input:**
- Images: `.jpg`, `.jpeg`, `.png`, `.bmp` (case-insensitive, directly inside the folder — subfolders are not read)
- Not supported: `.tif`, `.tiff` (the decoder has no TIFF support; such files are not processed — the CLI warns and lists them, the GUI counts them as not processed)
- Video: `.mp4`, `.mov` — not supported either: `VideoProcessor` is a stub that nothing calls yet ([todo/post-1.0.md](todo/post-1.0.md) → F-5)

**Output:**
- Images: `.jpg` (baseline JPEG with EXIF)
- Video: none yet

What happens to an image on the way:

- **Orientation**: the EXIF Orientation (1–8) of a JPEG source is applied to the pixels, so the output is upright and carries Orientation 1. PNG and BMP have no orientation tag.
- **ICC profile**: kept when the source is an RGB JPEG with an embedded profile; nothing is added for sources without one.
- **Quality**: every image is re-encoded as JPEG at quality 95 (full chroma resolution), so the file size differs from the source. The quality is a parameter of the image pipeline, 95 by default.
- **Metadata**: everything else in the source is replaced by the EXIF block of the preset (camera, times, exposure, lens, GPS). The position is the preset's and the time the moment of processing, the same for every file, unless the batch varies them ([Metadata variation](#metadata-variation)): then the GPS coordinates and the three time tags are the file's own

The EXIF block is written by spoofiq itself and checked by the project's tests (`tests/metadata_io_tests.cpp`); it has not been checked with exiftool yet ([todo/code-quality.md](todo/code-quality.md) → CODE-9).

---

## Known limitations

- **The GUI has not been used by hand on a real desktop** (QA pending): CI builds it, and since the ubuntu-22.04 baseline it also opens its window headlessly (Xvfb, Mesa's software renderer, on Ubuntu 22.04 and 24.04; first frames in the workflow artifact `gui-first-frame`), but the START/CANCEL buttons, the progress bar, closing the window during a batch, the console tab and the saved appearance at startup are covered by tests at the API level only; nobody has clicked through them yet (QA-1, QA-3 in [todo/testing-qa.md](todo/testing-qa.md))
- **Nothing was run on Windows by hand**: the MSVC build and the tests pass in CI, but `spoofiq_app.exe --cli`, `--help` and `--version` printing to the console that started them is untested (QA-2 in [todo/testing-qa.md](todo/testing-qa.md))
- **The Windows executable is not code-signed** (no certificate yet): signing is opt-in at build time (`-DSPOOFIQ_CODE_SIGNING=ON`), and the release archive ships it unsigned ([todo/ci-release.md](todo/ci-release.md) → REL-2)
- **The Linux release binaries need glibc 2.35**: they are built on an Ubuntu 22.04 baseline with libstdc++ and libgcc linked in, so they start where glibc is 2.35 or newer — Ubuntu 22.04 and 24.04 (tried in CI, in containers, with only the runtime packages), Debian 12, Fedora 37 and newer and RHEL 10 (by their glibc version; not tried) — and not on RHEL 9, Amazon Linux 2023 or Alpine (glibc 2.34, 2.34, none). They also need the runtime packages of the GUI (`libopengl0 libglx0 libgl1 libglu1-mesa libx11-6 libxrandr2 libxinerama1 libxcursor1 libxi6`), which the archive's `README-INSTALL.txt` names ([todo/ci-release.md](todo/ci-release.md) → REL-8)
- **The translations have not been seen on a real display** (I18N-4): the interface is translated into six languages and CI opens its window in each of them under Xvfb on Ubuntu 22.04 and 24.04 (first frames in the workflow artifact `gui-first-frame`), but nobody has clicked through a language switch yet. The glyphs come from font subsets the executable carries (I18N-6, done in PR #17): CI shows Japanese, Korean, Simplified Chinese and Russian rendered in a container without a CJK font, but nobody has seen it on a screen, and a character outside the subsets (an ideograph of a file name) is `?` unless `SPOOFIQ_CJK_FONT_PATH` points at a fuller font
- **Video processing is a stub**, and `spoofiq_overlay` is an empty scaffold; both are planned ([todo/code-quality.md](todo/code-quality.md) → CODE-4)
- **The folder dialog and drag-and-drop have never been used by hand**: the Browse button, the drop and the dropped-files row are covered by tests that script the dialog and feed the drop in through the same functions ([todo/testing-qa.md](todo/testing-qa.md) → QA-1). CI has no dialog program in its containers, which shows only that asking for one is harmless. The dialog blocks the window while it is open, and drag-and-drop goes through GLFW's X11 backend: in a Wayland session it depends on the compositor's XWayland bridge
- **Tests are not built** by the `*-release` presets (TEST-7); they are in `msvc-debug`
- **Coverage is published nowhere**: it is measured on every PR and push and fails under 80 % of the lines, but there is no badge and no Pages report (DOC-6 in [todo/docs.md](todo/docs.md))

---

## Roadmap

The plan is a prioritized backlog in [`todo/`](todo/README.md). v1.1.0 ships the P0 fixes, CI, the release pipeline and the localization; after that ([todo/post-1.0.md](todo/post-1.0.md)):

- **v1.2.0**: real-time progress events pushed to the UI (F-3); GPS randomization and timestamp shifting are done (#23), and so are the file browser with native OS dialogs and drag-and-drop input (#22)
- **v1.3.0**: Video processing (QuickTime atoms)
- **v1.4.0+**: Bulk preset import/export, multi-threaded batch processing, overlay/WebRTC streaming mode
- **Maybe**: more input and output formats (TIFF, HEIC), macOS support

---

## License

MIT License - see [LICENSE](LICENSE) for details.

---

## Dependencies

**ai-warevo** provides core libraries (all pinned in `CMakeLists.txt`):
- **aw_tpl** v4.2.8: Task scheduling and async/await (C++23) — fetched via FetchContent
- **aw_tobus** v0.5.8: Event bus for real-time logging and inter-module communication — fetched via FetchContent
- **aw_cmake_modules** v0.6.10: CMake build helpers — from a local `../template_cpp/cmake` checkout when present, otherwise fetched via FetchContent from [ai-warevo/template_cpp](https://github.com/ai-warevo/template_cpp)

**Credits**

- **ImGui**: [ocornut/imgui](https://github.com/ocornut/imgui)
- **stb**: [nothings/stb](https://github.com/nothings/stb)
- **nlohmann/json**: [nlohmann/json](https://github.com/nlohmann/json)
- **spdlog**: [gabime/spdlog](https://github.com/gabime/spdlog)
- **tinyfiledialogs**: [tinyfiledialogs on SourceForge](https://sourceforge.net/projects/tinyfiledialogs) (v3.22.2, the folder dialog behind **Browse...**; fetched at build time from its git repository there, pinned to commit `5a93c09`)
- **ai-warevo**: Task scheduling (aw_tpl), event bus (aw_tobus), CMake modules (template_cpp)
