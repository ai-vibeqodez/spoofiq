#!/usr/bin/env python3
"""Regenerate the font subsets the application bundles (assets/fonts/*.otf).

Each subset is a Modified Version of Noto Sans CJK under the SIL Open Font License 1.1
(assets/fonts/LICENSE.txt), cut with fontTools' subsetter from the Regular weight of the
official release. It holds the glyphs the interface needs for its language and nothing
else; tests/font_manager_tests.cpp fails when a translation uses a code point the subset
of its language does not have, so a new translation that needs one is the signal to run
this again.

    python3 -m pip install --user fonttools                 # once
    gh release download Sans2.004 -R notofonts/noto-cjk \\
        -p 00_NotoSansCJK.ttc.zip -D /tmp/noto-cjk
    unzip -d /tmp/noto-cjk /tmp/noto-cjk/00_NotoSansCJK.ttc.zip
    python3 tools/subset_fonts.py /tmp/noto-cjk/NotoSansCJK.ttc

The file is checked against the SHA-256 recorded below, so the subsets stay reproducible
until somebody changes the pin on purpose. Commit the result and the LICENSE together.
"""

import argparse
import hashlib
import json
import sys
from pathlib import Path

try:
    from fontTools import subset
    from fontTools.ttLib import TTCollection, TTFont
except ImportError:  # pragma: no cover - the message is the point
    sys.exit("fontTools is missing: python3 -m pip install --user fonttools")

RELEASE = "Sans2.004"
RELEASE_URL = "https://github.com/notofonts/noto-cjk/releases/tag/Sans2.004"
ASSET = "00_NotoSansCJK.ttc.zip"
ASSET_SHA256 = "a56077736038875f3a5b1e6715b2713a2bd049cc0bf0dfdf645927b070d38bfc"
TTC = "NotoSansCJK.ttc"
TTC_SHA256 = "063cdb343dc88ecb20d4b3dfa047327441af7f7f327dcd5be56812521c83f554"

# The Regular weight of each region in the collection, by its PostScript name: the faces of
# the TTC are numbered by weight first (face 25, 26 and 27 today), and a name is checked
# where an index would silently pick another weight. A CJK language gets the face of its
# region because the regions draw 19 of the 35 ideographs the Japanese and the Chinese
# locale share differently (U+50CF, U+5165, U+51FA, ...), and the curly quotes of the
# Chinese locale are full width there and proportional in the other two.
FACES = {
    "latn-cyrl": "NotoSansCJKjp-Regular",
    "jpan": "NotoSansCJKjp-Regular",
    "kore": "NotoSansCJKkr-Regular",
    "hans": "NotoSansCJKsc-Regular",
}

# What every subset carries besides the characters of its own locale: the ASCII and the
# Latin-1 of file names and English fallbacks, the general punctuation (quotes, dashes,
# the ellipsis ImGui truncates with, the bullet), and the symbols an interface shows.
COMMON = [
    (0x0020, 0x007E),  # ASCII
    (0x00A0, 0x00FF),  # Latin-1
    (0x2000, 0x206F),  # general punctuation: „ “ ” – — … • ‰ ‹ ›
    (0x20AC, 0x20AC),  # euro sign
    (0x2190, 0x2193),  # arrows
    (0x2212, 0x2212),  # minus sign
    (0x25A0, 0x25A1),  # black and white square
    (0x25B2, 0x25B2),  # black up-pointing triangle
    (0x25BA, 0x25BC),  # play, down-pointing triangle
    (0x25C0, 0x25C0),  # left-pointing triangle
    (0x25CB, 0x25CF),  # circles
    (0x2605, 0x2606),  # stars
    (0x2610, 0x2612),  # ballot box, with check, with cross
    (0x2713, 0x2716),  # check mark, heavy check mark, multiplication X
]

# The locales whose characters each subset carries (None: none of its own), and the
# blocks of its script beyond COMMON.
LOCALES = {
    "latn-cyrl": ["en", "de", "ru"],
    "jpan": ["ja"],
    "kore": ["ko"],
    "hans": ["zh-CN"],
}
BLOCKS = {
    "latn-cyrl": [
        (0x0100, 0x017F),  # Latin Extended-A: the file names of European languages
        (0x0400, 0x045F),  # Cyrillic
    ],
    "jpan": [
        (0x3000, 0x303F),  # CJK symbols and punctuation: 。、「」『』
        (0x3041, 0x309F),  # Hiragana
        (0x30A0, 0x30FF),  # Katakana
    ],
    "kore": [
        (0x3000, 0x303F),  # CJK symbols and punctuation
    ],
    "hans": [
        (0x3000, 0x303F),  # CJK symbols and punctuation
        (0xFF01, 0xFF5E),  # fullwidth forms: （）：，！？
    ],
}

FAMILY = {
    "latn-cyrl": ("Spoofiq UI Latin and Cyrillic", "SpoofiqUI-LatnCyrl"),
    "jpan": ("Spoofiq UI Japanese", "SpoofiqUI-Jpan"),
    "kore": ("Spoofiq UI Korean", "SpoofiqUI-Kore"),
    "hans": ("Spoofiq UI Simplified Chinese", "SpoofiqUI-Hans"),
}


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def locale_codepoints(locale_dir: Path, code: str) -> set[int]:
    codepoints: set[int] = set()

    def walk(node):
        if isinstance(node, str):
            codepoints.update(ord(character) for character in node)
        elif isinstance(node, dict):
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(json.loads((locale_dir / f"{code}.json").read_text(encoding="utf-8")))
    return codepoints


def ranges_of(name: str, locale_dir: Path) -> list[tuple[int, int]]:
    ranges = list(COMMON) + list(BLOCKS[name])
    for locale in LOCALES[name]:
        # One range per character of the locale: the ideographs and syllables above all.
        ranges.extend((cp, cp) for cp in sorted(locale_codepoints(locale_dir, locale)))
    merged: list[list[int]] = []
    for first, last in sorted(ranges):
        if merged and first <= merged[-1][1] + 1:
            merged[-1][1] = max(merged[-1][1], last)
        else:
            merged.append([first, last])
    return [(first, last) for first, last in merged]


def rename(font, origin: str, name: str) -> None:
    """The subset is a Modified Version and says so: it keeps the copyright, the version,
    the trademark and the license records of the original and takes a name of its own."""
    family, postscript = FAMILY[name]
    records = {
        1: family,
        2: "Regular",
        3: f"{postscript};subset",
        4: f"{family} (a subset of {origin}, {RELEASE})",
        6: postscript,
        10: (f"Subset of {origin} from notofonts/noto-cjk {RELEASE} for the interface of "
             "Spoofiq, made by tools/subset_fonts.py. SIL Open Font License 1.1."),
    }
    name_table = font["name"]
    keep = [record for record in name_table.names if record.nameID not in records]
    name_table.names = []
    for name_id, text in records.items():
        name_table.setName(text, name_id, 3, 1, 0x409)
        name_table.setName(text, name_id, 1, 0, 0)
    name_table.names.extend(keep)


def build(name: str, font, origin: str, ranges: list[tuple[int, int]], out_dir: Path) -> Path:
    options = subset.Options()
    options.layout_features = []  # Dear ImGui applies no GSUB and no GPOS
    options.name_IDs = list(range(256))  # the copyright, the version and the license records above all
    options.notdef_outline = True
    options.recalc_bounds = False
    options.recalc_timestamp = False
    options.drop_tables += ["GSUB", "GPOS", "GDEF", "vhea", "vmtx", "VORG", "DSIG"]

    subsetter = subset.Subsetter(options=options)
    subsetter.populate(unicodes=[cp for first, last in ranges for cp in range(first, last + 1)])
    subsetter.subset(font)
    rename(font, origin, name)

    font.recalcTimestamp = False  # the same input gives the same bytes, also in head
    out_path = out_dir / f"spoofiq-ui-{name}.otf"
    font.save(out_path)
    write_ranges(out_path)
    return out_path


def write_ranges(font_path: Path) -> None:
    """The code points the subset has, merged into inclusive ranges, one per line
    (0020-007E): cmake/embed_fonts.cmake compiles them next to the font, and Dear ImGui
    rasterizes exactly those glyphs and looks up no other."""
    cmap = TTFont(str(font_path))["cmap"].getBestCmap()
    runs: list[list[int]] = []
    for codepoint in sorted(cmap):
        if runs and codepoint == runs[-1][1] + 1:
            runs[-1][1] = codepoint
        else:
            runs.append([codepoint, codepoint])
    lines = [f"# The code points of {font_path.name}: written by tools/subset_fonts.py, do not edit."]
    lines += [f"{first:04X}-{last:04X}" for first, last in runs]
    font_path.with_suffix(".ranges").write_text("\n".join(lines) + "\n", encoding="ascii")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ttc", type=Path, help=f"{TTC} of the release {RELEASE} ({RELEASE_URL}, asset {ASSET})")
    parser.add_argument("--locales", type=Path, default=Path(__file__).resolve().parent.parent / "locales")
    parser.add_argument("--out-dir", type=Path, default=Path(__file__).resolve().parent.parent / "assets" / "fonts")
    args = parser.parse_args()

    digest = sha256_of(args.ttc)
    if digest != TTC_SHA256:
        sys.exit(f"{args.ttc} has the SHA-256 {digest}, not the {TTC_SHA256} of {TTC} in {ASSET} "
                 f"of {RELEASE}: update the pin in this script on purpose, or download that release")
    print(f"{args.ttc}: SHA-256 {digest} ({TTC} of {RELEASE})")

    # The index of every face is found once, by name: the faces of the TTC are numbered by
    # weight first (25, 26 and 27 today), and an index alone would silently pick another
    # weight. Each subset then opens its face afresh: build() changes the font it is given,
    # and two subsets share the face of the Japanese region.
    indices = {}
    for index, face in enumerate(TTCollection(str(args.ttc), lazy=True).fonts):
        postscript = face["name"].getDebugName(6)
        if postscript in FACES.values():
            indices[postscript] = index
    for postscript in FACES.values():
        if postscript not in indices:
            sys.exit(f"{postscript}: no face of that name in {args.ttc}")

    args.out_dir.mkdir(parents=True, exist_ok=True)
    for name, postscript in FACES.items():
        face = TTFont(str(args.ttc), fontNumber=indices[postscript])
        origin = face["name"].getDebugName(4)
        ranges = ranges_of(name, args.locales)
        out_path = build(name, face, origin, ranges, args.out_dir)
        codepoints = sum(last - first + 1 for first, last in ranges)
        print(f"{out_path.name}: {len(face.getBestCmap())} glyphs for {codepoints} code points, "
              f"{out_path.stat().st_size} bytes, SHA-256 {sha256_of(out_path)}; from {origin}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
