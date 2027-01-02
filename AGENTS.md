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

- **Always test locally** before claiming it works, and say what you ran where. A machine without GL/X11 can only build the headless targets (`spoofiq_core spoofiq_ui spoofiq_overlay spoofiq_tests`); `spoofiq_app` needs them (`make deps` installs them where apt-get exists).
  - Linux: `make build PRESET=gcc-15-debug && make test PRESET=gcc-15-debug`, or by hand `cmake --preset gcc-15-debug && cmake --build build/gcc-15-debug && ctest --preset gcc-15-debug`. The presets carry the names of the org CI matrix (`gcc-15-debug`, `gcc-15-release`, `clang-22-libcxx-debug`, `clang-22-libcxx-release`, `clang-22-libstdcxx-debug`, `clang-22-libstdcxx-release`, `msvc-debug`, `msvc-release`) plus the generic `dev`, `debug`, `release`; the build directory is `build/<preset>`. CI runs all eight on every PR ([#12](https://github.com/ai-warevo/spoofiq/pull/12)); `clang-22-*` needs `clang-22`/`clang++-22` under those names.
  - Windows: `cmake --preset msvc-debug && cmake --build build/msvc-debug --config Debug` (Visual Studio 18 2026 generator; `cmake --list-presets` hides these two on other systems).
- **Lint is clang-format 22** (`make lint`, run by CI on every PR): `make format` applies it. The tree was formatted once with version 22, and other versions may format a few constructs differently, so use 22.
- **Release builds skip tests:** `-DSPOOFIQ_BUILD_TESTS=OFF` to speed up builds
- **FetchContent for dependencies.** Never vendored code. CMake modules from template_cpp via FetchContent.
- **A dependency without tags is fetched with plain `FetchContent_Declare` and a commit hash, never through `aw_fetch_dependency()`:** that helper clones shallow, and a shallow clone cannot check out a commit once upstream has moved past it. stb and tinyfiledialogs are done this way (the latter from its git repository on SourceForge, which has no tags and whose GitHub mirrors are five years old). Pin the commit in `CMakeLists.txt` with the version and the date next to it
- **`OPTIONS` of `aw_fetch_dependency()` are quoted `"VAR value"` strings,** one per list element. An unquoted pair such as `GLFW_BUILD_WAYLAND OFF` is two elements and is silently dropped.
- **After changing a dependency pin, delete `build/<preset>/` once.** The helper reuses an existing `_deps/*-src` checkout without updating it to the new revision.
- **`set(... CACHE BOOL ...)` cannot change an option that `aw_project_setup()` already declared, and `option()` leaves alone a cache entry that already exists.** To give a project option a default other than the module's, declare it *before* `aw_project_setup()`: `SPOOFIQ_WARNINGS_AS_ERRORS` is declared that way and is ON by default; `-DSPOOFIQ_WARNINGS_AS_ERRORS=OFF` is the opt-out, and a build tree configured before this keeps the `OFF` in its cache (pass `-D...=ON` once or delete it). While it is ON every target named `spoofiq_*` and `spoofiq_tests` compiles with `-Wshadow -Wconversion -Werror` (`/W4 /WX` on MSVC), so one warning fails the build: fix the warning (explicit casts, correct types), never drop a flag.
- **Use correct cmake-build action parameters:** `source_dir`, `build_dir`, `build_type`, `config`, `extra_args`, `parallel`, `install` (no `build_preset`).

## Windows compatibility

- Replace `popen`/`pclose` with `_popen`/`_pclose` using platform macros
- Replace `getenv` with safe `_dupenv_s` on Windows (as `src/config/config_manager.cpp` does)
- Config file location: `$HOME/.spoofiq/` on Unix, `%APPDATA%\spoofiq\` (then `%USERPROFILE%\AppData\Roaming\`) on Windows
- Test both platforms before merging (CI builds both on every PR, but test locally first; say plainly what you did not run on Windows).
- Windows code signing is opt-in: `-DSPOOFIQ_CODE_SIGNING=ON` (certificate `SPOOFIQ_CODE_SIGN_CERTIFICATE`, default "AI-Warevo Code Signing"). Without the option the executable is built unsigned; with it, a missing certificate fails the build.
- The window is a GLFW window on both platforms; Windows-only code (icon, DWM title bar) goes through `glfwGetWin32Window()` under `#ifdef _WIN32` (`src/main.cpp`)
- The ImGui backends are the same on both platforms (GLFW + OpenGL3, `src/main.cpp`)

## Release workflow

- **CHANGELOG.md is the source of truth.** A release is the top `## [X.Y.Z] - YYYY-MM-DD` section of `CHANGELOG.md`: its number is the version and its body is the release note. `VERSION` has to say the same. The owner decided this on 2026-12-26 (REL-1); `on_wfd__release.yml` reads the section itself.
- **Update CHANGELOG under `## [Unreleased]`** for each change:
  - `### Added` — new features
  - `### Changed` — refactoring, build system changes
  - `### Fixed` — bug fixes
  - `### Removed` — deleted options, flags, files
  - One line per change, written for users; work that is only planned belongs in `todo/`, not in the CHANGELOG.
- **Releasing is the owner's step, in this order.** Agents do none of it on their own.
  1. On `main`, in one commit: rename `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD` and set `VERSION` to `X.Y.Z`.
  2. Dispatch `on_wfd__release` on `main` (Actions → on_wfd__release → Run workflow). `dry_run` rehearses everything but the last job and leaves the archives as the workflow artifact `release-archives`. `expected_version` (optional) stops the run before anything is built unless the CHANGELOG says exactly that version.
  3. The workflow reads the version and the notes, builds all eight presets (lint and the tests of the Debug presets included), runs the sanitizers, builds the two Linux binaries on the ubuntu-22.04 baseline and tries them in plain `ubuntu:22.04` and `ubuntu:24.04` containers, packages `gcc-15-release`, `clang-22-libstdcxx-release` (those two from the baseline job) and `msvc-release` as `spoofiq-X.Y.Z-<platform>-<toolchain>.tar.gz` / `.zip`, each with the executable and a `README-INSTALL.txt`, plus `checksums.txt` (SHA-256). Without `dry_run` it then tags the commit it built as `vX.Y.Z` and opens the GitHub Release with those four files and the notes. It commits nothing.
  4. Add a new `## [Unreleased]` section on top for the next cycle. While that is the top section, the workflow refuses to release.
- **`on_wfd__release.yml`** (workflow_dispatch on `main`) calls neither of the two org release workflows, on purpose. `reusable__release__resolve_version.yml` derives the version and the notes from the Conventional-Commit subjects since the last git tag (1.1.0 with one line per commit against this repository, not what the CHANGELOG says), and `reusable__release__publish.yml` uploads every artifact of the run, Debug builds included, and inserts a second `## [X.Y.Z]` section into the CHANGELOG. The build and the sanitizers stay on the org's reusable workflows; the build has no input to narrow its matrix, so all eight presets are built and the workflow takes the Windows archive from it. The two Linux archives come from its own job `linux-baseline` (next point).
- **The Linux archives are built on an ubuntu-22.04 baseline** (REL-8), not in the org's `ci-cpp23` images: those run Ubuntu 26.04 (glibc 2.43), and a binary linked there starts nowhere older. `.github/workflows/reusable__common__linux_baseline.yml` builds the image of `.github/docker/Dockerfile.release-linux-22.04` on the runner (`docker build`, cached under a key made of the Dockerfile; nothing is pushed to a registry), builds `gcc-15-release` and `clang-22-libstdcxx-release` in it with `CMAKE_ARGS=-DSPOOFIQ_STATIC_CXX_RUNTIME=ON` (libstdc++ and libgcc linked in; glibc, libGL and the X11 libraries stay dynamic), and fails unless the binaries need no `GLIBC_` version above 2.35 and no `GLIBCXX_` version, and load, print their version, convert with `--cli` and pass `spoofiq_tests` in plain `ubuntu:22.04` and `ubuntu:24.04` containers with only the runtime packages (`.github/scripts/linux-runtime-packages.sh`). `on_pr__main.yml` and `on_push__main.yml` call it with GCC alone as a check. The GCC 15 of the image comes from `ppa:ubuntu-toolchain-r/test` and Clang 22 from `apt.llvm.org` (`llvm-toolchain-jammy-22`); no package version is pinned, the PPA drops its old ones.
- **Caller workflows** (`.github/workflows/on_pr__main.yml`, `on_push__main.yml`, `on_schedule__weekly_deep.yml`, `on_wfd__release.yml`) call `ai-warevo/.github/.github/workflows/<name>@main` and set `PRESET` through the matrix of the reusable workflows. They pass only inputs the reusable files declare, and they grant `contents: write` because the coverage workflow's report job asks for it (a called workflow may not raise the caller's permissions; the run fails at startup otherwise); `on_wfd__release.yml` has no coverage job, so it grants `contents: read` and gives `contents: write` to its publish job only.
- **Release Notes:** the body of the CHANGELOG section and nothing else — no "what's included", no "quick start", no footer.
- **What is verified (2026-12-27):** the whole workflow but its last job, in a `dry_run` on the fork ([run 52044635856](https://github.com/ai-vibeqodez/spoofiq/actions/runs/52044635856)): version and notes read from the CHANGELOG, the eight builds, the sanitizers, the Linux binaries on the 22.04 baseline with both toolchains (`GLIBC_2.35` the highest glibc version they need, no `GLIBCXX_`; loaded, printed their version, converted with `--cli`, passed `spoofiq_tests` and opened their window in plain `ubuntu:22.04` and `ubuntu:24.04` containers), the three archives and `checksums.txt` (`sha256sum -c` passes on a downloaded copy; the archives' own binaries print `Spoofiq 1.0.1` in both containers), and both Linux binaries answering `spoofiq_app --version` on the packaging runner. The publish job ran for the first time on 2027-01-01 ([run 53111933596](https://github.com/ai-warevo/spoofiq/actions/runs/53111933596)): the tag `v1.1.0` and the GitHub Release v1.1.0 with the three archives and `checksums.txt` exist ([todo/ci-release.md](todo/ci-release.md) → REL-3).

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

- `CMakeLists.txt` — Root CMake config: the aw_cmake_modules fetch, every dependency pin, the OBJECT library list and the `SPOOFIQ_STATIC_CXX_RUNTIME` option (the Linux release archives)
- `CMakePresets.json` — Build presets (copied from templates/_common/files/, same across all projects; `CMAKE_C_COMPILER` set next to the C++ one because GLFW is C)
- `.github/workflows/` — `on_pr__main.yml`, `on_push__main.yml` (lint + build matrix + coverage + Linux baseline), `on_schedule__weekly_deep.yml` (sanitizers + coverage), `on_wfd__release.yml` (build binaries + publish release; `release_notes_footer` stays empty), `reusable__common__linux_baseline.yml` (this repository's own: the 22.04 build image, the binaries and their compatibility check)
- `.github/docker/Dockerfile.release-linux-22.04` — The build image of the Linux release archives; `.github/scripts/linux-runtime-packages.sh` — the shared-library-to-package table both the baseline job and the release packaging read
- `Makefile` — What CI runs: `make lint`, `make deps dist`, `make test`, `make coverage`, all with `PRESET` from the environment
- `CHANGELOG.md` — Release notes source (required format: `## [X.Y.Z] - YYYY-MM-DD`)
- `AGENTS.md` — This file (project-specific rules)
- `README.md`, `docs/ARCHITECTURE.md` — must match the code (see Documentation)
- `todo/` — The backlog: the exit criteria of the current release (v1.1.0), one task per line, ticked with the PR number when done
- `include/aw/spoofiq/<module>/` and `src/<module>/` — one directory per module: `core`, `io`, `proc`, `config`, `cli`, `logging`, `event_bus`, `ui` (with `ui/panels/`) and `overlay` (`overlay_common.cpp`, `overlay_posix.cpp`, `overlay_win32.cpp`)
- `locales/<code>.json` — The translations (`en`, `de`, `ja`, `ko`, `ru`, `zh-CN`; `en.json` is the reference), embedded into the executable at build time by `cmake/embed_locales.cmake` (the object library `spoofiq_core_i18n`)
- `include/aw/spoofiq/core/i18n.hpp` — The lookup (`core::tr()`, `core::tr_format()`, the `language` code normalization); `include/aw/spoofiq/ui/font_manager.hpp` — the font atlas built per language; `include/aw/spoofiq/ui/widgets.hpp` and `labels.hpp` — widgets whose visible label and ImGui ID are apart, and the margin text keeps from the right edge of the main window (`text_edge_margin()`, `wrapped_label()`, `ui::input_hint()`)
- `include/aw/spoofiq/ui/folder_picker.hpp` (`src/ui/folder_picker.cpp`) — the folder dialog behind the Browse button as an interface; `include/aw/spoofiq/ui/dropped_input.hpp` (`src/ui/dropped_input.cpp`) — what a drop onto the window is for the batch, and the UTF-8 conversions of a path
- `src/main.cpp` — Entry point: CLI dispatch and GUI initialization
- `tests/` — Catch2 sources; a new test file is added to `tests/CMakeLists.txt`

## Testing

```bash
# Configure, build and test (Linux)
make build PRESET=gcc-15-debug            # cmake --preset + cmake --build --preset
make test  PRESET=gcc-15-debug            # ctest --preset, with the tests' own options

# The same by hand
cmake --preset gcc-15-debug
cmake --build build/gcc-15-debug
ctest --preset gcc-15-debug --output-on-failure

# The same tests, with the assertion count
./build/gcc-15-debug/tests/spoofiq_tests

# Lint, sanitizers, coverage (coverage needs gcovr and gcov-15)
make lint
make asan                                # gcc-15-asan: ASan + UBSan
make tsan                                # gcc-15-tsan
make coverage                            # gcc-15-coverage -> build/coverage/
```

**A machine without GL/X11** (no development packages, no display) builds only the headless targets, with stand-ins for what is missing: a stub `FindOpenGL.cmake` on `CMAKE_MODULE_PATH`, a stub source directory as `FETCHCONTENT_SOURCE_DIR_GLFW`, and GLFW 3.4's real headers as `GLFW_REAL_HEADERS`; `-DGLFW_INCLUDE_NONE` keeps the ImGui backend from including `<GL/gl.h>`. For `gcc-15-debug` that is `-DCMAKE_CXX_FLAGS=-DGLFW_INCLUDE_NONE` (the preset leaves the variable empty). **Never replace the flags of a preset that sets `CMAKE_CXX_FLAGS`** (`gcc-15-tsan`, `gcc-15-asan`, `gcc-15-coverage`): a `-D` on the command line replaces the preset's value, so the define is added to the preset's own flags, spelled as in `CMakePresets.json`, and on every configure of that tree — `cmake --preset` applies the preset's cache variables again, and `make build`, `make configure`, `make asan` and `make tsan` run one:

```bash
STANDINS="-DCMAKE_MODULE_PATH=<glstub> -DFETCHCONTENT_SOURCE_DIR_GLFW=<glfwstub> -DGLFW_REAL_HEADERS=<glfw-3.4>/include"
TSAN="-DCMAKE_CXX_FLAGS=-O1 -g -fno-omit-frame-pointer -fsanitize=thread -DGLFW_INCLUDE_NONE"
ASAN="-DCMAKE_CXX_FLAGS=-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -DGLFW_INCLUDE_NONE"
cmake --preset gcc-15-tsan $STANDINS "$TSAN"
cmake --build build/gcc-15-tsan --parallel --target spoofiq_core spoofiq_ui spoofiq_overlay spoofiq_tests
setarch "$(uname -m)" -R ctest --preset gcc-15-tsan --output-on-failure     # what make tsan runs
# gcc-15-asan: the same with "$ASAN". Through the Makefile the quotes nest:
CMAKE_ARGS='-DCMAKE_CXX_FLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=thread -DGLFW_INCLUDE_NONE"' make build PRESET=gcc-15-tsan
```

A build that only links the sanitizer runtime (`CMAKE_EXE_LINKER_FLAGS` keeps `-fsanitize=...`) reports races that do not exist, because every ordering by an atomic is invisible to it ([todo/code-quality.md](todo/code-quality.md) → CODE-28); a coverage build without `--coverage` measures nothing. `grep CMAKE_CXX_FLAGS: build/<preset>/CMakeCache.txt` says what a tree was configured with, and a sanitizer report whose stacks end after three frames is the sign of the one without the instrumentation.

Tests are built when `SPOOFIQ_BUILD_TESTS` is ON (the `*-debug`, coverage and sanitizer presets, `msvc-debug` included) and need no window. They cover:
- Configuration: `AppSettings`/`DevicePreset` JSON, loading (a malformed file never throws), atomic saving, the shared `AppContext`
- The EXIF writer and the JPEG metadata reader (`tests/metadata_io_tests.cpp`), checked with a test-only TIFF parser
- The image pipeline (`tests/image_processor_tests.cpp`): JPEG/PNG/BMP conversion, all eight orientations, ICC carry-over, quality, failed and interrupted writes
- The batch orchestrator (`tests/batch_orchestrator_tests.cpp`): numbering and overwrite policy, sorted order, corrupt input, cancellation, TIFF; the metadata variation (`[variation]`, also in the batch pipeline, CLI, config and i18n tests): without it the output is v1.1.0's tag for tag, exact shifts, bounded jitter, positions inside the radius, byte-identical runs from one seed, the variation following the index, and a variation that cannot be used failing the batch
- The async pipeline (`tests/batch_pipeline_tests.cpp`): the batch as the panel drives it, executor shutdown, event inbox, log sink, and the variation applied as `process_batch()` applies it
- The CLI (`tests/cli_tests.cpp`): every option, exit codes, the report, a malformed config, odd paths, what a run leaves behind in `--out-dir`
- Panels: only the `PanelRegistry` (`tests/panel_registry_tests.cpp`)
- The input of the batch panel (`tests/dropped_input_tests.cpp`, `tests/batch_panel_input_tests.cpp`): the paths of a drop sorted without a window (a folder alone, images, unsupported files, paths that do not exist), and the panel itself drawn into an ImGui context with its buttons pressed through their ImGui IDs (`ImGui::ActivateItemByID`) and a scripted folder dialog: dropped files replace the folder scan, Clear and a chosen folder end that, a batch started from dropped files writes next to them, `UiRoot` hands a drop over between two frames; the Browse button on the row of the folder field in a wide window and below it in a narrow one (the mouse pointer moved over the panel, frame by frame, reading which item is hovered). The dialog of the operating system and a real drop are not covered
- The layout of the Batch Spoofer tab (`tests/metadata_variation_layout_tests.cpp`): the tab with every control of the "Metadata variation" block on show, rendered through `UiRoot` at 1280x720, 1920x1080 and 900x640, at 480 and 340 pixels wide with text at 130 % (hints wrap, labels go above their input), in English, German and Japanese, and its frame read back from the draw lists below the tab bar (every glyph identified by its place in the font texture): nothing crosses the window's work rect, text keeps a margin from the right edge of the content, no hint sits on an input, and the hint under Base time is whole and more than a row spacing from its field. It fails on the code before the fix (50 checks) and nothing in it needs a window. The same file has three more cases since CODE-29: the padding of the main window read back from the frame (the work rect is the window less 16 px on every side, less the scrollbar on the right where there is one; the header starts at the padding), a tab taller than the window (at 1920x1080 and 1280x720 the Batch Spoofer tab fits, at 900x640 it does not, in the six languages): the scrollbar of the window is there then and not otherwise, lies in the padding and covers nothing (the tab keeps the text edge margin from it), the wheel over the tab scrolls the window and the START button is whole above the padding at the end of the scroll, and the windows inside the tabs (the framed lists of the Presets tab 16 px with a border, the console region none, all of them inside the content; the error dialog with the padding of the theme). Two cases since CODE-30: the Batch Spoofer tab at 1280x720, with the four panels registered and at the top of the scroll, in the six languages, with the settings of a first start and with both variation switches on (their sliders are in the frame, and are not at a first start): the window shows no scrollbar and has nothing to scroll, its work rect is the content rect (the window less its padding; not ImGui's `WorkRect` once the window scrolls, which is as tall as the content), nothing the tab draws lies outside the content rect and START is whole inside it. Both fail on the code before the fix, 42 of their 142 assertions each
- The saved appearance (`tests/appearance_tests.cpp`): theme, accent color and UI scale applied to an ImGui context, which needs no window
- The localization (`tests/i18n_tests.cpp`): the six embedded locales, the English fallback, every English key in every locale with the same placeholders, every format key filled, and the English locale printable ASCII; the fonts (`tests/font_manager_tests.cpp`): the atlas of every language built from the bundled fonts with a glyph that has ink for every code point of its translations (no system font, no opt-in), the two font variables replacing a part of the bundle, glyph ranges covering every translation, atlas rebuilds deferred to the frame boundary; the translated widgets (`tests/ui_i18n_tests.cpp`): stable tab identities across languages, and the labeled widgets in a headless window, inline in a wide one and wrapped in a narrow one
- The ASCII guard (`tests/ui_ascii_tests.cpp`): a string literal of a UI source (`src/main.cpp`, `src/ui/`, `include/aw/spoofiq/ui/`) with a character outside printable ASCII fails; the locale JSON files are not scanned, the text lives there
- The scopes of the ui tests (`tests/ui_test_support.hpp`, header-only): a case that creates an ImGui context or touches a singleton takes one and never calls `ImGui::CreateContext()` by hand — `HeadlessUi` (a context with the atlas of English), `ImGuiContextScope` (a context) or `SharedStateScope` (none). Each puts the state the application keeps in statics back as at startup, before the case and after it whatever way it ended: the notice of `ErrorDialog` (closed without a frame by `ErrorDialog::reset()`, the one production hook this needed), the language and locales of `I18n`, the language of the last atlas and a waiting switch of `FontManager`, the console mirror and buffer of the logger, and which ImGui context is current. So no case starts with what the one before left, and the suite passes with `--order rand` (at least 200 seeds; `todo/testing-qa.md` → TEST-13)

GUI behaviour (buttons, progress bar, closing the window during a batch, the look of the first frame) is not covered by tests: run it by hand before calling it working. The Linux baseline job renders the first frame in every language under Xvfb (artifact `gui-first-frame`) in a container without a CJK font; that is not a look at a real display either.

## Cross-platform gotchas

- **POSIX vs Windows paths:** Use `std::filesystem::path` (platform-agnostic)
- **Environment variables:** Always use the safe wrapper or platform macros
- **File names in messages:** `path.string()` is the ANSI code page on Windows and throws for names it cannot represent; use `BatchOrchestrator::display_path()` / `file_name()`
- **Paths from the interface:** ImGui and GLFW give UTF-8, and `std::filesystem::path` reads a narrow string in the ANSI code page on Windows. A path that comes from the interface goes in through `ui::path_from_utf8()` and comes back as `ui::utf8_from_path()` (`include/aw/spoofiq/ui/dropped_input.hpp`); never `std::filesystem::path(utf8_string)` there
- **Overlay:** `spoofiq_overlay` is an empty scaffold; there is no overlay implementation yet (CODE-4)
- **Window and rendering:** GLFW 3.3 core profile with the ImGui GLFW and OpenGL3 backends on both platforms

## GUI-specific considerations

- **The folder dialog never opens in a test.** `BatchSpooferPanel` takes a `std::shared_ptr<const ui::FolderPicker>`; the default (`ui::native_folder_picker()`, tinyfiledialogs) needs a display and blocks until it closes, so a test passes a scripted one (`tests/batch_panel_input_tests.cpp`). Before opening anything the native picker asks tinyfiledialogs whether the computer has a dialog at all (`tinyfd_query`): on Linux the dialog is a program of the desktop (zenity, kdialog, matedialog, qarma) that nothing installs or links, and without one the Browse button shows a notice and the typed path works
- **A drop never touches a panel outside a frame.** GLFW's drop callback (`src/main.cpp`) runs on the main thread inside `glfwPollEvents()`, but on Windows the folder dialog keeps a nested message loop running in the middle of `render()`; so the callback only copies the paths into `UiRoot::queue_dropped_paths()`, and `UiRoot::render()` classifies them (`ui::classify_dropped_paths()`, `include/aw/spoofiq/ui/dropped_input.hpp`) and calls `BatchSpooferPanel::apply_drop()` first thing in the next frame
- **ImGui theme consistency** — Theme should work across platforms
- **The main window keeps 16 px from its border** — `UiRoot::render()` (`src/ui/ui.cpp`) pushes `WindowPadding` (16, 16) *before* `Begin()`, which locks the padding of a window to the style it sees at that moment; the push stays while the content is drawn, because the child windows and the combo popups begun inside read it too, and rounding and border size (read by this window's `Begin()` alone) are pushed last and popped first. The content of every tab starts and ends 16 px from the border: the header, the tab bar, the separators, the full-width fields and the buttons. The error dialog is drawn after the last pop and keeps the padding of the theme. Text keeps more than the frames: labels go through the labeled widgets and `wrapped_label()`, a hint under an input through `ui::input_hint()`, and all three keep `text_edge_margin()` (the frame padding) from the right edge of the content on top of the window's padding; a bare `ImGui::TextWrapped`/`TextDisabled` wraps and ends on the edge of the content. Two things to know when a tab is drawn straight into the main window: inside a `Columns()` set `ImGui::Separator()` spans every column to the border of the window (`PresetsPanel` draws its own lines with `title_separator()`), and a tab taller than the window (the Batch Spoofer tab at 900x640 is, by 36 px; with the text at 130 %, or with the subfolder field and the manual start index both on show, it is at 1280x720 too) makes the window scroll. Since CODE-30 the Batch Spoofer tab fits the 1280x720 window at first start in every language, with both variation switches on as well (it ends at y=660.5 where the content of the window ends at y=704): the room above its section titles is 12 px where there was a blank line (`section_title()`, `src/ui/panels/batch_spoofer_panel.cpp`), `UiRoot::render()` pushes `FramePadding` (12, 6) for the content of the main window, a frame 28 px tall, and the radius and the shift slider sit on the row of their switch (`ui::labeled_slider_int_beside()`, `include/aw/spoofiq/ui/widgets.hpp`) where the label and a usable slider fit next to it — on a row of their own in a narrower window, as any other slider. The window has no decoration but a scrollbar: `UiRoot::render()` passes `NoTitleBar | NoCollapse` and not `NoDecoration`, so ImGui shows the bar when the tab is taller than the window and hides it otherwise; it takes the outer `ScrollbarSize` (14 px) of the right padding and the content ends a padding before it, so it covers nothing
- **Input handling** — Coordinate systems must be normalized across platforms
- **Font rendering** — The interface loads a font for its language (`src/ui/font_manager.cpp`) and falls back to ImGui's default font, which draws ASCII and Latin-1 only, when it finds none; so a UI string literal in C++ stays ASCII (see Localization)

## Localization (i18n)

**Every string the GUI shows goes through `core::tr()` / `core::tr_format()`; the text itself lives in `locales/*.json` only.**

- **A new string is a key in `locales/en.json`, mirrored in every other locale** with the same `{}` placeholders; tests fail on a missing key or a different placeholder set, and the English locale stays printable ASCII (the fallback font draws nothing else)
- **UI sources stay ASCII:** `tests/ui_ascii_tests.cpp` fails on a string literal with a character outside printable ASCII under `src/ui/`, `include/aw/spoofiq/ui/` and `src/main.cpp`. Never put a translated word, a font name outside ASCII or a dash from another script into a C++ literal; a comment may hold any character
- **Never use translated text as an ImGui ID.** Pass the visible text and a stable id apart: `ui::stable_label(text, "id")` or the `labeled_*` helpers of `include/aw/spoofiq/ui/widgets.hpp`; otherwise a language switch resets the selected tab and the widget state
- **Never call `I18n::set_language()` from a panel while rendering.** Call `FontManager::instance().request_language(code)`; the main loop applies it between two frames (`apply_pending()`), so the atlas and the translations switch together and no frame shows the new words in the old glyphs. A panel then publishes nothing: `main.cpp` publishes `LanguageChangeEvent` when the language changed
- **The language selector shows ASCII labels** (`LanguageInfo::ascii_label()`, "German (de)"), because only the glyphs of the active language are in the font atlas
- **The locale files are embedded at build time** by `cmake/embed_locales.cmake` as ASCII-escaped string literals (`\xNN` per byte, 128 bytes a literal, at most 16 000 bytes a locale: MSVC's limits), so MSVC needs no BOM for them. A change to a `locales/*.json` file rebuilds the embedded translations. `SPOOFIQ_LOCALE_DIR` replaces the embedded locales in any build; debug builds also read `./locales` from the working directory, release builds do not
- **The fonts are bundled** (the owner's decision on I18N-6): four subsets of Noto Sans CJK under `assets/fonts/` (OFL 1.1, with the license and a NOTICE; an asset, not code, so the rule against vendored code does not apply) are embedded by `cmake/embed_fonts.cmake`, and `FontManager` draws `ja`, `ko`, `zh-CN` and `ru` from them; `en` and `de` keep the font of the system and fall back to the Latin subset. Do not add another font or change the subsets by hand: `tools/subset_fonts.py` regenerates them from the official release (SHA-256 pinned)
- **A translation may only use code points its bundled font has:** `tests/font_manager_tests.cpp` builds the atlas of every language from the bundled fonts, without an opt-in and without a system font, and fails otherwise; that is the signal to run `tools/subset_fonts.py`. `SPOOFIQ_FONT_PATH=<latin font> SPOOFIQ_CJK_FONT_PATH=<cjk font> spoofiq_tests "[fonts-real]"` additionally goes through those files and is skipped without the variables. The Linux baseline job asks for no font package and has no CJK font: its frames prove the bundle, and its test containers hold no font at all
- **On MSVC the targets of this project compile with `/utf-8`** (`CMakeLists.txt`, "Character set of the sources"; `spoofiq_tests` in `tests/CMakeLists.txt`), so a new target named `spoofiq_*` gets it from the loop there and one named otherwise needs it by hand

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
