The fonts of the interface, compiled into the executable
===========================================================

These are assets with their license, not code. The rule that this repository vendors no
code (every dependency is fetched by CMake at build time, CMakeLists.txt) is about code;
a font is data the application needs at run time and cannot fetch, so it lives here, like
the translations in `locales/`. The owner decided this on I18N-6 (todo/i18n.md).

| File | Draws | Code points | Bytes | Cut from |
|------|-------|-------------:|------:|----------|
| `spoofiq-ui-latn-cyrl.otf` | `ru`; `en` and `de` where the system has no font | 339 | 28 120 | Noto Sans CJK JP Regular |
| `spoofiq-ui-jpan.otf` | `ja` | 584 | 76 028 | Noto Sans CJK JP Regular |
| `spoofiq-ui-kore.otf` | `ko` | 473 | 48 764 | Noto Sans CJK KR Regular |
| `spoofiq-ui-hans.otf` | `zh-CN` | 570 | 71 848 | Noto Sans CJK SC Regular |

Together 224 760 bytes (219 KB) on disk, the same in the executable (the generated source
is about five times that, and only the bytes reach the binary): `cmake/embed_fonts.cmake`
turns each file and its `.ranges` (the code points it has, one inclusive pair a line) into a
source of the object library `spoofiq_ui_fonts`, and `include/aw/spoofiq/ui/font_manager.hpp`
builds the atlas of a language from the font of its script. The `.ranges` file is written next
to the font by the same script; commit both together.

What a subset holds: everything `locales/<code>.json` of its language uses, plus what any line
of the interface may need next to it (ASCII, Latin-1, the general punctuation, a few symbols),
and for Japanese the kana and the CJK punctuation blocks, for Simplified Chinese the fullwidth
forms. A character outside of that (a file name with another ideograph) is drawn as `?`; the
variables `SPOOFIQ_FONT_PATH` and `SPOOFIQ_CJK_FONT_PATH` point the interface at a fuller font
(README.md, Localization).

Provenance and license: NOTICE and LICENSE.txt in this directory. The fonts are Modified
Versions of Noto Sans CJK under the SIL Open Font License 1.1; each file keeps the copyright,
version, trademark and license records of the original in its name table and says in its own
name that it is a subset.

Regenerating after a translation changed: `tools/subset_fonts.py` (needs `fonttools`:
`python3 -m pip install --user fonttools`). It verifies the SHA-256 of the Noto Sans CJK
collection it is given, cuts the four subsets from the Regular weight of the regional faces
and writes the `.ranges` files; the output is reproducible, so an unchanged input gives
byte-identical files. `tests/font_manager_tests.cpp` fails when a translation has a code point
its bundled font lacks, which is the signal to run it. The commands are at the top of the
script.
