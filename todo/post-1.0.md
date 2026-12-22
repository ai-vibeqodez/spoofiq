# After 1.0 (deliberately deferred)

Nothing here blocks v1.0.0; do not let it slip into the 1.0 scope.

## v1.1

- [ ] **F-1** GPS coordinate randomization (`--randomize-gps`, `--gps-radius`) — already parsed by the CLI and shown in the UI, but not implemented ([code-quality.md](code-quality.md) → CODE-2).
- [ ] **F-2** Timestamp jitter and shifting (`--custom-datetime`, `--shift-timestamp`, `--shift-seconds`) — same state as F-1.
- [ ] **F-3** Real-time progress events pushed to the UI instead of per-file polling.

## v1.2

- [ ] **F-4** File browser with native OS dialogs (replaces the "(v1.1: file browser)" label) and drag-and-drop input.

## v1.3

- [ ] **F-5** Video processing for MP4/MOV (QuickTime atoms, needs TagLib) — replaces the `VideoProcessor` stub (CODE-4).

## v1.4+

- [ ] **F-6** Bulk preset import/export.
- [ ] **F-7** Multi-threaded batch processing.
- [ ] **F-8** Overlay / WebRTC streaming mode — replaces the `spoofiq_overlay` scaffold (CODE-4).

## Maybe

- [ ] **F-9** More input formats (TIFF via libtiff, HEIC) and more output formats (PNG with EXIF, keep the original format).
- [ ] **F-10** macOS support, if REL-5 defers it out of 1.0.
