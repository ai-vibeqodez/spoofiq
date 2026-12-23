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

### Changed
- Planning moved to a prioritized backlog under `todo/` (v1.0.0 exit criteria, P0–P2 tasks, QA checklists)
- `aw_cmake_modules` fallback now fetches `ai-warevo/template_cpp` (pinned to `v0.6.10`) instead of the non-existent `adembudak/template_cpp`, so a fresh clone configures without a sibling `../template_cpp` checkout; a local checkout is still preferred when present
- Pinned the FetchContent dependencies that still tracked moving branches: `aw_tpl` → `v4.2.8` and `aw_tobus` → `v0.5.8` (the newest releases still consumable through FetchContent), `stb` → commit `2186693` (upstream has no tags). Delete `build/` once after pulling: `aw_fetch_dependency()` reuses an existing `build/<preset>/_deps/*-src` checkout without updating it

### Removed
- Outdated plan files: `PHASE_1_STATUS.md`, `PHASE_2_PLAN.md`, `PHASE_3_QA.md`, `RELEASE_PLAN.md`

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
