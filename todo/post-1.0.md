# After v1.0.1 (v1.1.0 and later)

Nothing here blocks v1.0.1; do not let it slip into the v1.0.1 scope.

## v1.1.0

- [ ] **F-0** Localization — merge PR #5 after the v1.0.1 core fixes; see [i18n.md](i18n.md).
- [ ] **F-1** GPS coordinate randomization (`--randomize-gps`, `--gps-radius`) — were parsed by the CLI and shown in the UI but did nothing, until #8 removed them as no-ops ([code-quality.md](code-quality.md) → CODE-2); bring them back as a real feature.
- [ ] **F-2** Timestamp jitter and shifting (`--custom-datetime`, `--shift-timestamp`, `--shift-seconds`) — same state as F-1: removed in #8, to come back as a real feature.
- [ ] **F-3** Real-time progress events pushed to the UI instead of per-file polling.

## v1.2.0

- [ ] **F-4** File browser with native OS dialogs (replaces the "(v1.1: file browser)" label) and drag-and-drop input.

## v1.3.0

- [ ] **F-5** Video processing for MP4/MOV (QuickTime atoms, needs TagLib) — replaces the `VideoProcessor` stub (CODE-4).

## v1.4.0+

- [ ] **F-6** Bulk preset import/export.
- [ ] **F-7** Multi-threaded batch processing.
- [ ] **F-8** Overlay / WebRTC streaming mode — replaces the `spoofiq_overlay` scaffold (CODE-4).

## Maybe

- [ ] **F-9** More input formats (TIFF via libtiff, HEIC) and more output formats (PNG with EXIF, keep the original format).
- [ ] **F-10** macOS support, if REL-5 defers it out of v1.0.1.
