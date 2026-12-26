#!/usr/bin/env python3
# license:BSD-3-Clause
"""Draw the title's icon and the picture behind it on the home screen.

    make_art.py <Edge or Chrome>

Writes tools/title/sce_sys/icon0.png (512x512) and pic0.dds / pic1.dds
(3840x2160, BC7_UNORM without mipmaps, the only format the console shows).
Needs Pillow.
"""

import concurrent.futures
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

from PIL import Image

OUT = pathlib.Path(__file__).resolve().parent / "title" / "sce_sys"

DEFS = """<defs>
<linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#071a33"/><stop offset=".6" stop-color="#0f4a66"/><stop offset="1" stop-color="#04101f"/></linearGradient>
<linearGradient id="side" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#ff9a3d"/><stop offset="1" stop-color="#c33a2c"/></linearGradient>
<linearGradient id="front" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#323a52"/><stop offset="1" stop-color="#151a29"/></linearGradient>
<linearGradient id="tube" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0d3b4a"/><stop offset="1" stop-color="#062029"/></linearGradient>
<linearGradient id="sign" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff0a8"/><stop offset="1" stop-color="#ffb52e"/></linearGradient>
<radialGradient id="halo"><stop offset="0" stop-color="#3fe0d0" stop-opacity=".55"/><stop offset="1" stop-color="#3fe0d0" stop-opacity="0"/></radialGradient>
<filter id="soft" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="10"/></filter>
</defs>"""

# a machine of nobody's, 300 wide and 420 high, with a game of nobody's on it
ROCKET = ["0001000", "0011100", "0011100", "0111110", "1111111", "1101011", "1000001"]


def cabinet():
    parts = ['<ellipse cx="150" cy="416" rx="150" ry="16" fill="#000" opacity=".6" filter="url(#soft)"/>',
             '<path d="M30 0H270L282 70L262 214L292 262V412H8V262L38 214L18 70z" fill="url(#side)" stroke="#ffd9a0" stroke-opacity=".6" stroke-width="3" stroke-linejoin="round"/>',
             '<rect x="44" y="14" width="212" height="50" rx="8" fill="url(#sign)"/>',
             '<path d="M46 78H254L240 214H60z" fill="url(#front)"/>',
             '<rect x="70" y="90" width="160" height="112" rx="12" fill="url(#tube)" stroke="#05080f" stroke-width="6"/>',
             '<path d="M44 222H256L280 264H20z" fill="#262d42"/>',
             '<rect x="30" y="270" width="240" height="136" rx="6" fill="url(#front)"/>',
             '<rect x="120" y="300" width="60" height="76" rx="6" fill="#0b0e18" stroke="#4a5470" stroke-width="3"/>',
             '<rect x="132" y="316" width="8" height="24" rx="3" fill="#ffb52e"/><rect x="160" y="316" width="8" height="24" rx="3" fill="#ffb52e"/>']
    for i, x in enumerate(range(64, 240, 22)):
        parts.append(f'<circle cx="{x}" cy="39" r="7" fill="{("#e2463f", "#0f7a86")[i % 2]}"/>')
    for row, line in enumerate(ROCKET):
        for column, on in enumerate(line):
            if on == "1":
                parts.append(f'<rect x="{129 + column * 6}" y="{152 + row * 6}" width="6" height="6" fill="#ffe27a"/>')
    for x, y, color in ((92, 108, "#ff6f91"), (122, 108, "#ff6f91"), (152, 108, "#ff6f91"), (182, 108, "#ff6f91"), (107, 126, "#6ff0c0"), (137, 126, "#6ff0c0"), (167, 126, "#6ff0c0")):
        parts.append(f'<path d="M{x} {y}h18v6h-4v5h-4v-5h-2v5h-4v-5h-4z" fill="{color}"/>')
    parts.append('<rect x="149" y="140" width="3" height="9" fill="#fff"/>')
    parts.append('<path d="M96 246L88 226" stroke="#c9d2e6" stroke-width="6" stroke-linecap="round"/><circle cx="86" cy="220" r="12" fill="#e2463f"/><circle cx="82" cy="216" r="4" fill="#fff" opacity=".6"/>')
    for x, y, color in ((152, 236, "#ffc42e"), (182, 232, "#38b26c"), (212, 236, "#3f9be0"), (158, 254, "#e2463f"), (190, 250, "#ffffff"), (222, 254, "#ffc42e")):
        parts.append(f'<ellipse cx="{x}" cy="{y + 2}" rx="10" ry="6" fill="#05080f"/><ellipse cx="{x}" cy="{y}" rx="10" ry="6" fill="{color}"/>')
    return "".join(parts)


def floor(width, height, top, middle):
    parts = [f'<rect x="0" y="{top}" width="{width}" height="{height - top}" fill="#04131f"/>']
    for i in range(-16, 17):
        parts.append(f'<line x1="{middle + i * width / 26}" y1="{top}" x2="{middle + i * width / 5}" y2="{height}" stroke="#3fe0d0" stroke-opacity=".35" stroke-width="{width / 500}"/>')
    for t in (0, .05, .14, .29, .5, .78):
        parts.append(f'<line x1="0" y1="{top + (height - top) * t}" x2="{width}" y2="{top + (height - top) * t}" stroke="#3fe0d0" stroke-opacity=".35" stroke-width="{width / 500}"/>')
    return "".join(parts)


def page(width, height, body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}">{DEFS}<rect width="{width}" height="{height}" fill="url(#sky)"/>{body}</svg>'


ICON = page(512, 512, floor(512, 512, 400, 256) + '<ellipse cx="256" cy="250" rx="300" ry="250" fill="url(#halo)"/><g transform="translate(91 28) scale(1.1)">' + cabinet() + "</g>")
FONT = 'font-family="Segoe UI, Roboto, sans-serif"'
WALL = page(1920, 1080, floor(1920, 1080, 800, 1430) + '<ellipse cx="1430" cy="520" rx="800" ry="560" fill="url(#halo)"/><g transform="translate(1130 90) scale(2)">' + cabinet() + "</g>"
            + f'<text x="110" y="500" {FONT} font-size="104" font-weight="700" fill="#f2f8ff">ProsperoArcade</text>'
            + f'<text x="116" y="566" {FONT} font-size="38" fill="#8fd6d6">An unofficial port of MAME for PlayStation 5</text>')


WEIGHTS = (0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64)


def block(colours):
    """Mode 6: one line through the sixteen colours, and sixteen steps on it."""
    low = [min(c[k] for c in colours) for k in range(3)]
    high = [max(c[k] for c in colours) for k in range(3)]
    # each channel goes up or down with the one that changes most
    main = max(range(3), key=lambda k: high[k] - low[k])
    middle = [sum(c[k] for c in colours) / 16 for k in range(3)]
    ends = [low[:], high[:]]
    for k in range(3):
        if sum((c[k] - middle[k]) * (c[main] - middle[main]) for c in colours) < 0:
            ends[0][k], ends[1][k] = high[k], low[k]
    # seven bits a channel and one more they share, which is 1 for alpha's sake
    first, second = ([max(0, min(127, round((v - 1) / 2))) for v in end] for end in ends)
    a, b = ([v * 2 + 1 for v in end] for end in (first, second))
    along = [b[k] - a[k] for k in range(3)]
    length = sum(v * v for v in along)
    index = []
    for c in colours:
        t = sum((c[k] - a[k]) * along[k] for k in range(3)) / length * 64 if length else 0
        index.append(min(range(16), key=lambda i: abs(WEIGHTS[i] - t)))
    # the first index has its high bit left out: turn the line round if set
    if index[0] >= 8:
        first, second, index = second, first, [15 - i for i in index]
    value, at = 1 << 6, 7
    for k in range(3):
        for end in (first, second):
            value |= end[k] << at
            at += 7
    value |= (127 | 127 << 7 | 3 << 14) << at
    at += 16
    for i, step in enumerate(index):
        value |= step << at
        at += 4 if i else 3
    return value.to_bytes(16, "little")


def strip(work):
    width, rows = work
    known, out = {}, []
    for top in range(0, len(rows) // (width * 3), 4):
        lines = [rows[(top + y) * width * 3:(top + y + 1) * width * 3] for y in range(4)]
        for x in range(0, width * 3, 12):
            cell = b"".join(line[x:x + 12] for line in lines)
            if cell not in known:
                known[cell] = block([tuple(cell[i:i + 3]) for i in range(0, 48, 3)])
            out.append(known[cell])
    return b"".join(out)


def bc7(image):
    width, height = image.size
    data, step = image.tobytes(), width * 3 * 40
    with concurrent.futures.ProcessPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        data = b"".join(pool.map(strip, ((width, data[at:at + step]) for at in range(0, len(data), step))))
    header = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, height, width, len(data), 1, 1)
    header += struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    return header + struct.pack("<5I", 98, 3, 0, 1, 0) + data      # DXGI_FORMAT_BC7_UNORM, a flat texture


def render(browser, svg, width, height, scale):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        folder = pathlib.Path(folder)
        (folder / "page.html").write_text(f'<body style="margin:0;background:#000;overflow:hidden">{svg}</body>', encoding="utf-8")
        # some rows below what is wanted: the last ones can be left black
        subprocess.run([browser, "--headless", "--disable-gpu", "--no-first-run", f"--user-data-dir={folder / 'profile'}", "--hide-scrollbars", f"--force-device-scale-factor={scale}",
                        f"--window-size={width},{height + 120}", f"--screenshot={folder / 'page.png'}", (folder / "page.html").as_uri()], check=True, capture_output=True, timeout=60)
        return Image.open(folder / "page.png").convert("RGB").crop((0, 0, width * scale, height * scale))


if __name__ == "__main__":
    render(sys.argv[1], ICON, 512, 512, 1).save(OUT / "icon0.png")
    wall = bc7(render(sys.argv[1], WALL, 1920, 1080, 2))
    for name in ("pic0.dds", "pic1.dds"):
        (OUT / name).write_bytes(wall)
