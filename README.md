# Spoofiq

**Professional image batch processor for iOS metadata spoofing**

Spoofiq is a C++23 native desktop application for batch-processing images and embedding authentic Apple iPhone EXIF metadata. Built with Dear ImGui for a responsive, fullscreen dockable interface.

**Current state**: v1.0.0 (2026-11-25) is shipped and taken as it is; v1.0.1 is in development. There are no release binaries yet for either version — build from source (see [Build](#build)).

**Platforms**: Windows and Linux. macOS is not supported in 1.0.x (no preset, no CI job, never run there).

**What is verified, and where** (state of 2026-12-26, `main`):

- ✅ Linux, GCC 15, without a window system (OpenGL and GLFW replaced by stand-ins on that machine): `spoofiq_core`, `spoofiq_ui`, `spoofiq_overlay` and the tests build with 0 warnings and `ctest --preset debug-gcc` passes (1 test executable: 85 test cases, 9041 assertions)
- 🚧 `spoofiq_app` (the GUI executable) needs OpenGL, X11 and a display and has not been built or run for the current code; the batch panel, progress bar, console tab and window close are covered by tests at the API level only
- 🚧 Clang: `debug-clang` does not build today — the pinned spdlog 1.14.1 does not compile with Clang 22 ([todo/code-quality.md](todo/code-quality.md) → CODE-7)
- 🚧 Windows MSVC: presets exist, nothing has been built or run on Windows for the current code
- ❌ CI: every workflow fails before any job starts, so there are no checks, badges or binaries until [todo/ci-release.md](todo/ci-release.md) → CI-1 is done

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
- **C++23 strict**: std::expected, std::format, std::filesystem (no exceptions)
- 85 passing test cases (Catch2 v3.6.0)

⏱️ **Planned (see [Roadmap](#roadmap)):**
- Video processing (MP4/MOV metadata injection)
- File browser with native OS dialogs
- GPS coordinate randomization
- Timestamp randomization and shifting

---

## UI Overview

**Four-tab fullscreen interface:**

1. **Batch Spoofer**: choose the input folder and a device preset, start the batch, follow per-file progress, cancel
2. **Presets & Devices**: manage camera/phone metadata profiles
3. **Appearance**: theme, accent color, UI scale
4. **Console**: real-time log viewer with filtering and search

Press **ESC** to quit. A batch that is running when the window is closed stops after the file it is writing. In debug builds, **F12** toggles the ImGui style editor.

---

## Build

**Requirements:**
- C++23 compiler — verified with GCC 15 on Linux (Clang: see [Known limitations](#known-limitations))
- CMake 3.25 or newer (`cmake_minimum_required` says 3.23, but the build uses keywords that need 3.25) — verified with 4.5
- Linux: OpenGL headers and the X11 development headers; GLFW itself is fetched and built by CMake

**Linux (GCC):**
```bash
# Install dependencies (Debian/Ubuntu)
sudo apt install libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev

# Configure (choose one preset)
cmake --preset debug-gcc                    # GCC Debug (with tests)
# or
cmake --preset release-gcc                  # GCC Release (optimized, no tests)

# Build
cmake --build build/Debug-gcc -j$(nproc)    # or build/Release-gcc
./build/Debug-gcc/spoofiq_app               # Run the app
```

GLFW is built with its X11 backend only on Linux. The `debug-clang` preset does not build at the moment, and the `*-clang-libcxx` and `clang18-libcxx` presets are known to be broken (see [Troubleshooting](#troubleshooting)).

**Windows (MSVC 2026+):**
```cmd
# Configure
cmake --preset debug-msvc                   # Requires Visual Studio 18 2026
# or
cmake --preset release-msvc

# Build
cmake --build build/Debug-msvc --config Debug
.\build\Debug-msvc\Debug\spoofiq_app.exe
```

Neither Windows preset has been built for the current code; both build no tests (`SPOOFIQ_BUILD_TESTS=OFF`).

**Tests (Linux):**
```bash
cmake --preset debug-gcc
cmake --build build/Debug-gcc
ctest --preset debug-gcc --output-on-failure
```

One `ctest` test (`spoofiq_tests`): 85 test cases, 9041 assertions (Catch2 v3.6.0). Tests are built when `SPOOFIQ_BUILD_TESTS` is ON, the default of a top-level build; the `release-*` presets and both MSVC presets turn them off. They cover configuration loading and saving, the EXIF writer, the image pipeline, the batch orchestrator, the async batch pipeline, the CLI (options, exit codes, the report, and what a run leaves behind in `--out-dir`) and the saved appearance (theme, accent color and UI scale applied to an ImGui context, which needs no window); of the UI, the panel registry and the shared settings object are tested as well, and nothing that needs a window.

---

## Architecture

- **Core modules** (`spoofiq_core`, built from small object libraries): `core` types, `io` (image and EXIF/ICC metadata, atomic writes), `proc` (image processor, batch orchestrator, async batch processor, task executor, video stub), `config`, `cli`, `logging`, `event_bus`
- **UI layer** (`spoofiq_ui`): ImGui panels (batch_spoofer, presets, console, appearance) around one shared settings object
- **Dependencies (FetchContent, pinned in `CMakeLists.txt`)**:
  - **UI**: imgui (v1.91.8-docking), GLFW (3.4)
  - **Config**: nlohmann/json (v3.11.3)
  - **Logging**: spdlog (v1.14.1)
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
   - Click **START BATCH PROCESSING** (the button shows how many files it found)
3. Output files: `IMG_0001.jpg`, `IMG_0002.jpg`, etc. — from the start index, by default the next free index after the highest `IMG_XXXX.jpg` in the output folder
4. Press **CANCEL** to stop after the current file
5. Check **Console** tab for detailed logs

The overwrite policy is the same as in CLI mode (see below).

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

An option with a value takes it as the next argument (`--start-index 100`) or after `=` (`--preset=iphone_16_pro_max`). An unknown option, a missing required option or an invalid value is an error (exit 1), as is a config file that cannot be read. The options `--randomize-gps`, `--gps-radius`, `--custom-datetime`, `--shift-timestamp` and `--shift-seconds` did nothing and were removed; passing one is an error that says so (they return with the feature in v1.1.0).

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
| `ctest`: `No tests were found!!!` | the `release-*` presets and both MSVC presets build no tests (`SPOOFIQ_BUILD_TESTS=OFF`) | use a `debug-gcc` build, or configure with `-DSPOOFIQ_BUILD_TESTS=ON` |
| Configure stops in a `*-clang-libcxx` preset (`clang++-18 ... was not found in the PATH`, or `The selected C++ toolchain lacks the C++23 standard library features`) | the libc++ presets are known to be broken; `clang18-libcxx` also needs a `clang++-18` binary | use `debug-gcc` until [todo/code-quality.md](todo/code-quality.md) → CODE-5 is done |
| `error: call to consteval function ... is not a constant expression` inside `_deps/spdlog-src` | `debug-clang` with a recent Clang: the pinned spdlog 1.14.1 does not compile | use `debug-gcc` until the pin is upgraded (CODE-7) |
| Home directory read-only | the settings cannot be saved to `~/.spoofiq/` | the app still runs on the defaults and says so in the log; start it with a writable `HOME`, e.g. `HOME=/tmp ./spoofiq_app` |

---

## Development

**Compiler warnings:**
- Every target of the project, the tests included, compiles with `-Wall -Wextra -Wpedantic`, and warnings are errors: `SPOOFIQ_WARNINGS_AS_ERRORS` is ON by default, adding `-Wshadow -Wconversion -Werror` (`/W4` with `/WX` on MSVC) to the object libraries behind `spoofiq_core`, `spoofiq_ui`, `spoofiq_app`, `spoofiq_overlay` and `spoofiq_tests`. `-DSPOOFIQ_WARNINGS_AS_ERRORS=OFF` is the opt-out. GCC 15 builds `spoofiq_core`, `spoofiq_ui`, `spoofiq_overlay` and the tests with 0 warnings in Debug, Release and RelWithDebInfo. A build tree configured before this keeps the `OFF` of its cache: pass `-DSPOOFIQ_WARNINGS_AS_ERRORS=ON` once or delete `build/`
- Windows MSVC validation pending

**Code style:**
- C++23 strict (std::expected, std::format, std::filesystem — no exceptions)
- Modular OBJECT libraries for incremental builds
- Event-driven via aw::tobus; async tasks via aw::tpl

**Dependencies:**
- All dependencies are pinned in `CMakeLists.txt`. After changing a pin, delete the `build/` directory once: an existing `build/<preset>/_deps` checkout is reused as-is and is not moved to the new revision
- `OPTIONS` passed to `aw_fetch_dependency()` must be one quoted `"VAR value"` string per entry; an unquoted pair is silently dropped

**Testing:**
- Catch2 v3.6.0 with 85 test cases / 9041 assertions, run as one `ctest` test
- Run via `ctest --preset debug-gcc` or `./build/Debug-gcc/tests/spoofiq_tests`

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
  "presets": [
    {
      "id": "iphone_16_pro_max",
      "name": "iPhone 16 Pro Max",
      "make": "Apple",
      "model": "iPhone 16 Pro Max",
      "software": "iOS 18.1",
      "lens_model": "Main: ƒ/1.78 mm; Ultra Wide: ƒ/2.2 mm; Telephoto: ƒ/2.8 mm",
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

**Appearance settings**:
- `theme`: "Dark", "Light", or "Midnight"
- `accent_color`: RGB array [0.0–1.0] for button/header tints
- `ui_scale`: 0.8–1.5 for DPI-friendly scaling

These three are applied when the application starts, not only after a change in the **Appearance** tab. A `theme` that is none of the three starts as "Dark", and a `ui_scale` outside 0.8–1.5 in the file is brought back into that range, so that a typo there cannot make the text unreadable.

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
- **Metadata**: everything else in the source is replaced by the EXIF block of the preset (camera, times, exposure, lens, GPS).

The EXIF block is written by spoofiq itself and checked by the project's tests (`tests/metadata_io_tests.cpp`); it has not been checked with exiftool yet ([todo/code-quality.md](todo/code-quality.md) → CODE-9).

---

## Known limitations

- **No CI yet**: every workflow fails before any job starts, so nothing is built, tested or released automatically and no tags are created ([todo/ci-release.md](todo/ci-release.md) → CI-1)
- **The GUI was not run for the current code**: the START/CANCEL buttons, the progress bar, closing the window during a batch and the console tab are covered by tests at the API level only (QA-1, QA-3 in [todo/testing-qa.md](todo/testing-qa.md))
- **Windows is unverified**: nothing has been built or run there; in particular `spoofiq_app.exe --cli`, `--help` and `--version` printing to the console that started them is untested (QA-2)
- **Clang does not build**: `debug-clang` fails inside the pinned spdlog 1.14.1, and the libc++ presets are broken (CODE-7, CODE-5)
- **Tests are not built** by the `release-*` presets or on Windows (TEST-7)
- **Video processing is a stub**, and `spoofiq_overlay` is an empty scaffold; both are planned (CODE-4)
- **No localization until v1.1.0**: the interface is English-only ([todo/i18n.md](todo/i18n.md))
- **The saved appearance at startup is tested without a window only**: the theme, accent color and UI scale of the config file are applied before the first frame, but that was not seen in a running GUI (CODE-24)

---

## Roadmap

The plan is a prioritized backlog in [`todo/`](todo/README.md). v1.0.1 is the next release (the P0 fixes, CI, the release pipeline and QA); after that ([todo/post-1.0.md](todo/post-1.0.md)):

- **v1.1.0**: Localization, GPS coordinate randomization, timestamp jitter and shifting
- **v1.2.0**: File browser with native OS dialogs, drag-and-drop input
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
- **ai-warevo**: Task scheduling (aw_tpl), event bus (aw_tobus), CMake modules (template_cpp)
