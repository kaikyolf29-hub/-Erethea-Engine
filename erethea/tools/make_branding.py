#!/usr/bin/env python3
"""Generate the Erethea Engine branding assets (SVG, PNG, ICO and BMP).

The logo is a medieval seal: a dark disc with a ring, a row of dots, a cross
and an inner ring, and in the middle a "C"-shaped crescent pierced by a sword
that makes it an "E" (the art is in `erethea/branding/source/`). This script
draws the emblem from its geometry, measured on `emblem.png`, so that each size
gets a drawing made for it:

- "seal", from 128 px up: the whole seal, with lines thicker than in the art;
- "medium", from 40 to 127 px: one thick ring instead of the rings and dots,
  and a bigger "E" with a thicker sword;
- "small", up to 39 px: a bolder "E" whose straight edges sit on the pixel
  grid, without the details that would be a blur.

The lettering under the logo is traced from `logo.png` with potrace and kept
in `source/lettering.json`, so only a new lettering needs potrace.

The generated files live in `erethea/branding/` and are committed, so building
the engine never needs this script. Run it again only when the logo changes:

    pip install pillow numpy
    python erethea/tools/make_branding.py
    prek run svgo --files erethea/branding/*.svg   # Same SVG optimization as the CI.
    python erethea/tools/rebrand.py                # Copy the new files into the engine.

Rasterizing the SVGs needs Node.js with Playwright and Chromium
(`npm install playwright && npx playwright install chromium`). After changing
the lettering in `logo.png`, add `--retrace` (it needs potrace:
`sudo apt install potrace`, `brew install potrace` or `choco install potrace`).
"""

from __future__ import annotations

import json
import math
import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRANDING = ROOT / "erethea" / "branding"
SOURCE = BRANDING / "source"
LETTERING = SOURCE / "lettering.json"
RASTERIZE_JS = Path(__file__).resolve().parent / "rasterize.mjs"

# Brand colors, taken from the art.
INK = "#0b0b10"
CREAM = "#efe6d2"
TEXT = "#e0e0e0"  # Lettering inside the editor: its light theme turns this color dark gray.

# The emblem is drawn in a 1024x1024 box, as in emblem.png.
EMBLEM_SIZE = 1024
CENTER = 512.0
# The crescent is the part of one circle outside another; its tips are where
# the two circles meet, and in the art they end in short vertical strokes.
CRESCENT_OUTER = (540.0, 295.0)  # Center x and radius (center y is CENTER).
CRESCENT_INNER = (610.0, 245.0)
# The sword, from left to right: the pommel, the grip, the guard and the blade.
POMMEL_X = 192.0
GUARD_LEFT, GUARD_RIGHT = 434.0, 461.0
BLADE_SHOULDER, BLADE_TIP = 752.0, 840.0
FULLER = (478.0, 704.0)  # The groove along the blade.

# Where things are in logo.png (2048x2360): the emblem, and the "ERETHEA"
# lettering over the "ENGINE" line.
LOGO_EMBLEM = (280, 96, 1767, 1583)
LOGO_WORD_ROWS = (1790, 2040)
LOGO_TEXT_ROWS = (1790, 2230)

# Sizes in pixels from which each drawing is used.
MEDIUM_FROM = 40
SEAL_FROM = 128

# Godot's boot splash background, Color(0.14, 0.14, 0.14).
SPLASH_BACKGROUND = "#242424"
# Inno Setup wizard images for 100%, 150% and 200% screen scaling: the emblem
# in the corner of every page, and the full logo beside the last page.
INSTALLER_SMALL_SIZES = [(55, 58), (83, 80), (110, 106)]
INSTALLER_LARGE_SIZES = [(164, 314), (328, 628)]
# Sizes in the executable's icons: Windows picks the one made for each place
# (16 in the title bar, 24 to 48 in the taskbar and on the desktop at 100% to
# 200% screen scaling, 256 for extra large icons) instead of shrinking a big one.
ICO_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]


def num(value: float) -> str:
    text = f"{value:.2f}".rstrip("0").rstrip(".")
    return "0" if text == "-0" else text


def detail_for(pixels: float) -> str:
    if pixels >= SEAL_FROM:
        return "seal"
    if pixels >= MEDIUM_FROM:
        return "medium"
    return "small"


def emblem(x: float, y: float, size: float, detail: str | None = None, inverted: bool = False) -> str:
    """The emblem at (x, y), `size` pixels wide, drawn for that size unless `detail` says otherwise.

    `inverted` is the light disc for dark backgrounds."""
    detail = detail or detail_for(size)
    disc, ink = (CREAM, INK) if inverted else (INK, CREAM)
    scale = size / EMBLEM_SIZE
    small = detail == "small"
    tiny = small and size <= 24

    # Per drawing: the scale of the "E", the outer margin and ring width, and
    # how much thicker the strokes are than in the art.
    if detail == "seal":
        k, margin, ring, bold, sword_bold = 1.0, 22.0, 20.0, 0.0, 6.0
    elif detail == "medium":
        k, margin, ring, bold, sword_bold = 1.12, 16.0, 52.0, 0.0, 14.0
    elif tiny:
        k, margin, ring, bold, sword_bold = 1.2, 0.0, 80.0, 34.0, 34.0
    else:
        k, margin, ring, bold, sword_bold = 1.18, 0.0, 72.0, 24.0, 24.0

    if small:
        # Half a pixel of the dark disc around the ring, so the edge shows on light backgrounds too.
        margin = 0.5 / scale

    def grow(v: float) -> float:
        """Scale the "E" about the center."""
        return CENTER + (v - CENTER) * k

    def snap(v: float, origin: float) -> float:
        """In small icons, move a straight edge onto the pixel grid, so it is crisp."""
        if not small:
            return v
        return (round(origin + v * scale) - origin) / scale

    pixel = 1 / scale
    parts = [f'<circle cx="{num(CENTER)}" cy="{num(CENTER)}" r="{num(CENTER)}" fill="{disc}"/>']
    parts.append(
        f'<circle cx="{num(CENTER)}" cy="{num(CENTER)}" r="{num(CENTER - margin - ring / 2)}" fill="none" '
        f'stroke="{ink}" stroke-width="{num(ring)}"/>'
    )
    if detail == "seal":
        # A row of dots every 6 degrees, with a gap for the cross at the top.
        dots_radius = CENTER - margin - ring - 32
        for i in range(60):
            if i in (59, 0, 1):
                continue
            angle = math.radians(i * 6)
            parts.append(
                f'<circle cx="{num(CENTER + dots_radius * math.sin(angle))}" '
                f'cy="{num(CENTER - dots_radius * math.cos(angle))}" r="10" fill="{ink}"/>'
            )
        # The cross pattée: arm length, half width at the ends and at the center.
        cy = CENTER - dots_radius
        arm, end, waist = 27, 13, 6
        points = [
            (-end, -arm),
            (end, -arm),
            (waist, -waist),
            (arm, -end),
            (arm, end),
            (waist, waist),
            (end, arm),
            (-end, arm),
            (-waist, waist),
            (-arm, end),
            (-arm, -end),
            (-waist, -waist),
        ]
        parts.append(
            f'<path fill="{ink}" d="M' + "L".join(f"{num(CENTER + px)} {num(cy + py)}" for px, py in points) + 'Z"/>'
        )
        parts.append(
            f'<circle cx="{num(CENTER)}" cy="{num(CENTER)}" r="{num(dots_radius - 34)}" fill="none" '
            f'stroke="{ink}" stroke-width="10"/>'
        )

    # The crescent.
    outer_x, outer_r = CRESCENT_OUTER
    inner_x, inner_r = CRESCENT_INNER[0] + bold * 0.6, CRESCENT_INNER[1] - bold * 0.4
    d = inner_x - outer_x
    a = (outer_r * outer_r - inner_r * inner_r + d * d) / (2 * d)
    h = math.sqrt(outer_r * outer_r - a * a)
    tip_x = outer_x + a
    top = (grow(tip_x), grow(CENTER - h))
    bottom = (grow(tip_x), grow(CENTER + h))
    parts.append(
        f'<path fill="{ink}" d="M{num(top[0])} {num(top[1])}'
        f"A{num(outer_r * k)} {num(outer_r * k)} 0 1 0 {num(bottom[0])} {num(bottom[1])}"
        f'A{num(inner_r * k)} {num(inner_r * k)} 0 1 1 {num(top[0])} {num(top[1])}Z"/>'
    )
    if not tiny:
        # The tips end in short vertical strokes, which make the "C" an "E".
        width = 30 + bold * 0.3
        for side in (-1, 1):
            y0 = CENTER + side * (h + 8)
            y1 = CENTER + side * (h - 110 - bold)
            serif = [
                (tip_x - 4, y0),
                (tip_x + width, y0 + side * 10),
                (tip_x + width * 0.62, y1),
                (tip_x + width * 0.3, y1),
            ]
            parts.append(
                f'<path fill="{ink}" d="M' + "L".join(f"{num(grow(px))} {num(grow(py))}" for px, py in serif) + 'Z"/>'
            )

    # The sword.
    def band(height: float) -> tuple[float, float]:
        """Top and bottom of a horizontal stroke centered on the emblem, at least a pixel thick."""
        upper = snap(CENTER - height * k / 2, y)
        lower = snap(CENTER + height * k / 2, y)
        if small and lower - upper < pixel:
            upper = snap(CENTER - pixel / 2 + 0.001, y)
            lower = upper + pixel
        return upper, lower

    guard_left = snap(grow(GUARD_LEFT - sword_bold * 0.3), x)
    guard_right = snap(grow(GUARD_RIGHT + sword_bold * 0.3), x)
    if small and guard_right - guard_left < pixel:
        guard_right = guard_left + pixel
    grip_top, grip_bottom = band(34 + sword_bold * 0.5)
    pommel_x = grow(POMMEL_X)
    parts.append(
        f'<path fill="{ink}" d="M{num(pommel_x)} {num(grip_top)}H{num(guard_left)}V{num(grip_bottom)}H{num(pommel_x)}Z"/>'
    )
    blade_top, blade_bottom = band(64 + sword_bold)
    edge = (48 + sword_bold) * k / 2
    shoulder, tip = grow(BLADE_SHOULDER), grow(BLADE_TIP)
    parts.append(
        f'<path fill="{ink}" d="M{num(guard_right)} {num(blade_top)}L{num(shoulder)} {num(CENTER - edge)}'
        f"L{num(tip)} {num(CENTER)}L{num(shoulder)} {num(CENTER + edge)}L{num(guard_right)} {num(blade_bottom)}"
        'Z"/>'
    )
    if detail == "seal":
        parts.append(
            f'<rect width="{num((FULLER[1] - FULLER[0]) * k)}" height="{num(8 * k)}" x="{num(grow(FULLER[0]))}" '
            f'y="{num(CENTER - 4 * k)}" fill="{disc}" rx="{num(4 * k)}"/>'
        )
    guard_half = 100 * (0.75 if tiny else 0.8 if small else 1.0) * k
    middle = (guard_left + guard_right) / 2
    point = (guard_right - guard_left) * 0.6
    g0, g1 = CENTER - guard_half, CENTER + guard_half
    parts.append(
        f'<path fill="{ink}" d="M{num(guard_left)} {num(g0 + point)}L{num(middle)} {num(g0)}'
        f"L{num(guard_right)} {num(g0 + point)}V{num(g1 - point)}L{num(middle)} {num(g1)}"
        f'L{num(guard_left)} {num(g1 - point)}Z"/>'
    )
    if small and not tiny:
        parts.append(f'<circle cx="{num(pommel_x)}" cy="{num(CENTER)}" r="{num((40 + bold * 0.3) * k)}" fill="{ink}"/>')
    elif not small:
        parts.append(
            f'<circle cx="{num(pommel_x)}" cy="{num(CENTER)}" r="{num((36 + sword_bold * 0.3) * k)}" fill="{ink}"/>'
        )
        parts.append(f'<circle cx="{num(pommel_x)}" cy="{num(CENTER)}" r="{num(12 * k)}" fill="{disc}"/>')

    return f'<g transform="translate({num(x)} {num(y)})scale({scale:g})">' + "".join(parts) + "</g>"


@dataclass
class Shape:
    """Traced path data, in the potrace units of its source image, and its box in source pixels."""

    path: str
    image_height: int
    left: float
    top: float
    right: float
    bottom: float

    @property
    def width(self) -> float:
        return self.right - self.left

    @property
    def height(self) -> float:
        return self.bottom - self.top

    def place(self, x: float, y: float, height: float, color: str) -> tuple[str, float]:
        """Draw the shape with its top left corner at (x, y), `height` pixels tall. Return it and its width."""
        k = height / self.height
        transform = (
            f"translate({x:g} {y:g})scale({k:g})translate({-self.left:g} {-self.top:g})"
            f"translate(0 {self.image_height})scale(.1 -.1)"
        )
        return f'<path fill="{color}" transform="{transform}" d="{self.path}"/>', self.width * k


def trace(mask, image_height: int) -> Shape:
    """Trace a boolean mask (True where the shape is) with potrace."""
    import numpy as np
    from PIL import Image

    ys, xs = np.nonzero(mask)
    with tempfile.TemporaryDirectory() as folder:
        bitmap = Path(folder) / "mask.pbm"
        vector = Path(folder) / "mask.svg"
        Image.fromarray(np.where(mask, 0, 255).astype(np.uint8)).convert("1").save(bitmap)
        subprocess.run(
            [
                "potrace",
                str(bitmap),
                "--svg",
                "--flat",
                "--turdsize",
                "4",
                "--alphamax",
                "1.0",
                "--opttolerance",
                "0.3",
                "--output",
                str(vector),
            ],
            check=True,
        )
        text = vector.read_text(encoding="utf-8")
    found = re.search(r'<path d="([^"]+)"', text)
    if found is None:
        raise RuntimeError("potrace wrote no path")
    path = " ".join(found.group(1).split())
    return Shape(path, mask.shape[0], float(xs.min()), float(ys.min()), float(xs.max() + 1), float(ys.max() + 1))


def retrace_lettering() -> None:
    import numpy as np
    from PIL import Image

    logo = np.array(Image.open(SOURCE / "logo.png").convert("RGBA")).astype(int)
    lettering = (logo[..., 0] < 128) & (logo[..., 3] > 128)
    logo_rows = np.indices(lettering.shape)[0]

    def rows_between(first: int, last: int):
        return lettering & (logo_rows >= first) & (logo_rows < last)

    shapes = {
        "word": trace(rows_between(*LOGO_WORD_ROWS), lettering.shape[0]),
        "text": trace(rows_between(*LOGO_TEXT_ROWS), lettering.shape[0]),
    }
    data = {name: shape.__dict__ for name, shape in shapes.items()}
    LETTERING.write_text(json.dumps(data, indent="\t") + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {LETTERING.relative_to(ROOT).as_posix()}")


def load_lettering() -> dict[str, Shape]:
    data = json.loads(LETTERING.read_text(encoding="utf-8"))
    return {name: Shape(**values) for name, values in data.items()}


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


def vertical_logo(
    lettering: dict[str, Shape], x: float, y: float, height: float, dark_background: bool
) -> tuple[str, float]:
    """The logo as in logo.png: the emblem over the lettering. Return it and its width."""
    left, top, right, _ = LOGO_EMBLEM
    text = lettering["text"]
    k = height / (text.bottom - top)
    letters, _ = text.place(
        x + (text.left - left) * k, y + (text.top - top) * k, text.height * k, CREAM if dark_background else INK
    )
    size = (right - left) * k
    return emblem(x, y, size, "seal", inverted=dark_background) + letters, size


def build_svgs(lettering: dict[str, Shape]) -> dict[str, str]:
    files: dict[str, str] = {}

    # App icon, also the default icon of new projects. The project manager
    # shows it at 64 px (more with a bigger editor scale) and games show it in
    # the taskbar, so it is the medium drawing.
    files["icon.svg"] = svg(128, 128, emblem(0, 0, 128, "medium"))
    files["icon_console.svg"] = svg(128, 128, emblem(0, 0, 128, "medium") + console_badge(128))

    # 16x16 icon for the editor's "About" menu entry.
    files["editor_icon_16.svg"] = svg(16, 16, emblem(0, 0, 16))

    # Logo for the About dialog and credits (replaces editor/icons/Logo.svg):
    # the emblem beside the lettering, to fit where Godot's logo was.
    letters, width = lettering["text"].place(70, 10, 44, TEXT)
    files["logo.svg"] = svg(round(70 + width + 4), 64, emblem(4, 4, 56) + letters)

    # Project manager title bar logo (replaces editor/icons/TitleBarLogo.svg).
    word, width = lettering["word"].place(26, 7, 10, TEXT)
    files["title_bar_logo.svg"] = svg(round(26 + width + 2), 24, emblem(2, 2, 20) + word)

    # Boot splash, on the engine's dark gray: the logo for dark backgrounds,
    # centered on a transparent 800x600 canvas.
    _, width = vertical_logo(lettering, 0, 0, 460, True)
    body, _ = vertical_logo(lettering, (800 - width) / 2, 70, 460, True)
    files["splash.svg"] = svg(800, 600, body)

    # The README's logo, for GitHub's light and dark themes.
    for name, dark in (("logo_vertical.svg", False), ("logo_vertical_dark.svg", True)):
        body, width = vertical_logo(lettering, 0, 0, 360, dark)
        files[name] = svg(round(width), 360, body)
    return files


def installer_images(lettering: dict[str, Shape]) -> dict[str, tuple[int, int, str]]:
    """The installer's wizard images (size and SVG), by BMP file name. They are only rasterized."""
    files: dict[str, tuple[int, int, str]] = {}
    for w, h in INSTALLER_SMALL_SIZES:
        size = min(w, h)
        files[f"installer_small_{w}x{h}.bmp"] = (w, h, svg(w, h, emblem((w - size) / 2, (h - size) / 2, size)))
    for w, h in INSTALLER_LARGE_SIZES:
        logo_height = w * 1.1
        _, logo_width = vertical_logo(lettering, 0, 0, logo_height, True)
        body, _ = vertical_logo(lettering, (w - logo_width) / 2, (h - logo_height) / 2, logo_height, True)
        files[f"installer_large_{w}x{h}.bmp"] = (
            w,
            h,
            svg(w, h, f'<rect width="{w}" height="{h}" fill="{SPLASH_BACKGROUND}"/>' + body),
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
    if "--retrace" in sys.argv[1:]:
        retrace_lettering()
    lettering = load_lettering()
    BRANDING.mkdir(parents=True, exist_ok=True)
    for name, content in build_svgs(lettering).items():
        (BRANDING / name).write_text(content, encoding="utf-8", newline="\n")
        print(f"wrote erethea/branding/{name}")

    tmp = BRANDING / ".raster"
    tmp.mkdir(exist_ok=True)
    jobs = [
        (BRANDING / "icon.svg", BRANDING / "app_icon.png", 128, 128),
        (BRANDING / "splash.svg", BRANDING / "splash.png", 800, 600),
    ]
    (tmp / "icon_256.svg").write_text(svg(256, 256, emblem(0, 0, 256)), encoding="utf-8")
    jobs.append((tmp / "icon_256.svg", BRANDING / "icon_256.png", 256, 256))
    installer = installer_images(lettering)
    for bmp, (w, h, content) in installer.items():
        (tmp / f"{bmp}.svg").write_text(content, encoding="utf-8")
        jobs.append((tmp / f"{bmp}.svg", tmp / f"{bmp}.png", w, h))
    # Each icon size is drawn for that size.
    for size in ICO_SIZES:
        (tmp / f"icon_{size}.svg").write_text(svg(size, size, emblem(0, 0, size)), encoding="utf-8")
        (tmp / f"console_{size}.svg").write_text(
            svg(size, size, emblem(0, 0, size) + console_badge(size)), encoding="utf-8"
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
