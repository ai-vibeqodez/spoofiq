# Spoofiq backlog

Task lists for taking spoofiq past v1.0.0. v1.0.0 (2026-11-25) is treated as shipped as it is; the P0 tasks below are what v1.1.0 (2026-12-31) fixed, together with the localization. Replaces the former `PHASE_1_STATUS.md`, `PHASE_2_PLAN.md`, `PHASE_3_QA.md` and `RELEASE_PLAN.md`, which were removed together with this backlog (see [docs.md](docs.md) → DOC-1).

State on 2026-12-23 (`main` @ 33c50a83, `VERSION` = 1.0.0):

- A fresh clone does not configure (dead fallback URL, dependencies on moving branches) and CI has never run a single job.
- The EXIF writer emits two dangling IFD pointers and writes only Make/Model/Software; GPS, date, lens and exposure data never reach the file.
- GUI batch processing does not work (use-after-return plus discarded subscriptions); the CLI works but has no-op options, loses orientation and can crash on a malformed config.

Update 2026-12-26, [#12](https://github.com/ai-warevo/spoofiq/pull/12): CI runs again — lint, the eight presets of the org matrix (GCC 15, Clang 22 with libstdc++ and libc++, MSVC; `spoofiq_app` included) with the Debug presets' tests, and coverage are green on a pull request; the weekly sanitizer job and the release workflow exist but have not run. CI-3 and CI-4 are ticked; the one clause each that is still open (a second date, and the first push to `main`) is written in the task.

## Files

| File | Scope |
|------|-------|
| [ci-release.md](ci-release.md) | CI, dependency pins, build matrix, release pipeline, packaging |
| [code-quality.md](code-quality.md) | P0 defects in the core path, robustness, architecture |
| [testing-qa.md](testing-qa.md) | Automated tests, manual QA on Windows/Linux, stress and edge cases |
| [i18n.md](i18n.md) | Localization (v1.1.0: issue #1, PR #16 and #17) |
| [docs.md](docs.md) | README / CHANGELOG / AGENTS.md accuracy, removal of stale plan files |
| [post-1.0.md](post-1.0.md) | Everything deliberately deferred past v1.1.0 |

## Conventions

- One task per line: `- [ ] **ID** (Px) What — Why (evidence) — Done when: …`. Mark it `[x]` and append the PR/commit when done.
- **P0** blocks the next release, **P1** should land in it, **P2** is nice to have. Tasks that belong to a later version carry a version tag instead ([i18n.md](i18n.md), [post-1.0.md](post-1.0.md)).
- `needs decision` marks a task that needs the owner's call before anyone starts.
- Everything here follows `AGENTS.md`: no pushes or tags without permission, ask before changing workflows, CHANGELOG under `## [Unreleased]` for every change.

## v1.1.0 exit criteria (all must hold; the release of 2026-12-31)

1. `main` builds from a clean clone with pinned dependencies on Linux GCC and Clang, and on Windows MSVC.
2. PR CI (build + tests) and push-to-`main` CI are green; the weekly sanitizer run is green.
3. The output file carries a valid, complete EXIF block (camera, date, exposure, lens, GPS) and keeps the source orientation.
4. GUI batch processing and the CLI both process a folder correctly and are ASan-clean.
5. The core path is covered by automated tests: EXIF output, image I/O, batch runner, CLI exit codes, malformed input.
6. CI produces Windows and Linux binaries and publishes them as a GitHub Release with SHA256 checksums (CI creates the `v1.1.0` tag).
7. The manual QA checklists in [testing-qa.md](testing-qa.md) passed on the released binaries; known issues are documented.
8. README, CHANGELOG and AGENTS.md match the code; no stale phase/plan files remain.
9. No open P0 task in this backlog.

## Suggested order (critical path)

CI-3 (make the clone build) → CODE-9…CODE-14, CODE-21 (core path) → TEST-1…TEST-4, TEST-9…TEST-11 → CI-1, CI-2 (CI back to life) → CODE-1…CODE-3, CODE-15…CODE-20 → CI-5 → REL-1, REL-2 → QA-1…QA-3 → DOC-1…DOC-4 → REL-3 (tag v1.1.0 + release). The localization (I18N-2, I18N-3, I18N-5, I18N-6) landed in the same release.
