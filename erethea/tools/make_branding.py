#!/usr/bin/env python3
"""Generate the Erethea Engine branding assets (SVG, PNG, ICO and BMP).

The logo is Erethea's mascot: a red pixel-art creature with its arms up and
two white eyes (Kaiky's art, in `erethea/branding/source/mascot.png`), wearing
a gold crown that is Erethea's own. Like
Godot's robot head, it is both the app icon and the default icon of new
projects, on a dark rounded tile, and the full logo puts it over the
ERETHEA / ENGINE lettering, drawn in a matching pixel font. The executable's
icon (the .exe, the taskbar, shortcuts and the installer) is the mascot alone
on a transparent background, like Godot's.

Everything is drawn on a pixel grid, so it stays crisp: each icon size gets
the biggest whole number of screen pixels per mascot pixel that fits (one at
16 to 24 px, two at 32 and 40 px, three at 48 px and so on) and sits on whole
pixels, instead of one drawing shrunk to every size.

The generated files live in `erethea/branding/` and are committed, so building
the engine never needs this script. Run it again only when the logo changes:

    pip install pillow
    python erethea/tools/make_branding.py
    prek run svgo --files erethea/branding/*.svg   # Same SVG optimization as the CI.
    python erethea/tools/rebrand.py                # Copy the new files into the engine.

Rasterizing the SVGs needs Node.js with Playwright and Chromium
(`npm install playwright && npx playwright install chromium`).
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRANDING = ROOT / "erethea" / "branding"
RASTERIZE_JS = Path(__file__).resolve().parent / "rasterize.mjs"

# The mascot, one character per pixel: Kaiky's creature (the rows from the
# arms down are the art, pixel for pixel) with a crown of its own on top, so it
# is Erethea's and not the art's original app's. The colors are in MASCOT_COLORS.
MASCOT = [
    "....Y.Y.Y....",
    "....YYYYY....",
    "#...YgYgY...#",
    "##...###...##",
    ".###########.",
    "..#########..",
    "..##o###o##..",
    "..#########..",
    "...##...##...",
    "...#.....#...",
]
MASCOT_WIDTH = len(MASCOT[0])
MASCOT_HEIGHT = len(MASCOT)

# Brand colors. The red and the eyes come from the art.
RED = "#ff3a4e"
EYE = "#fff4f0"
GOLD = "#ffc93c"
GEM = "#4fd1ff"
TILE = "#17151c"  # The icon's rounded tile, close to the art's dark background.
TILE_EDGE = "#332d38"  # A lighter edge, so the tile shows on dark desktops too.
CREAM = "#f4ede4"  # Lettering on dark backgrounds.
INK = "#17151c"  # Lettering on light backgrounds.
TEXT = "#e0e0e0"  # Lettering inside the editor: its light theme turns this color dark gray.

MASCOT_COLORS = {"#": RED, "o": EYE, "Y": GOLD, "g": GEM}

# The lettering's pixel font: 7 pixels tall, with strokes two pixels wide.
FONT = {
    "A": [".####.", "##..##", "##..##", "######", "##..##", "##..##", "##..##"],
    "E": ["######", "##....", "##....", "#####.", "##....", "##....", "######"],
    "G": [".####.", "##..##", "##....", "##.###", "##..##", "##..##", ".####."],
    "H": ["##..##", "##..##", "##..##", "######", "##..##", "##..##", "##..##"],
    "I": ["##", "##", "##", "##", "##", "##", "##"],
    "N": ["##...##", "###..##", "####.##", "##.####", "##..###", "##...##", "##...##"],
    "R": ["#####.", "##..##", "##..##", "#####.", "##.##.", "##..##", "##..##"],
    "T": ["######", "..##..", "..##..", "..##..", "..##..", "..##..", "..##.."],
}
FONT_HEIGHT = 7
WORD = "ERETHEA"
SUBTITLE = "ENGINE"
SUBTITLE_SPACING = 3  # Pixels between the letters of "ENGINE", which is set wide.

# Godot's boot splash background, Color(0.14, 0.14, 0.14).
SPLASH_BACKGROUND = "#242424"
# Inno Setup wizard images for 100%, 150% and 200% screen scaling: the icon
# in the corner of every page, and the full logo beside the last page.
INSTALLER_SMALL_SIZES = [(55, 58), (83, 80), (110, 106)]
INSTALLER_LARGE_SIZES = [(164, 314), (328, 628)]
# Sizes in the executable's icons: Windows picks the one made for each place
# (16 in the title bar, 24 to 48 in the taskbar and on the desktop at 100% to
# 200% screen scaling, 256 for extra large icons) instead of shrinking a big one.
ICO_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
# How much of the tile's width the mascot may take.
ICON_FILL = 0.82


def num(value: float) -> str:
    text = f"{value:.3f}".rstrip("0").rstrip(".")
    return "0" if text == "-0" else text


def grid_path(rows: list[str], x: float, y: float, cell: float, chars: str) -> str:
    """Path data for the pixels of `rows` that are one of `chars`, `cell` wide, from (x, y).

    Each run of pixels in a row is one rectangle, so neighbors share edges and
    no seams show between them."""
    d = []
    for r, row in enumerate(rows):
        c = 0
        while c < len(row):
            if row[c] not in chars:
                c += 1
                continue
            start = c
            while c < len(row) and row[c] in chars:
                c += 1
            d.append(
                f"M{num(x + start * cell)} {num(y + r * cell)}h{num((c - start) * cell)}v{num(cell)}"
                f"h{num(-(c - start) * cell)}z"
            )
    return "".join(d)


def mascot(x: float, y: float, cell: float) -> str:
    """The mascot with its top left corner at (x, y), `cell` pixels per pixel of the art."""
    return "".join(
        f'<path fill="{color}" d="{grid_path(MASCOT, x, y, cell, char)}"/>' for char, color in MASCOT_COLORS.items()
    )


def text_width(text: str, cell: float, spacing: int = 1) -> float:
    return (sum(len(FONT[ch][0]) for ch in text) + spacing * (len(text) - 1)) * cell


def lettering(text: str, x: float, y: float, cell: float, color: str, spacing: int = 1) -> str:
    """`text` in the pixel font, from (x, y), `cell` pixels per font pixel."""
    d = []
    for ch in text:
        glyph = FONT[ch]
        d.append(grid_path(glyph, x, y, cell, "#"))
        x += (len(glyph[0]) + spacing) * cell
    return f'<path fill="{color}" d="{"".join(d)}"/>'


def icon_cell(size: int) -> int:
    """Screen pixels per mascot pixel in a `size` pixel icon."""
    return max(1, int(size * ICON_FILL / max(MASCOT_WIDTH, MASCOT_HEIGHT)))


def icon(size: int, x: float = 0, y: float = 0) -> str:
    """The app icon, `size` pixels wide, at (x, y): the mascot on its tile, on whole pixels."""
    cell = icon_cell(size)
    radius = size * 14 / 128
    parts = []
    if size >= 32:
        edge = max(1, round(size / 32))
        parts.append(
            f'<rect width="{num(size - edge)}" height="{num(size - edge)}" x="{num(x + edge / 2)}" '
            f'y="{num(y + edge / 2)}" fill="{TILE}" stroke="{TILE_EDGE}" stroke-width="{edge}" '
            f'rx="{num(radius - edge / 2)}"/>'
        )
    else:
        parts.append(
            f'<rect width="{size}" height="{size}" x="{num(x)}" y="{num(y)}" fill="{TILE}" rx="{num(radius)}"/>'
        )
    parts.append(mascot(x + (size - MASCOT_WIDTH * cell) // 2, y + (size - MASCOT_HEIGHT * cell) // 2, cell))
    return "".join(parts)


def pixel_edges(count: int, total: int, mirrored: bool) -> list[int]:
    """Edges of `count` pixels of the art spread over `total` screen pixels, on whole pixels.

    When `total` is a multiple of `count`, every pixel of the art gets the same
    width. Otherwise some get one screen pixel more, like a nearest-neighbor
    scaling; `mirrored` puts the wider ones in mirrored places, so a symmetric
    drawing stays symmetric."""
    widths = [int((i + 1) * total / count + 0.5) - int(i * total / count + 0.5) for i in range(count)]
    if mirrored:
        for i in range(count // 2):
            widths[count - 1 - i] = widths[i]
    edges = [0]
    for width in widths:
        edges.append(edges[-1] + width)
    return edges


def edges_path(rows: list[str], x: float, y: float, xs: list[int], ys: list[int], chars: str) -> str:
    """Path data for the pixels of `rows` that are one of `chars`, column `c` from
    x + xs[c] to x + xs[c + 1] and row `r` from y + ys[r] to y + ys[r + 1]."""
    d = []
    for r, row in enumerate(rows):
        c = 0
        while c < len(row):
            if row[c] not in chars:
                c += 1
                continue
            start = c
            while c < len(row) and row[c] in chars:
                c += 1
            d.append(
                f"M{num(x + xs[start])} {num(y + ys[r])}h{xs[c] - xs[start]}v{ys[r + 1] - ys[r]}h{xs[start] - xs[c]}z"
            )
    return "".join(d)


def bare_icon(size: int) -> str:
    """The executable's icon, `size` pixels wide: the mascot alone on a transparent background.

    Like Godot's robot head, the icon Windows shows for the executable, in the
    taskbar, on shortcuts and on the installer has no tile behind it. The
    mascot is as big as on the tile, on whole pixels. Where whole pixels leave
    it too small (20, 24 and 40 px), some of its pixels get one screen pixel
    more, like a nearest-neighbor scaling, so it stays crisp."""
    width = MASCOT_WIDTH * icon_cell(size)
    if width < size * ICON_FILL * 0.9:
        width = round(size * ICON_FILL)
    xs = pixel_edges(MASCOT_WIDTH, width, True)
    ys = pixel_edges(MASCOT_HEIGHT, round(width * MASCOT_HEIGHT / MASCOT_WIDTH), False)
    x, y = (size - xs[-1]) // 2, (size - ys[-1]) // 2
    return "".join(
        f'<path fill="{color}" d="{edges_path(MASCOT, x, y, xs, ys, char)}"/>' for char, color in MASCOT_COLORS.items()
    )


def console_badge(size: float) -> str:
    """Small terminal badge for the console executable icon, `size` pixels wide."""
    return (
        f'<g transform="scale({size / 128:g})">'
        f'<rect width="58" height="44" x="68" y="82" fill="{CREAM}" stroke="{INK}" stroke-width="4" rx="8"/>'
        f'<path fill="none" stroke="{INK}" stroke-linecap="round" stroke-linejoin="round" stroke-width="6" '
        'd="m80 94 9 8-9 8m15 1h16"/></g>'
    )


def svg(width: float, height: float, body: str) -> str:
    # The viewBox lets a page show the SVG at another size, such as the README's logo.
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width:g}" height="{height:g}" '
        f'viewBox="0 0 {width:g} {height:g}">{body}</svg>\n'
    )


def vertical_logo(cell: int, dark_background: bool) -> tuple[str, int, int]:
    """The full logo: the mascot over ERETHEA and a smaller ENGINE. Return it, its width and its height.

    `cell` is the size of a mascot pixel; the word uses half of it and ENGINE a quarter."""
    word_cell, subtitle_cell = cell / 2, cell / 4
    word_width = text_width(WORD, word_cell)
    subtitle_width = text_width(SUBTITLE, subtitle_cell, SUBTITLE_SPACING)
    mascot_width = MASCOT_WIDTH * cell
    width = round(max(mascot_width, word_width, subtitle_width))

    def centered(w: float) -> float:
        return round((width - w) / 2)

    y = 0.0
    body = mascot(centered(mascot_width), y, cell)
    y += MASCOT_HEIGHT * cell + cell * 1.5
    body += lettering(WORD, centered(word_width), y, word_cell, CREAM if dark_background else INK)
    y += FONT_HEIGHT * word_cell + cell
    body += lettering(SUBTITLE, centered(subtitle_width), y, subtitle_cell, RED, SUBTITLE_SPACING)
    y += FONT_HEIGHT * subtitle_cell
    return body, width, round(y)


def placed(body: str, x: float, y: float) -> str:
    return f'<g transform="translate({num(x)} {num(y)})">{body}</g>' if x or y else body


def build_svgs() -> dict[str, str]:
    files: dict[str, str] = {}

    # App icon, also the default icon of new projects. The project manager
    # shows it at 64 px (more with a bigger editor scale) and games show it in
    # the taskbar.
    files["icon.svg"] = svg(128, 128, icon(128))
    files["icon_console.svg"] = svg(128, 128, icon(128) + console_badge(128))

    # 16x16 icon for the editor's "About" menu entry: the mascot alone, as
    # menu icons have no tile.
    files["editor_icon_16.svg"] = svg(16, 16, mascot((16 - MASCOT_WIDTH) // 2, (16 - MASCOT_HEIGHT) // 2, 1))

    # Thumbnail of a project.godot file in the project manager's import dialog
    # (replaces editor/icons/GodotFile.svg): Godot's page outline, with the
    # mascot instead of the robot head.
    files["project_file.svg"] = svg(
        64,
        64,
        mascot(32 - MASCOT_WIDTH, 33 - MASCOT_HEIGHT, 2)
        + '<path fill="#fff" fill-opacity=".6" d="M14 5a4 4 0 0 0-4 4v46a4 4 0 0 0 4 4h36a4 4 0 0 0 '
        "4-4V22a1 1 0 0 0-.285-.707l-16-16A1 1 0 0 0 37 5zm0 2h22v12a4 4 0 0 0 4 4h12v32a2 2 0 0 1-2 2H14a2 2 0 0 "
        '1-2-2V9a2 2 0 0 1 2-2z"/>',
    )

    # Logo for the About dialog and credits (replaces editor/icons/Logo.svg):
    # the mascot beside the lettering, about as tall as both lines of it.
    cell = 56 // MASCOT_HEIGHT
    word_x = 4 + MASCOT_WIDTH * cell + 14
    files["logo.svg"] = svg(
        round(word_x + text_width(WORD, 4) + 4),
        64,
        mascot(4, (64 - MASCOT_HEIGHT * cell) // 2, cell)
        + lettering(WORD, word_x, 8, 4, TEXT)
        + lettering(SUBTITLE, word_x, 42, 2, RED, SUBTITLE_SPACING),
    )

    # Project manager title bar logo (replaces editor/icons/TitleBarLogo.svg).
    cell = max(1, 22 // MASCOT_HEIGHT)
    word_x = 2 + MASCOT_WIDTH * cell + 6
    files["title_bar_logo.svg"] = svg(
        round(word_x + text_width(WORD, 2) + 2),
        24,
        mascot(2, (24 - MASCOT_HEIGHT * cell) // 2, cell) + lettering(WORD, word_x, 5, 2, TEXT),
    )

    # Boot splash, on the engine's dark gray: the logo for dark backgrounds,
    # centered on a transparent 800x600 canvas.
    body, width, height = vertical_logo(20, True)
    files["splash.svg"] = svg(800, 600, placed(body, (800 - width) // 2, (600 - height) // 2))

    # The README's logo, for GitHub's light and dark themes.
    for name, dark in (("logo_vertical.svg", False), ("logo_vertical_dark.svg", True)):
        body, width, height = vertical_logo(16, dark)
        files[name] = svg(width, height, body)
    return files


def installer_images() -> dict[str, tuple[int, int, str]]:
    """The installer's wizard images (size and SVG), by BMP file name. They are only rasterized."""
    files: dict[str, tuple[int, int, str]] = {}
    for w, h in INSTALLER_SMALL_SIZES:
        size = min(w, h)
        files[f"installer_small_{w}x{h}.bmp"] = (w, h, svg(w, h, icon(size, (w - size) // 2, (h - size) // 2)))
    for w, h in INSTALLER_LARGE_SIZES:
        # The biggest mascot pixel, in steps of 4 so the lettering stays on whole pixels, that leaves a margin.
        cell = int(w * 0.8 / (text_width(WORD, 0.5))) // 4 * 4
        body, width, height = vertical_logo(cell, True)
        files[f"installer_large_{w}x{h}.bmp"] = (
            w,
            h,
            svg(
                w,
                h,
                f'<rect width="{w}" height="{h}" fill="{SPLASH_BACKGROUND}"/>'
                + placed(body, (w - width) // 2, (h - height) // 2),
            ),
        )
    return files


def rasterize(jobs: list[tuple[Path, Path, int, int]]) -> None:
    args = ["node", str(RASTERIZE_JS)]
    for src, dst, w, h in jobs:
        args += [str(src), str(dst), str(w), str(h)]
    subprocess.run(args, check=True)


def build_ico(sources: list[Path], dst: Path) -> None:
    from PIL import Image

    images = [Image.open(p).convert("RGBA") for p in sources]
    images.sort(key=lambda im: im.size[0], reverse=True)
    images[0].save(dst, format="ICO", sizes=[im.size for im in images], append_images=images[1:])


def build_bmp(source: Path, dst: Path) -> None:
    """24-bit BMP on white, as Inno Setup wants its wizard images."""
    from PIL import Image

    image = Image.open(source).convert("RGBA")
    background = Image.new("RGBA", image.size, "white")
    Image.alpha_composite(background, image).convert("RGB").save(dst, format="BMP")


def main() -> int:
    BRANDING.mkdir(parents=True, exist_ok=True)
    for name, content in build_svgs().items():
        (BRANDING / name).write_text(content, encoding="utf-8", newline="\n")
        print(f"wrote erethea/branding/{name}")

    tmp = BRANDING / ".raster"
    tmp.mkdir(exist_ok=True)
    jobs = [
        (BRANDING / "icon.svg", BRANDING / "app_icon.png", 128, 128),
        (BRANDING / "splash.svg", BRANDING / "splash.png", 800, 600),
    ]
    (tmp / "icon_256.svg").write_text(svg(256, 256, icon(256)), encoding="utf-8")
    jobs.append((tmp / "icon_256.svg", BRANDING / "icon_256.png", 256, 256))
    installer = installer_images()
    for bmp, (w, h, content) in installer.items():
        (tmp / f"{bmp}.svg").write_text(content, encoding="utf-8")
        jobs.append((tmp / f"{bmp}.svg", tmp / f"{bmp}.png", w, h))
    # Each icon size is drawn for that size, without the tile (see bare_icon()).
    for size in ICO_SIZES:
        (tmp / f"icon_{size}.svg").write_text(svg(size, size, bare_icon(size)), encoding="utf-8")
        (tmp / f"console_{size}.svg").write_text(
            svg(size, size, bare_icon(size) + console_badge(size)), encoding="utf-8"
        )
        jobs.append((tmp / f"icon_{size}.svg", tmp / f"icon_{size}.png", size, size))
        jobs.append((tmp / f"console_{size}.svg", tmp / f"console_{size}.png", size, size))
    rasterize(jobs)

    build_ico([tmp / f"icon_{s}.png" for s in ICO_SIZES], BRANDING / "erethea.ico")
    build_ico([tmp / f"console_{s}.png" for s in ICO_SIZES], BRANDING / "erethea_console.ico")
    for bmp in installer:
        build_bmp(tmp / f"{bmp}.png", BRANDING / bmp)
    for leftover in tmp.iterdir():
        leftover.unlink()
    tmp.rmdir()
    print("wrote erethea/branding/*.png, *.ico and *.bmp")
    return 0


if __name__ == "__main__":
    os.chdir(ROOT)
    sys.exit(main())
