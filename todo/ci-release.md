# CI, dependencies and release

State on 2026-12-23: every workflow run in the repo fails before any job starts (`jobs: []`, no logs). Nothing is built or tested by CI, neither on PRs nor on `main`.

## CI

- [ ] **CI-1** (P0, needs decision — AGENTS.md: ask before changing workflows) Re-point the four workflows to the reusable workflows that exist today in `ai-warevo/.github`. They still call files that were renamed there:
  - `pr-build.yml` → `reusable-pr-fast.yml` (gone; closest now `reusable__common__build_cpp23.yml`)
  - `pr-test.yml` → `reusable-matrix.yml` (gone; check whether `reusable__common__build_cpp23.yml` or `reusable__common__sanitizers_cpp23.yml` is the replacement)
  - `weekly-deep.yml` → `reusable-sanitizers.yml` → `reusable__common__sanitizers_cpp23.yml`; `reusable-coverage-badge.yml` → `reusable__common__coverage_cpp23.yml`
  - `release.yml` → `reusable-release.yml` → `reusable__release__resolve_version.yml` + `reusable__release__publish.yml`
  Map the inputs (`source_dir`, `build_dir`, `build_type`, `extra_args`, `container_image`, …) to the new contracts. Done when: a PR shows real check results (green or red) instead of an instant failure.
- [ ] **CI-2** (P0) `weekly-deep.yml` coverage job passes a literal placeholder `-D{{CMAKE_NAMESPACE}}_BUILD_TESTS=ON`; replace with `-DSPOOFIQ_BUILD_TESTS=ON`. Done when: the coverage job configures CMake.
- [ ] **CI-3** (P0) Make a fresh clone build again.
  - The `aw_cmake_modules` fallback in `CMakeLists.txt:6-18` points to `https://github.com/adembudak/template_cpp.git`, which does not exist (HTTP 404) — `cmake --preset debug-gcc` fails on any machine without a sibling `../template_cpp` checkout. The module repo is `ai-warevo/template_cpp`; pin it.
  - `aw_tpl` (`tpl` @ main) and `aw_tobus` (`tobus` @ main) are unpinned (`CMakeLists.txt:41,53`) and have moved since the last green build: current `tobus@main` does `find_package(aw_tpl REQUIRED)` and renamed its options to `AW_TOBUS_*`, so `CMakeLists.txt:54-57` no longer turns its tests/examples off. The last known-good combination is `tpl@89a166e` + `tobus@15ef409` (both `main` on 2026-11-30).
  - `stb` is on `master` (`CMakeLists.txt:135`).
  Done when: `git clone` + `cmake --preset debug-gcc && cmake --build build/Debug-gcc && ctest --preset debug-gcc` works with nothing pre-installed, twice in a row on different days.
- [ ] **CI-4** (P1) Add CI on push to `main`. Today only `pull_request` and the weekly schedule trigger anything (`pr-test.yml` even says "and push to main" in a comment, but does not); `main` itself is never built. The org repo has `on_push__main.yml` as a template. Done when: a push to `main` produces a build + test run.
- [ ] **CI-5** (P1) Build matrix in CI: Linux GCC Debug (with tests), Linux Clang Debug (with tests), Windows MSVC Release and Debug. Today Windows is only "presets configured". The Linux jobs need GL/X11 for `spoofiq_app` unless CODE-6 makes the test build headless. Done when: all of them appear as checks on a PR.

## Release

- [ ] **REL-1** (P0, needs decision) Make the release pipeline real. AGENTS.md says "CI creates all tags", but `release.yml` only runs *after* a `v*` tag exists — decide who creates the tag (adopt the org's `reusable__release__resolve_version.yml` flow, or trigger manually). Build `spoofiq_app` for Windows (`release-msvc`) and Linux (`release-gcc`); attach binaries and `checksums.txt` (SHA256). Done when: a draft GitHub Release with downloadable artifacts exists for a test tag.
- [ ] **REL-2** (P0) Windows code signing: `CMakeLists.txt` calls `aw_code_sign_target(... CERT_NAME "AI-Warevo Code Signing")`. Confirm the certificate is available in CI or make signing skip cleanly when it is absent; otherwise every Windows build fails. Done when: a Windows release build completes in CI both with and without the certificate.
- [ ] **REL-3** (P0) Tag `v1.0.1` and publish the release — only after every other P0 is closed and the CHANGELOG is final ([docs.md](docs.md) → DOC-2). Done when: https://github.com/ai-warevo/spoofiq/releases shows v1.0.1 with binaries and checksums.
- [ ] **REL-4** (P1) Install and packaging: `cmake --install` rules (or a zip / AppImage) plus "extract and run" instructions in README, listing runtime dependencies per OS. Done when: a clean VM runs the downloaded binary by following README only.
- [ ] **REL-5** (P1, needs decision) macOS: mentioned in README/AGENTS.md, but there is no preset, no CI job and the app was never launched there. Either add a preset + CI job + QA pass, or state "Windows and Linux only" in README for v1.0.1. Done when: README's platform statement matches reality.
- [ ] **REL-6** (P2, needs decision) v1.0.0 has no git tag and no GitHub Release — only `VERSION` and the CHANGELOG entry. Backfill a `v1.0.0` tag/release for the record (CI creates tags, so this needs a workflow), or leave it and start publishing with v1.0.1.
