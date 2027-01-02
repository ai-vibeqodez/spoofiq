# After v1.1.0 (v1.2.0 and later)

Nothing here blocks v1.1.0, which was released on 2026-12-31.

## v1.1.0 (released 2026-12-31)

- [x] **F-0** Localization — PR #16 (rebase of PR #5) and PR #17 (bundled fonts) are on `main`; see [i18n.md](i18n.md).

## v1.2.0

- [x] **F-1** GPS coordinate randomization (`--randomize-gps`, `--gps-radius`) — were parsed by the CLI and shown in the UI but did nothing, until #8 removed them as no-ops ([code-quality.md](code-quality.md) → CODE-2); bring them back as a real feature. Done in [PR #23](https://github.com/ai-warevo/spoofiq/pull/23): `proc::MetadataVariation` gives the file at `IMG_{index}` a random point inside the radius of the preset's position, uniform over the disc, a pure function of the seed and the index; `--randomize-gps` needs `--gps-radius` (nothing is guessed), `--gps-seed` reproduces a run, and the Batch Spoofer tab has the block "3. Metadata variation".
- [x] **F-2** Timestamp jitter and shifting (`--custom-datetime`, `--shift-timestamp`, `--shift-seconds`) — same state as F-1: removed in #8, to come back as a real feature. Done in [PR #23](https://github.com/ai-warevo/spoofiq/pull/23), with `--timestamp-jitter`: a base time (given, or the moment the batch started), plus a shift per output index, plus a random jitter per file; the three EXIF times, their UTC offsets and `gps_datetime` follow. Open there: the GUI block has not been used by hand (QA-1, QA-3), and the GPS date is still not written as a tag.
- [ ] **F-3** Real-time progress events pushed to the UI instead of per-file polling.

### Also in v1.2.0

- [x] **F-4** File browser with native OS dialogs (replaces the "(v1.1: file browser)" label) and drag-and-drop input: PR #22 (the dialog itself and a real drop have not been used by hand, QA-1).

## v1.3.0

- [ ] **F-5** Video processing for MP4/MOV (QuickTime atoms, needs TagLib) — replaces the `VideoProcessor` stub (CODE-4).

## v1.4.0+

- [ ] **F-6** Bulk preset import/export.
- [ ] **F-7** Multi-threaded batch processing.
- [ ] **F-8** Overlay / WebRTC streaming mode — replaces the `spoofiq_overlay` scaffold (CODE-4).

## Maybe

- [ ] **F-9** More input formats (TIFF via libtiff, HEIC) and more output formats (PNG with EXIF, keep the original format).
- [ ] **F-10** macOS support, if REL-5 defers it out of the current release.
