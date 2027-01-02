# spoofiq Architecture

How the code is put together. Everything described here exists on `main`; what is only planned is marked **planned** and tracked in [`todo/`](../todo/README.md). The user-facing behaviour (CLI options, formats, settings file) is documented in the [README](../README.md).

## Targets and Module Structure

```
spoofiq_app (executable)                          src/main.cpp
    │       GLFW/OpenGL host of the GUI, entry point of --help / --version / --cli
    │
    ├── spoofiq_ui (static library, aw::spoofiq::ui)
    │       src/ui/ui.cpp, src/ui/error_dialog.cpp, src/ui/font_manager.cpp,
    │       src/ui/dropped_input.cpp, src/ui/folder_picker.cpp
    │       src/ui/panels/{batch_spoofer,presets,console,appearance}_panel.cpp
    │       include/aw/spoofiq/ui/app_context.hpp, labels.hpp, widgets.hpp (header-only),
    │       include/aw/spoofiq/ui/dropped_input.hpp, folder_picker.hpp
    │
    └── spoofiq_core (static library, aw::spoofiq::core — an aggregate with no sources of its own)
            built from these OBJECT libraries (CMakeLists.txt lists them with their links):
            ├── spoofiq_core_types                  src/core/types.cpp
            │       include/aw/spoofiq/core/types.hpp (PanelId, IPanel, PanelRegistry, OverlayCanvas)
            │       include/aw/spoofiq/core/metadata.hpp (ExifData, VideoMetadata)
            │       include/aw/spoofiq/core/events.hpp (the events)
            ├── spoofiq_core_i18n                   src/core/i18n.cpp, generated/embedded_locales.cpp
            │       include/aw/spoofiq/core/i18n.hpp; locales/*.json embedded by cmake/embed_locales.cmake
            ├── spoofiq_core_io_metadata            src/io/metadata_io.cpp
            ├── spoofiq_core_io_image               src/io/image_io.cpp
            ├── spoofiq_core_proc_image             src/proc/image_processor.cpp
            ├── spoofiq_core_proc_video             src/proc/video_processor.cpp   (stub, planned)
            ├── spoofiq_core_batch_orchestrator     src/proc/batch_orchestrator.cpp
            ├── spoofiq_core_async_batch_processor  src/proc/async_batch_processor.cpp
            ├── spoofiq_core_task_executor          src/proc/task_executor.cpp
            ├── spoofiq_core_config                 src/config/config_manager.cpp
            ├── spoofiq_core_cli                    src/cli/cli_parser.cpp, src/cli/cli_runner.cpp
            ├── spoofiq_core_logging                src/logging/logger.cpp
            ├── spoofiq_core_event_bus              src/event_bus/event_bus_manager.cpp
            │       include/aw/spoofiq/event_bus/batch_event_inbox.hpp (header-only)
            └── spoofiq_core_state                  src/core/overlay_canvas.cpp   (only tests use it)

spoofiq_overlay (shared library, aw::spoofiq::overlay)   src/overlay/   (empty scaffold, planned)
spoofiq_tests (executable, Catch2)                       tests/         (SPOOFIQ_BUILD_TESTS)
```

Public headers live under `include/aw/spoofiq/<module>/`. `spoofiq_overlay` and `spoofiq_app` are optional: `SPOOFIQ_BUILD_OVERLAY` and `SPOOFIQ_BUILD_APP`, both ON by default.

## Dependency Graph

```
spoofiq_app ─────────────► glfw, OpenGL::GL
    │
    ▼
spoofiq_ui ──────────────► imgui, tinyfiledialogs
    │
    ▼
spoofiq_core ────────────► aw::tpl, aw::tobus, Threads, stb
    │
    ├── cli ──────────────► config, batch_orchestrator, logging, nlohmann/json
    ├── async_batch_processor ──► batch_orchestrator, logging, aw::tpl, aw::tobus
    ├── task_executor ────► logging, aw::tpl
    ├── batch_orchestrator ──► proc_image, proc_video, logging, config
    ├── proc_image ───────► io_image, io_metadata, logging
    ├── io_image ─────────► io_metadata, stb
    ├── io_metadata ──────► core_types
    ├── event_bus ────────► aw::tobus, core_types
    ├── config ───────────► nlohmann/json, core_types
    ├── logging ──────────► spdlog, imgui (linked but not used, CODE-6), core_types
    └── proc_video, state ─► core_types

Third-party (all FetchContent, pinned in CMakeLists.txt): aw_tpl v4.2.8, aw_tobus v0.5.8,
imgui v1.91.8-docking, GLFW 3.4 (X11 only on Linux), nlohmann/json v3.11.3, spdlog v1.17.0,
stb @ 2186693, tinyfiledialogs v3.22.2 @ 5a93c09 (the git repository on SourceForge, which
has no tags), Catch2 v3.6.0; CMake helpers aw_cmake_modules v0.6.10.
```

## Module Responsibilities

### Core types (`spoofiq_core_types`)
- `PanelId`, `IPanel`, `PanelRegistry`: the small interface every panel implements
- `ExifData`: everything the EXIF writer puts into an image; `VideoMetadata` for the planned video pipeline
- `include/aw/spoofiq/core/events.hpp`: `ProgressEvent`, `FileFinishedEvent`, `BatchCompletedEvent`, `BatchCancelledEvent` (all with `batch_id` and `sequence`) and `ThemeChangeEvent`
- No external dependencies

### I/O metadata (`spoofiq_core_io_metadata`) — `MetadataIO`
- Writer: `build_exif_blob()` builds a complete little-endian TIFF block (IFD0, Exif IFD, GPS IFD) with every offset inside the segment; `inject_exif_into_jpeg()` and `inject_icc_profile()` place APP1/APP2 segments behind a leading JFIF APP0 and replace what they describe
- Reader: `read_jpeg_metadata()` returns the EXIF Orientation and the ICC profile of a JPEG; malformed input reads as "nothing there"
- No external EXIF library

### I/O image (`spoofiq_core_io_image`) — `ImageIO`
- `load()`: stb_image decode, always to RGB; a JPEG source also yields its orientation and ICC profile
- `Image::apply_exif_orientation()`: turns the pixels upright for all eight EXIF values
- `encode_jpeg()` (default quality 95), `save_jpeg()`, `save_png()`
- `write_file_atomically()`: unique temporary file next to the target, checked write/flush/close, rename; also used for the JSON report

### Image processing (`spoofiq_core_proc_image`) — `ImageProcessor`
- `process()`: load → apply orientation → encode → inject EXIF (Orientation 1, pixel size) → inject ICC → atomic write. One image in, one JPEG out

### Batch orchestration (`spoofiq_core_batch_orchestrator`) — `BatchOrchestrator`
- The numbering and overwrite policy (`Options`: start index, `skip_existing`): never overwrite an existing `IMG_XXXX.jpg`, a failed input takes no index
- `collect_image_files()`: supported files of a folder, sorted; `find_next_index()`; `process_one()`; the synchronous `process_batch()`
- Logs every file; `process_one()` is `noexcept`, odd input is reported as an error

### Async batch (`spoofiq_core_async_batch_processor`) — `AsyncBatchProcessor`
- `process_batch_async(BatchRequest, event_bus)`: the batch coroutine. Owns its request by value, runs one file per pool task and publishes the batch events

### Task executor (`spoofiq_core_task_executor`) — `TaskExecutor`
- `spawn()` on aw::tpl's global thread pool with tracking; `shutdown(timeout)` raises a stop token and waits; `stop_token()` is the second cancellation signal of a batch

### Video (`spoofiq_core_proc_video`) — `VideoProcessor`
- **Planned.** A stub that returns an error; nothing calls it

### Config (`spoofiq_core_config`) — `ConfigManager`
- `AppSettings` and `DevicePreset` as JSON (nlohmann/json); `load()` never throws and reports what was wrong with the file; `save()` writes through a temporary file
- Location: `~/.spoofiq/config.json` (Linux), `%APPDATA%\spoofiq\config.json` (Windows)
- `AppSettings::language` is kept in the canonical spelling of `I18n` (it links `spoofiq_core_i18n`); anything the interface cannot show is saved as `en`

### Localization (`spoofiq_core_i18n`) — `I18n`
- Key-based lookup with a fallback to English per key and to the key itself (`core::tr()`, `core::tr_format()`); thread-safe (a `std::shared_mutex`), no dependency on the UI
- The six locales of `locales/*.json` are embedded at build time as ASCII-escaped string literals; `SPOOFIQ_LOCALE_DIR` replaces them, debug builds also read `./locales`
- `set_language()` is called by `FontManager` only, together with the font atlas

### CLI (`spoofiq_core_cli`)
- `cli_parser`: the option table, `parse_cli_args()`, usage/help/version text
- `cli_runner`: `run_cli_main()` (console log on, parse, load config, run) and `run_cli()` (the synchronous batch through `BatchOrchestrator`, the JSON report, the exit code)

### Logging (`spoofiq_core_logging`) — `Logger`
- One spdlog logger with two sinks: `ImGuiConsoleSink` (last 1000 lines for the Console tab, guarded by the sink's mutex) and `ConsoleLogSink` (stdout for info, stderr for warnings and errors; off unless the CLI turns it on)

### Event bus (`spoofiq_core_event_bus`) — `EventBusManager`, `BatchEventInbox`
- `EventBusManager::get()`: the aw::tobus singleton
- `BatchEventSubscription` subscribes an inbox to the four batch events and keeps the subscriptions alive; `BatchEventInbox::drain()` hands the pending events back in publication order

### State (`spoofiq_core_state`)
- `OverlayCanvas`: drawing command storage. Only tests use it today (**planned**: the overlay)

### UI (`spoofiq_ui`)
- `UiRoot`: the fullscreen window with the tab bar (Batch Spoofer, Presets & Devices, Appearance, Console); pumps the console panel every frame, gives what was dropped onto the window to the batch panel at the start of the frame and renders the error dialog
- `AppContext`: the one `AppSettings` object every panel shares
- Panels: `BatchSpooferPanel` (starts batches, drains its inbox, progress, cancel), `PresetsPanel`, `ConsolePanel`, `AppearancePanel` (theme, accent color, UI scale and the language selector)
- The input of the batch panel: the folder field (typed, chosen with the **Browse...** button or dropped as a folder) or dropped image files, which are exactly the next batch until they are cleared or a folder is chosen. `dropped_input.hpp` sorts the paths of a drop without a window (`classify_dropped_paths()`); `folder_picker.hpp` is the folder dialog behind the button as an interface (`FolderPicker`), so that a test scripts one; the one of the application is tinyfiledialogs, which on Linux runs a dialog program of the desktop (zenity, kdialog, ...) and is asked first whether there is one
- Every string the panels show is a key looked up with `core::tr()`; the text lives in `locales/*.json`. `labels.hpp` (`stable_label()`) and `widgets.hpp` (`labeled_*`) keep the ImGui ID of a widget apart from its translated label
- `FontManager` (in `font_manager.cpp`): the font atlas for the active language, built from the font subsets the executable carries (`assets/fonts/`, embedded by `cmake/embed_fonts.cmake`; `SPOOFIQ_FONT_PATH` and `SPOOFIQ_CJK_FONT_PATH` replace a part with a file) and, for English and German, from a font of the system; a language chosen in a panel is requested, not applied, and the main loop applies it between two frames together with the translations

### Application (`spoofiq_app`) — `main.cpp`
- Windows only: attaches to the parent console when given arguments, so `--cli`, `--help` and `--version` can print
- Answers `--help`/`--version` (exit 0), hands `--cli` to `cli::run_cli_main()`
- Otherwise: GLFW 3.3 core window, ImGui (GLFW + OpenGL3 backends), `EventBusManager::init()`, `TaskExecutor::init()`, one `AppContext`, the font atlas of the saved language (`FontManager::initialize()`), the panel registry, `UiRoot`, the saved appearance, and the main loop
- Each frame starts with `FontManager::apply_pending()`: a requested language rebuilds the atlas and switches the translations, and `main.cpp` publishes `LanguageChangeEvent` when it did
- `glfwSetDropCallback`: the window takes what is dropped onto it. The callback runs on the UI thread, inside `glfwPollEvents()`, and only copies the paths into `UiRoot`, which hands them to the batch panel at the start of the next frame
- On exit, `TaskExecutor::shutdown(5 s)` before ImGui and GLFW are torn down

### Overlay (`spoofiq_overlay`)
- **Planned.** An empty shared-library scaffold (`src/overlay/`), built by default but without code

## Threading Model

```
UI thread (main)                                    aw::tpl global thread pool
  GLFW polling, ImGui, all panel state                batch coroutine: AsyncBatchProcessor::process_batch_async
  BatchSpooferPanel::start_batch_processing():          one Task::run(BatchOrchestrator::process_one) per file
    builds a BatchRequest by value, TaskExecutor::spawn()  (cancel flag / stop token checked between files)
                                                       Logger → console sink + in-memory sink
  render(), once per frame:
    BatchSpooferPanel::drain_events()   ◄────────────  tobus handler coroutines (own pool tasks):
    ConsolePanel::pump() (from UiRoot::render())         BatchEventSubscription → BatchEventInbox::push()
  exit: TaskExecutor::shutdown(5 s)    ────────────►  stop token raised → batch ends after its current file
```

- **ImGui is only touched on the UI thread.** The event bus runs every handler on a pool task, concurrently and unordered; the handlers do nothing but push into a `BatchEventInbox`, and the consumer drains it once per frame. Events carry `batch_id` and `sequence` so that a consumer can order them and ignore those of another batch.
- **A drop and the folder dialog stay on the UI thread.** GLFW's drop callback runs inside `glfwPollEvents()` but not always between two frames (on Windows the folder dialog keeps a nested message loop running in the middle of a frame), so it touches no panel: `UiRoot::render()` applies the drop first thing in the next frame. The dialog of the Browse button blocks the main loop until it closes; the window draws no frame meanwhile and a running batch is not affected
- **Cancellation** has two signals with the same effect, both honoured between files: the panel's cancel flag (CANCEL button) and `TaskExecutor::stop_token()` (raised by `shutdown()`, so closing the window ends a running batch after its current file).
- **Shutdown:** `shutdown(timeout)` returns `true` once all spawned tasks have finished, `false` on a timeout (the tasks keep running; `main()` prints a warning).
- **The CLI is synchronous:** it calls `BatchOrchestrator::process_batch()` on the main thread and uses neither the pool nor the event bus.
- **The font atlas is built on the UI thread only:** a panel requests a language (`FontManager::request_language()`, guarded by a mutex) and the main loop applies it between two frames (`apply_pending()`), which rebuilds the atlas and switches the translations together. `I18n` is guarded by a `std::shared_mutex`, so `core::tr()` is safe from any thread (nothing outside the UI calls it today)

## Data Flow

```
User clicks START BATCH PROCESSING
    ↓ (UI thread)
BatchSpooferPanel::start_batch_processing(): collect files, build BatchRequest, TaskExecutor::spawn()
    ↓ (pool)
AsyncBatchProcessor::process_batch_async():
    ProgressEvent before each file → Task::run(process_one) → FileFinishedEvent
    final ProgressEvent → BatchCompletedEvent, or BatchCancelledEvent when a stop signal was set
    ↓ (event bus, EventBusManager)
BatchEventSubscription handlers push into BatchEventInbox
    ↓ (UI thread, once per frame)
drain() → sorted by sequence, filtered by batch_id → apply() → progress bar, status line, console lines

One file: ImageIO::load → apply_exif_orientation → encode_jpeg → MetadataIO::build_exif_blob
          → inject_exif_into_jpeg → inject_icc_profile → write_file_atomically
```

## Build System

- **CMake** with FetchContent for every dependency, all pinned in `CMakeLists.txt`; the CMake helpers come from `ai-warevo/template_cpp` (aw_cmake_modules v0.6.10)
- **Incremental compilation**: one OBJECT library per module, aggregated into `spoofiq_core`
- **Embedded locales**: `cmake/embed_locales.cmake` turns every `locales/*.json` into `build/<preset>/generated/embedded_locales.cpp` (one `\xNN` per byte, 128 bytes a string literal), a source of `spoofiq_core_i18n` that is regenerated when a locale file changes
- **Character set**: on MSVC the targets named `spoofiq_*` compile with `/utf-8` (the sources are UTF-8; the third-party code keeps its flags)
- **Presets** (`CMakePresets.json`): `gcc-15-debug`, `gcc-15-release`, `clang-22-libcxx-debug`, `clang-22-libcxx-release`, `clang-22-libstdcxx-debug`, `clang-22-libstdcxx-release`, `msvc-debug`, `msvc-release` — the names of the org's CI matrix — plus the generic `dev`, `debug` and `release`; the build directory is `build/<preset>`. `gcc-15-coverage`, `gcc-15-asan` and `gcc-15-tsan` derive from `gcc-15-debug`. Tests are built only where `SPOOFIQ_BUILD_TESTS` is ON: the `*-debug` presets and the coverage and sanitizer presets, not the `*-release` presets
- **Platform support**: Linux (GCC 15 and Clang 22, with libstdc++ and with libc++) and Windows (MSVC). All eight presets build in CI with 0 warnings, warnings being errors ([run 51929500800](https://github.com/ai-warevo/spoofiq/actions/runs/51929500800) on `main`); the Windows executable has never been run by hand (README, "What is verified, and where"). macOS is not supported in 1.0.x

## Key Design Decisions

1. **C++23 strict mode**: Errors are reported with `std::expected`, not exceptions; `std::format`, `std::filesystem`. The config loader and the per-file batch path never throw
2. **Coroutines via aw::tpl**: The batch is one coroutine that awaits one pool task per file
3. **Event bus via aw::tobus**: Core code publishes plain event structs and has no dependency on the UI; panels only read them through an inbox on the UI thread
4. **FetchContent for all third-party code**: nothing is vendored; the OS only provides the window-system headers (OpenGL, X11)
5. **Modular libraries**: One object library per module, clear ownership, a single `spoofiq_core` aggregate for consumers
6. **Static linking**: Single binary distribution (no runtime .so dependencies)
