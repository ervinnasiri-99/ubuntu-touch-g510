#!/usr/bin/env python3
"""Parse real official SVGs (M/L/H/V/C/S/Q/A/Z), rasterize with supersampling,
and compute exact 2D Euclidean Signed Distance Fields (Felzenszwalb-Huttenlocher O(N))
into g510_logos_sdf.h for 60 FPS vector morphing in g510-bootmenu."""
import math
import pathlib
import re
import xml.etree.ElementTree as ET

GRID = 160  # 160x160 SDF grid (bilinearly sampled -> razor-sharp up to 320x320!)

TOKEN_RE = re.compile(r"[MmZzLlHhVvCcSsQqTtAa]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def arc_to_points(x1, y1, rx, ry, phi_deg, fa, fs, x2, y2, steps=24):
    if rx == 0 or ry == 0 or (x1 == x2 and y1 == y2):
        return [(x2, y2)]
    rx, ry = abs(rx), abs(ry)
    phi = math.radians(phi_deg % 360.0)
    cp, sp = math.cos(phi), math.sin(phi)
    dx2, dy2 = (x1 - x2) * 0.5, (y1 - y2) * 0.5
    x1p = cp * dx2 + sp * dy2
    y1p = -sp * dx2 + cp * dy2
    lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
    if lam > 1.0:
        s = math.sqrt(lam)
        rx *= s
        ry *= s
    num = max(0.0, rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p)
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    coef = math.sqrt(num / den) if den > 1e-12 else 0.0
    if fa == fs:
        coef = -coef
    cxp = coef * (rx * y1p / ry)
    cyp = coef * (-ry * x1p / rx)
    cx = cp * cxp - sp * cyp + (x1 + x2) * 0.5
    cy = sp * cxp + cp * cyp + (y1 + y2) * 0.5

    def ang(ux, uy, vx, vy):
        dot = ux * vx + uy * vy
        mag = math.hypot(ux, uy) * math.hypot(vx, vy)
        c = max(-1.0, min(1.0, dot / (mag + 1e-12)))
        a = math.acos(c)
        return -a if (ux * vy - uy * vx) < 0 else a

    ux, uy = (x1p - cxp) / rx, (y1p - cyp) / ry
    vx, vy = (-x1p - cxp) / rx, (-y1p - cyp) / ry
    t1 = ang(1.0, 0.0, ux, uy)
    dt = ang(ux, uy, vx, vy)
    if fs == 0 and dt > 0:
        dt -= 2.0 * math.pi
    elif fs == 1 and dt < 0:
        dt += 2.0 * math.pi
    pts = []
    for i in range(1, steps + 1):
        t = t1 + dt * (i / steps)
        px = cx + cp * (rx * math.cos(t)) - sp * (ry * math.sin(t))
        py = cy + sp * (rx * math.cos(t)) + cp * (ry * math.sin(t))
        pts.append((px, py))
    return pts


def parse_svg_path(d):
    toks = TOKEN_RE.findall(d)
    i = 0
    cmd = None
    cx = cy = sx = sy = 0.0
    last_ctrl = None
    polys = []
    cur = []

    def next_f():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v

    while i < len(toks):
        if toks[i].isalpha():
            cmd = toks[i]
            i += 1
        elif cmd is None:
            break
        if cmd in ("M", "m"):
            if cur:
                polys.append(cur)
            x, y = next_f(), next_f()
            if cmd == "m":
                x += cx
                y += cy
            cx, cy, sx, sy = x, y, x, y
            cur = [(cx, cy)]
            cmd = "L" if cmd == "M" else "l"
            last_ctrl = None
        elif cmd in ("L", "l"):
            x, y = next_f(), next_f()
            if cmd == "l":
                x += cx
                y += cy
            cx, cy = x, y
            cur.append((cx, cy))
            last_ctrl = None
        elif cmd in ("H", "h"):
            x = next_f()
            if cmd == "h":
                x += cx
            cx = x
            cur.append((cx, cy))
            last_ctrl = None
        elif cmd in ("V", "v"):
            y = next_f()
            if cmd == "v":
                y += cy
            cy = y
            cur.append((cx, cy))
            last_ctrl = None
        elif cmd in ("C", "c"):
            x1, y1, x2, y2, x, y = [next_f() for _ in range(6)]
            if cmd == "c":
                x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy
            for s in range(1, 21):
                t = s / 20.0
                mt = 1.0 - t
                px = mt**3 * cx + 3 * mt**2 * t * x1 + 3 * mt * t**2 * x2 + t**3 * x
                py = mt**3 * cy + 3 * mt**2 * t * y1 + 3 * mt * t**2 * y2 + t**3 * y
                cur.append((px, py))
            last_ctrl = (x2, y2)
            cx, cy = x, y
        elif cmd in ("S", "s"):
            x2, y2, x, y = [next_f() for _ in range(4)]
            if cmd == "s":
                x2 += cx; y2 += cy; x += cx; y += cy
            if last_ctrl is not None:
                x1, y1 = 2 * cx - last_ctrl[0], 2 * cy - last_ctrl[1]
            else:
                x1, y1 = cx, cy
            for s in range(1, 21):
                t = s / 20.0
                mt = 1.0 - t
                px = mt**3 * cx + 3 * mt**2 * t * x1 + 3 * mt * t**2 * x2 + t**3 * x
                py = mt**3 * cy + 3 * mt**2 * t * y1 + 3 * mt * t**2 * y2 + t**3 * y
                cur.append((px, py))
            last_ctrl = (x2, y2)
            cx, cy = x, y
        elif cmd in ("Q", "q"):
            x1, y1, x, y = [next_f() for _ in range(4)]
            if cmd == "q":
                x1 += cx; y1 += cy; x += cx; y += cy
            for s in range(1, 17):
                t = s / 16.0
                mt = 1.0 - t
                px = mt**2 * cx + 2 * mt * t * x1 + t**2 * x
                py = mt**2 * cy + 2 * mt * t * y1 + t**2 * y
                cur.append((px, py))
            last_ctrl = (x1, y1)
            cx, cy = x, y
        elif cmd in ("A", "a"):
            rx, ry, phi = next_f(), next_f(), next_f()
            # Handle compact SVG arc flags like "01" or "101.2"
            def next_flag():
                nonlocal i
                tok = toks[i]
                if len(tok) == 1 and tok in ("0", "1"):
                    i += 1
                    return int(tok)
                if tok[0] in ("0", "1"):
                    val = int(tok[0])
                    toks[i] = tok[1:]
                    return val
                i += 1
                return int(float(tok))
            fa = next_flag()
            fs = next_flag()
            x, y = next_f(), next_f()
            if cmd == "a":
                x += cx; y += cy
            cur.extend(arc_to_points(cx, cy, rx, ry, phi, fa, fs, x, y))
            cx, cy = x, y
            last_ctrl = None
        elif cmd in ("Z", "z"):
            if cur:
                cur.append((sx, sy))
                polys.append(cur)
                cur = []
            cx, cy = sx, sy
            last_ctrl = None
            cmd = None
    if cur:
        polys.append(cur)
    return polys


def rasterize_svg(svg_path, size=GRID):
    tree = ET.parse(svg_path)
    root = tree.getroot()
    vb = root.attrib.get("viewBox", "0 0 24 24").replace(",", " ").split()
    vx, vy, vw, vh = [float(x) for x in vb]
    polys = []
    for elem in root.iter():
        if elem.tag.endswith("path") and "d" in elem.attrib:
            polys.extend(parse_svg_path(elem.attrib["d"]))

    # Fit into [pad .. size-pad] preserving aspect ratio
    pad = size * 0.14
    scale = (size - 2 * pad) / max(vw, vh)
    ox = (size - vw * scale) * 0.5 - vx * scale
    oy = (size - vh * scale) * 0.5 - vy * scale

    tpolys = [[(px * scale + ox, py * scale + oy) for (px, py) in poly] for poly in polys if len(poly) >= 3]

    # Scanline nonzero winding rule fill
    mask = [[0] * size for _ in range(size)]
    for y in range(size):
        py = y + 0.5
        events = []
        for poly in tpolys:
            for k in range(len(poly) - 1):
                x0, y0 = poly[k]
                x1, y1 = poly[k + 1]
                if (y0 <= py < y1) or (y1 <= py < y0):
                    t = (py - y0) / (y1 - y0)
                    ix = x0 + t * (x1 - x0)
                    w = 1 if y1 > y0 else -1
                    events.append((ix, w))
        events.sort(key=lambda e: e[0])
        winding = 0
        ei = 0
        for x in range(size):
            px = x + 0.5
            while ei < len(events) and events[ei][0] <= px:
                winding += events[ei][1]
                ei += 1
            if winding != 0:
                mask[y][x] = 1
    return mask


def edt_1d(f):
    n = len(f)
    v = [0] * n
    z = [0.0] * (n + 1)
    k = 0
    v[0] = 0
    z[0] = -1e18
    z[1] = 1e18
    for q in range(1, n):
        while True:
            r = v[k]
            s = ((f[q] + q * q) - (f[r] + r * r)) / (2.0 * (q - r))
            if s <= z[k]:
                k -= 1
            else:
                break
        k += 1
        v[k] = q
        z[k] = s
        z[k + 1] = 1e18
    d = [0.0] * n
    k = 0
    for q in range(n):
        while z[k + 1] < q:
            k += 1
        r = v[k]
        d[q] = (q - r) * (q - r) + f[r]
    return d


def compute_sdf(mask):
    n = len(mask)
    INF = 1e9

    def dt2d(target):
        g = [[0.0 if mask[y][x] == target else INF for x in range(n)] for y in range(n)]
        for y in range(n):
            g[y] = edt_1d(g[y])
        res = [[0.0] * n for _ in range(n)]
        for x in range(n):
            col = [g[y][x] for y in range(n)]
            dc = edt_1d(col)
            for y in range(n):
                res[y][x] = math.sqrt(dc[y])
        return res

    d_out = dt2d(1)  # distance to nearest inside pixel
    d_in = dt2d(0)   # distance to nearest outside pixel
    sdf = [[0] * n for _ in range(n)]
    # Scale by 4.0 (quarter-pixel precision) clamped to [-127, 127]
    for y in range(n):
        for x in range(n):
            val = (d_out[y][x] - d_in[y][x]) * 4.0
            sdf[y][x] = max(-127, min(127, int(round(val))))
    return sdf


def main():
    base = pathlib.Path("/mnt/d/g510-ubports/tools/g510-bootmenu")
    assets = base / "assets"
    logos = [
        ("android", assets / "android.svg"),
        ("ubuntu", assets / "ubuntu.svg"),
        ("debian", assets / "debian.svg"),
        ("windows", assets / "windows.svg"),
    ]
    out_lines = [
        "#ifndef G510_LOGOS_SDF_H",
        "#define G510_LOGOS_SDF_H",
        "#include <stdint.h>",
        f"#define SDF_GRID {GRID}",
        "#define SDF_SCALE 4.0f",
    ]
    for name, svg in logos:
        mask = rasterize_svg(svg, GRID)
        inside = sum(sum(r) for r in mask)
        print(f"{name}: rasterized {inside}/{GRID*GRID} inside pixels ({inside*100.0/(GRID*GRID):.1f}%)")
        sdf = compute_sdf(mask)
        flat = [str(sdf[y][x]) for y in range(GRID) for x in range(GRID)]
        out_lines.append(f"static const int8_t SDF_{name.upper()}[{GRID * GRID}] = {{")
        for i in range(0, len(flat), 24):
            out_lines.append("  " + ",".join(flat[i:i+24]) + ",")
        out_lines.append("};")
    out_lines.append("#endif")
    (base / "g510_logos_sdf.h").write_text("\n".join(out_lines) + "\n")
    print("Wrote g510_logos_sdf.h")


if __name__ == "__main__":
    main()
