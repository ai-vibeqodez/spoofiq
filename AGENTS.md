# AGENTS.md

Rules for working with spoofiq to prevent common mistakes.

## Before making changes

- **NO PUSH without explicit permission.** Only commit locally and ask before pushing.
- **NO TAG CREATION.** CI creates all tags. Never create tags manually.
- **Ask before changing workflows.** Release workflow is fragile; discuss changes first.

## Git workflow

- Commit locally with clear messages (Conventional Commits: `feat:`, `fix:`, `docs:`, etc.)
- Stage only relevant files: `git add <file>` (never `git add .`)
- Do NOT push to `origin` (ai-warevo). Push to fork or ask first.
- Create tags only when CI instructs, never manually.

## CMake and builds

- **Always test locally** before claiming it works, and say what you ran where. A machine without GL/X11 can only build the headless targets (`spoofiq_core spoofiq_ui spoofiq_overlay spoofiq_tests`); `spoofiq_app` needs them.
  - Linux: `cmake --preset debug-gcc && cmake --build build/Debug-gcc && ctest --preset debug-gcc` — the preset that works today. `debug-clang` fails inside the fetched spdlog (CODE-7) and the `*-clang-libcxx` and `clang18-libcxx` presets are broken (CODE-5): do not use them until those tasks are closed.
  - Windows: `cmake --preset release-msvc && cmake --build build/Release-msvc --config Release`. Preset names are lower-case (the build directory is not). Not verified for the current code — say so.
- **Release builds skip tests:** `-DSPOOFIQ_BUILD_TESTS=OFF` to speed up builds
- **FetchContent for dependencies.** Never vendored code. CMake modules from template_cpp via FetchContent.
- **`OPTIONS` of `aw_fetch_dependency()` are quoted `"VAR value"` strings,** one per list element. An unquoted pair such as `GLFW_BUILD_WAYLAND OFF` is two elements and is silently dropped.
- **After changing a dependency pin, delete `build/<preset>/` once.** The helper reuses an existing `_deps/*-src` checkout without updating it to the new revision.
- **`set(... CACHE BOOL ...)` cannot change an option that `aw_project_setup()` already declared, and `option()` leaves alone a cache entry that already exists.** To give a project option a default other than the module's, declare it *before* `aw_project_setup()`: `SPOOFIQ_WARNINGS_AS_ERRORS` is declared that way and is ON by default; `-DSPOOFIQ_WARNINGS_AS_ERRORS=OFF` is the opt-out, and a build tree configured before this keeps the `OFF` in its cache (pass `-D...=ON` once or delete it). While it is ON every target named `spoofiq_*` and `spoofiq_tests` compiles with `-Wshadow -Wconversion -Werror` (`/W4 /WX` on MSVC), so one warning fails the build: fix the warning (explicit casts, correct types), never drop a flag.
- **Use correct cmake-build action parameters:** `source_dir`, `build_dir`, `build_type`, `config`, `extra_args`, `parallel`, `install` (no `build_preset`).

## Windows compatibility

- Replace `popen`/`pclose` with `_popen`/`_pclose` using platform macros
- Replace `getenv` with safe `_dupenv_s` on Windows (as `src/config/config_manager.cpp` does)
- Config file location: `$HOME/.spoofiq/` on Unix, `%APPDATA%\spoofiq\` (then `%USERPROFILE%\AppData\Roaming\`) on Windows
- Test both platforms before merging (CI will catch it, but test locally first). CI does not run yet (CI-1), so state plainly what was not run on Windows.
- The window is a GLFW window on both platforms; Windows-only code (icon, DWM title bar) goes through `glfwGetWin32Window()` under `#ifdef _WIN32` (`src/main.cpp`)
- The ImGui backends are the same on both platforms (GLFW + OpenGL3, `src/main.cpp`)

## Release workflow

- **CHANGELOG.md is the source of truth.** Release Notes come from it.
- **Update CHANGELOG under `## [Unreleased]`** for each change:
  - `### Added` — new features
  - `### Changed` — refactoring, build system changes
  - `### Fixed` — bug fixes
  - `### Removed` — deleted options, flags, files
  - One line per change, written for users; work that is only planned belongs in `todo/`, not in the CHANGELOG.
- **When releasing:**
  1. Update CHANGELOG: rename `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD`
  2. Commit: `git commit -m "docs: update CHANGELOG for vX.Y.Z"`
  3. Wait for CI or ask — CI creates the tag and builds binaries
- **CI cannot create tags or binaries yet:** every workflow fails before any job starts until `todo/ci-release.md` → CI-1 is done, and `release.yml` only runs after a `v*` tag exists (REL-1). Do not work around this by pushing a tag.
- **Release Notes generation:**
  - `what-included` and `quick-start` defaults are overridden to empty strings (no boilerplate)
  - Only CHANGELOG content appears in GitHub Release

## Common mistakes to avoid

1. **Pushing without permission** — Ask first
2. **Creating tags manually** — CI does this
3. **Testing only on one platform** — Test Linux + Windows
4. **Forgetting to update CHANGELOG** — It's required for releases
5. **Using `build_preset` in cmake-build action** — Use `build_type` and `config` instead
6. **Copying boilerplate from ai-warevo/.github examples** — Customize for spoofiq (remove defaults)
7. **Assembling test artifacts in release** — Use `-DSPOOFIQ_BUILD_TESTS=OFF`
8. **Platform-specific code** — Use `#ifdef _WIN32` / `#else` guards (as `src/io/image_io.cpp` and `src/config/config_manager.cpp` do); there is no `__POSIX__` macro

## File locations and responsibilities

- `CMakeLists.txt` — Root CMake config: the aw_cmake_modules fetch, every dependency pin and the OBJECT library list
- `CMakePresets.json` — Build presets (copied from templates/_common/files/, same across all projects)
- `.github/workflows/release.yml` — Build binaries + publish release (customize `what-included`/`quick-start`)
- `CHANGELOG.md` — Release notes source (required format: `## [X.Y.Z] - YYYY-MM-DD`)
- `AGENTS.md` — This file (project-specific rules)
- `README.md`, `docs/ARCHITECTURE.md` — must match the code (see Documentation)
- `todo/` — The backlog: v1.0.1 exit criteria, one task per line, ticked with the PR number when done
- `include/aw/spoofiq/<module>/` and `src/<module>/` — one directory per module: `core`, `io`, `proc`, `config`, `cli`, `logging`, `event_bus`, `ui` (with `ui/panels/`) and `overlay` (`overlay_common.cpp`, `overlay_posix.cpp`, `overlay_win32.cpp`)
- `src/main.cpp` — Entry point: CLI dispatch and GUI initialization
- `tests/` — Catch2 sources; a new test file is added to `tests/CMakeLists.txt`

## Testing

```bash
# Configure, build and test (Linux)
cmake --preset debug-gcc
cmake --build build/Debug-gcc
ctest --preset debug-gcc --output-on-failure

# The same tests, with the assertion count
./build/Debug-gcc/tests/spoofiq_tests
```

Tests are built when `SPOOFIQ_BUILD_TESTS` is ON (the debug presets) and need no window. They cover:
- Configuration: `AppSettings`/`DevicePreset` JSON, loading (a malformed file never throws), atomic saving, the shared `AppContext`
- The EXIF writer and the JPEG metadata reader (`tests/metadata_io_tests.cpp`), checked with a test-only TIFF parser
- The image pipeline (`tests/image_processor_tests.cpp`): JPEG/PNG/BMP conversion, all eight orientations, ICC carry-over, quality, failed and interrupted writes
- The batch orchestrator (`tests/batch_orchestrator_tests.cpp`): numbering and overwrite policy, sorted order, corrupt input, cancellation, TIFF
- The async pipeline (`tests/batch_pipeline_tests.cpp`): the batch as the panel drives it, executor shutdown, event inbox, log sink
- The CLI (`tests/cli_tests.cpp`): every option, exit codes, the report, a malformed config, odd paths, what a run leaves behind in `--out-dir`
- Panels: only the `PanelRegistry` (`tests/panel_registry_tests.cpp`)
- The saved appearance (`tests/appearance_tests.cpp`): theme, accent color and UI scale applied to an ImGui context, which needs no window

GUI behaviour (buttons, progress bar, closing the window during a batch, the look of the first frame) is not covered by tests: run it by hand before calling it working.

## Cross-platform gotchas

- **POSIX vs Windows paths:** Use `std::filesystem::path` (platform-agnostic)
- **Environment variables:** Always use the safe wrapper or platform macros
- **File names in messages:** `path.string()` is the ANSI code page on Windows and throws for names it cannot represent; use `BatchOrchestrator::display_path()` / `file_name()`
- **Overlay:** `spoofiq_overlay` is an empty scaffold; there is no overlay implementation yet (CODE-4)
- **Window and rendering:** GLFW 3.3 core profile with the ImGui GLFW and OpenGL3 backends on both platforms

## GUI-specific considerations

- **ImGui theme consistency** — Theme should work across platforms
- **Input handling** — Coordinate systems must be normalized across platforms
- **Font rendering** — The interface uses ImGui's default font; localization and font loading are v1.1.0

## C++ Header Guards
- Headers use standard C++ include guards (`#ifndef <GUARD>` / `#define <GUARD>` / `#endif // <GUARD>`) with unique `UPPER_SNAKE_CASE` macro names derived from the project and relative file path (e.g., `PROJECT_MODULE_FILE_HPP`).

## C++ Comments

- **Explain why, not what:** Delete redundant comments that narrate code (e.g., `// increment i`, section markers). Assume reader knows C++.
- **Keep valuable comments:** Explain intent, business logic, non-obvious edge cases, workarounds, or architectural constraints.
- **Use block comments for multi-line:** Prefer `/* */` or `/** */` (Doxygen) over stacked `//` lines. Use `//` only for ultra-short inline notes and tool directives (`// NOLINT`).

## Documentation

- Update README.md if behavior changes
- Keep this file (AGENTS.md) up-to-date with new rules
- Link to code examples when rules are complex
- Document platform-specific behavior in relevant modules
- **Write only what was verified, and say where.** README, `docs/ARCHITECTURE.md` and the CHANGELOG describe the `main` build: something nobody ran (Windows, the GUI, CI) is written as "not verified", not as fact. What cannot be made true without a code change becomes a task in `todo/`

## Async Architecture: aw::tobus and aw::tpl

**Use aw::tobus (event bus) for UI ↔ Core communication instead of direct coupling.**

- **Never pass window handles, callbacks, or UI state to core/business logic.** This creates tight coupling and makes code hard to test.
- **Define events in `include/aw/spoofiq/core/events.hpp`.** UI changes (theme, settings) and core updates (progress, completion) go through the event bus.
- **Publishers emit events; subscribers react.** Use `EventBusManager::get()->publish(event)` for sends and `event_bus->subscribe<EventType>(handler)` for receives.
- **Keep the `aw::tobus::Subscription` handles alive** (as members of the subscriber): tobus unsubscribes the moment one is destroyed.
- **Handlers run on pool threads, concurrently and unordered.** Never touch ImGui or panel state in a handler: push into a `BatchEventInbox` (`include/aw/spoofiq/event_bus/batch_event_inbox.hpp`) and drain it in `render()`; give every event a `batch_id` and a `sequence` when order matters.
- **Example:** Instead of `AppearancePanel::set_window_handle(window)` + direct DWM calls, emit `ThemeChangeEvent` and subscribe in `main.cpp` to handle platform-specific updates.

**Use aw::tpl for background work instead of blocking the UI thread.**

- **Never block ImGui's render loop** with long-running operations (file I/O, image processing, batch work).
- **Delegate to `TaskExecutor`** via `aw::tpl` coroutines. Start with `TaskExecutor::spawn()` so `shutdown()` can wait, and call `TaskExecutor::shutdown()` before leaving `main()`.
- **A coroutine must own what it reads after the caller returns.** Take arguments by value (see `proc::BatchRequest`), never by reference into the caller's stack.
- **Example:** Batch processing publishes `ProgressEvent`, `FileFinishedEvent`, `BatchCompletedEvent` or `BatchCancelledEvent` instead of calling UI methods directly.

**Benefits:**
- ✅ Core logic has zero dependency on UI/platform code
- ✅ Testable: mock the event bus instead of UI fixtures
- ✅ Responsive: long work doesn't freeze the frame
- ✅ Scalable: add new subscribers without changing publishers
- ✅ Platform-agnostic: today only Windows reacts to `ThemeChangeEvent` (DWM title bar in `src/main.cpp`); another platform subscribes the same way
