"""Generuje ikonę Minlaunchera: pikselowe fioletowe smocze jajko na przezroczystym tle.

Wynik: assets/minilauncher.svg (ikona w oknie i w zasobach Qt),
assets/minlaucher.ico (ikona pliku .exe i instalatora), assets/icon-preview.png.
Uruchomienie: python tools/make_icon.py  (wymaga Pillow)
"""
import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
N = 24  # siatka pikseli

PALETTE = {
    "o": (22, 8, 34),      # obrys
    "1": (48, 16, 74),     # najciemniejszy fiolet
    "2": (78, 28, 118),
    "3": (112, 44, 166),
    "4": (148, 72, 210),
    "5": (190, 122, 240),  # blik
    "6": (236, 206, 255),  # najjaśniejszy blik
    "k": (26, 10, 40),     # ciemne plamki na skorupie
    "s": (226, 190, 255),  # iskierki obok jajka
}


def egg_inside(x, y):
    """Kształt jajka: węższe u góry, szersze u dołu."""
    cx, top, bottom = 11.5, 1.5, 22.5
    h = bottom - top
    t = (y - top) / h  # 0 = czubek, 1 = spód
    if t < 0 or t > 1:
        return False
    # promień zależny od wysokości: profil jajka
    r = 8.6 * math.sqrt(max(0.0, 1 - (2 * t - 1) ** 2)) * (0.78 + 0.30 * t)
    if r < 1.6:
        return False  # bez pojedynczych pikseli na czubku i spodzie
    return abs(x - cx) <= r


def build():
    grid = [["." for _ in range(N)] for _ in range(N)]
    inside = [[egg_inside(x + 0.5, y + 0.5) for x in range(N)] for y in range(N)]
    for y in range(N):
        for x in range(N):
            if not inside[y][x]:
                continue
            # światło z lewej góry
            nx = (x + 0.5 - 11.5) / 8.6
            ny = (y + 0.5 - 13.0) / 10.5
            light = 0.55 - 0.75 * nx - 0.45 * ny - 0.35 * (nx * nx + ny * ny)
            if light > 0.95:
                c = "5"
            elif light > 0.6:
                c = "4"
            elif light > 0.15:
                c = "3"
            elif light > -0.35:
                c = "2"
            else:
                c = "1"
            grid[y][x] = c
    # blik w lewym górnym rogu
    for x, y in [(8, 4), (7, 5), (8, 5), (6, 6), (7, 6), (6, 7), (5, 8), (5, 9)]:
        if inside[y][x]:
            grid[y][x] = "5"
    for x, y in [(8, 4), (7, 5), (6, 6)]:
        if inside[y][x]:
            grid[y][x] = "6"
    # ciemne plamki jak na smoczym jajku
    for x, y in [(13, 4), (10, 9), (15, 8), (16, 13), (9, 14), (12, 17),
                 (17, 18), (8, 19), (14, 21), (12, 11), (5, 15), (18, 15)]:
        if inside[y][x] and grid[y][x] not in "56":
            grid[y][x] = "k"
    # obrys dookoła
    for y in range(N):
        for x in range(N):
            if inside[y][x]:
                continue
            if any(0 <= x + dx < N and 0 <= y + dy < N and inside[y + dy][x + dx]
                   for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                grid[y][x] = "o"
    # iskierki (cząsteczki jak przy portalu Endu)
    for x, y in [(21, 3), (20, 4), (21, 4), (22, 4), (21, 5), (1, 19), (2, 10)]:
        if grid[y][x] == ".":
            grid[y][x] = "s"
    return grid


def write_svg(grid, path):
    rects = []
    for y, row in enumerate(grid):
        x = 0
        while x < N:
            c = row[x]
            if c == ".":
                x += 1
                continue
            start = x
            while x < N and row[x] == c:
                x += 1
            r, g, b = PALETTE[c]
            rects.append(f'<rect x="{start}" y="{y}" width="{x - start}" height="1" '
                         f'fill="#{r:02x}{g:02x}{b:02x}"/>')
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {N} {N}" '
           f'shape-rendering="crispEdges">\n  ' + "\n  ".join(rects) + "\n</svg>\n")
    path.write_text(svg, encoding="utf-8")


def to_image(grid):
    img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    for y, row in enumerate(grid):
        for x, c in enumerate(row):
            if c != ".":
                img.putpixel((x, y), PALETTE[c] + (255,))
    return img


def main():
    grid = build()
    write_svg(grid, ROOT / "assets" / "minilauncher.svg")
    base = to_image(grid)
    big = base.resize((256, 256), Image.NEAREST)
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    big.save(ROOT / "assets" / "minlaucher.ico", sizes=sizes)
    base.resize((384, 384), Image.NEAREST).save(ROOT / "assets" / "icon-preview.png")
    print("OK")


if __name__ == "__main__":
    main()
