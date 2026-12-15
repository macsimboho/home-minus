#!/usr/bin/env python3
"""Pure-Python 4x supersampled vector PNG generator for Home Max custom TV input icons and Standard YouTube tile."""
import math
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GLYPH_DIR = os.path.join(ROOT, "native", "qml", "glyphs")
ASSETS_DIR = os.path.join(ROOT, "native", "assets")


def write_png(path, width, height, rgba):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    rows = []
    stride = width * 4
    for y in range(height):
        start = y * stride
        rows.append(b"\x00" + bytes(rgba[start : start + stride]))
    raw = b"".join(rows)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)


def sd_round_box(x, y, cx, cy, hw, hh, r):
    qx = abs(x - cx) - hw + r
    qy = abs(y - cy) - hh + r
    ox = max(qx, 0.0)
    oy = max(qy, 0.0)
    return math.hypot(ox, oy) + min(max(qx, qy), 0.0) - r


def in_rrect(x, y, cx, cy, hw, hh, r):
    return sd_round_box(x, y, cx, cy, hw, hh, r) <= 0.0


def in_ring_rrect(x, y, cx, cy, hw, hh, r, t):
    d = sd_round_box(x, y, cx, cy, hw, hh, r)
    return -t <= d <= 0.0


def sd_seg(x, y, ax, ay, bx, by):
    pax, pay = x - ax, y - ay
    bax, bay = bx - ax, by - ay
    den = bax * bax + bay * bay
    h = 0.0 if den == 0 else max(0.0, min(1.0, (pax * bax + pay * bay) / den))
    return math.hypot(pax - bax * h, pay - bay * h)


def in_seg(x, y, ax, ay, bx, by, t):
    return sd_seg(x, y, ax, ay, bx, by) <= t


def in_tri(x, y, ax, ay, bx, by, cx, cy):
    d1 = (x - bx) * (ay - by) - (ax - bx) * (y - by)
    d2 = (x - cx) * (by - cy) - (bx - cx) * (y - cy)
    d3 = (x - ax) * (cy - ay) - (cx - ax) * (y - ay)
    has_neg = (d1 < 0) or (d2 < 0) or (d3 < 0)
    has_pos = (d1 > 0) or (d2 > 0) or (d3 > 0)
    return not (has_neg and has_pos)


def in_ellipse(x, y, cx, cy, rx, ry, angle=0.0):
    dx, dy = x - cx, y - cy
    if angle:
        ca, sa = math.cos(angle), math.sin(angle)
        dx, dy = dx * ca + dy * sa, -dx * sa + dy * ca
    return (dx / rx) ** 2 + (dy / ry) ** 2 <= 1.0


def in_vector_text(x, y, text, cx, cy, px_h, thickness=0.022):
    # Clean rounded vector strokes normalized to glyph box [-0.5..0.5] x [-0.5..0.5]
    STROKES = {
        "P": [((-0.38, -0.5), (-0.38, 0.5)), ((-0.38, -0.5), (0.18, -0.5)),
              ((0.18, -0.5), (0.36, -0.35)), ((0.36, -0.35), (0.36, -0.10)),
              ((0.36, -0.10), (0.18, 0.05)), ((0.18, 0.05), (-0.38, 0.05))],
        "S": [((0.34, -0.42), (0.15, -0.5)), ((0.15, -0.5), (-0.18, -0.5)),
              ((-0.18, -0.5), (-0.36, -0.35)), ((-0.36, -0.35), (-0.36, -0.12)),
              ((-0.36, -0.12), (-0.16, -0.02)), ((-0.16, -0.02), (0.16, 0.04)),
              ((0.16, 0.04), (0.36, 0.14)), ((0.36, 0.14), (0.36, 0.36)),
              ((0.36, 0.36), (0.18, 0.5)), ((0.18, 0.5), (-0.18, 0.5)),
              ((-0.18, 0.5), (-0.36, 0.40))],
        "3": [((-0.34, -0.44), (-0.14, -0.5)), ((-0.14, -0.5), (0.18, -0.5)),
              ((0.18, -0.5), (0.36, -0.35)), ((0.36, -0.35), (0.36, -0.15)),
              ((0.36, -0.15), (0.16, -0.02)), ((0.16, -0.02), (-0.08, -0.02)),
              ((0.16, -0.02), (0.38, 0.14)), ((0.38, 0.14), (0.38, 0.36)),
              ((0.38, 0.36), (0.18, 0.5)), ((0.18, 0.5), (-0.18, 0.5)),
              ((-0.18, 0.5), (-0.36, 0.40))],
        "4": [((0.24, -0.5), (0.24, 0.5)), ((0.24, -0.5), (-0.38, 0.18)),
              ((-0.38, 0.18), (0.38, 0.18))],
        "5": [((0.34, -0.5), (-0.32, -0.5)), ((-0.32, -0.5), (-0.34, -0.06)),
              ((-0.34, -0.06), (0.18, -0.06)), ((0.18, -0.06), (0.36, 0.10)),
              ((0.36, 0.10), (0.36, 0.35)), ((0.36, 0.35), (0.16, 0.5)),
              ((0.16, 0.5), (-0.18, 0.5)), ((-0.18, 0.5), (-0.36, 0.38))],
    }
    char_w = px_h * 0.68
    gap = px_h * 0.24
    total_w = len(text) * char_w + (len(text) - 1) * gap
    lx0 = cx - total_w / 2.0 + char_w * 0.5
    for idx, ch in enumerate(text):
        segs = STROKES.get(ch)
        if not segs:
            continue
        ccx = lx0 + idx * (char_w + gap)
        nx = (x - ccx) / char_w
        ny = (y - cy) / px_h
        if abs(nx) > 0.65 or abs(ny) > 0.65:
            continue
        nt = thickness / px_h
        for (ax, ay), (bx, by) in segs:
            if in_seg(nx, ny, ax, ay, bx, by, nt):
                return True
    return False


def render_ss(size, sample_fn, ss=4):
    rgba = bytearray(size * size * 4)
    inv_n = 1.0 / (ss * ss)
    for py in range(size):
        for px in range(size):
            r_sum = g_sum = b_sum = a_sum = 0.0
            for sy in range(ss):
                y = (py + (sy + 0.5) / ss) / size - 0.5
                for sx in range(ss):
                    x = (px + (sx + 0.5) / ss) / size - 0.5
                    r, g, b, a = sample_fn(x, y)
                    r_sum += r * a
                    g_sum += g * a
                    b_sum += b * a
                    a_sum += a
            idx = (py * size + px) * 4
            if a_sum > 0.0:
                rgba[idx] = min(255, int(round(r_sum / a_sum)))
                rgba[idx + 1] = min(255, int(round(g_sum / a_sum)))
                rgba[idx + 2] = min(255, int(round(b_sum / a_sum)))
                rgba[idx + 3] = min(255, int(round(a_sum * inv_n * 255)))
    return rgba


# ---- Input Icons (unit square -0.5..0.5)


def sample_xbox(x, y):
    # Classic Xbox sphere with two smooth quadratic curves forming the crossed X cutout
    r = math.hypot(x, y)
    if r > 0.42:
        return (255, 255, 255, 0.0)
    # Approximate distance to the two bowed Xbox diagonals:
    # Diagonal 1: from top-left (-0.30,-0.32) arcing down-right to (0.34, 0.30)
    # Diagonal 2: from top-right (0.30,-0.32) arcing down-left to (-0.34, 0.30)
    min_d = 9.0
    for sign in (-1.0, 1.0):
        ax, ay = -0.30 * sign, -0.30
        cx, cy = 0.0, -0.10
        bx, by = 0.34 * sign, 0.31
        for k in range(25):
            t = k / 24.0
            px = (1 - t) * (1 - t) * ax + 2 * (1 - t) * t * cx + t * t * bx
            py = (1 - t) * (1 - t) * ay + 2 * (1 - t) * t * cy + t * t * by
            # Thinner near upper rim, thicker near center & lower tips
            th = 0.036 + 0.044 * abs(t - 0.15)
            d = math.hypot(x - px, y - py) - th
            if d < min_d:
                min_d = d
    return (255, 255, 255, 0.0 if min_d <= 0.0 else 1.0)


def ps_parts(x, y):
    """Returns 'R'(Red upright P), 'T'(Teal wave), 'Y'(Yellow wave), 'B'(Blue wave) or None."""
    if -0.07 <= x <= 0.03 and -0.40 <= y <= 0.39:
        return "R"
    if 0.03 < x <= 0.29 and -0.38 <= y <= 0.01:
        d_out = sd_round_box(x, y, 0.13, -0.185, 0.12, 0.175, 0.12)
        if d_out <= 0.0:
            if sd_round_box(x, y, 0.125, -0.185, 0.045, 0.075, 0.04) > 0.0:
                return "R"
    # Perspective ground plane shadow/S on lower half (-0.42..0.42, 0.10..0.41)
    # Shear x horizontally with perspective depth for classic PS S-carpet:
    if 0.14 <= y <= 0.40:
        sx = x - (y - 0.27) * 0.25
        # Left cyan/teal wave leg (-0.36 .. -0.10)
        if in_seg(sx, y, -0.34, 0.25, -0.09, 0.18, 0.048) or in_seg(sx, y, -0.34, 0.25, -0.19, 0.36, 0.048):
            return "T"
        # Yellow left-mid curve
        if in_seg(sx, y, -0.19, 0.36, -0.07, 0.33, 0.045):
            return "Y"
        # Blue right-mid & right S wing (+0.07 .. +0.36)
        if in_seg(sx, y, 0.07, 0.24, 0.33, 0.19, 0.046) or in_seg(sx, y, 0.33, 0.19, 0.14, 0.36, 0.048):
            return "B"
    return None


def sample_ps_white(x, y):
    return (255, 255, 255, 1.0 if ps_parts(x, y) else 0.0)


def sample_ps_color(x, y):
    p = ps_parts(x, y)
    if not p:
        return (0, 0, 0, 0.0)
    palette = {
        "R": (223, 0, 36, 1.0),    # PlayStation Red
        "T": (0, 171, 159, 1.0),   # PlayStation Teal
        "Y": (243, 195, 0, 1.0),   # PlayStation Yellow
        "B": (46, 109, 180, 1.0),  # PlayStation Blue
    }
    return palette[p]


def sample_badge(label, fill=True):
    def fn(x, y):
        if fill:
            if not in_rrect(x, y, 0.0, 0.0, 0.44, 0.29, 0.10):
                return (255, 255, 255, 0.0)
            if in_vector_text(x, y, label, 0.0, 0.0, 0.25, 0.028):
                return (255, 255, 255, 0.0)
            return (255, 255, 255, 1.0)
        if in_ring_rrect(x, y, 0.0, 0.0, 0.44, 0.29, 0.10, 0.055):
            return (255, 255, 255, 1.0)
        if in_vector_text(x, y, label, 0.0, 0.0, 0.25, 0.028):
            return (255, 255, 255, 1.0)
        return (255, 255, 255, 0.0)
    return fn


def sample_ps5(x, y):
    # Sleek PS5 twin-fin silhouette on top + smooth PS5 vector emblem below
    in_console = False
    if -0.41 <= y <= 0.06:
        lx = -0.10 + (y + 0.18) * 0.04
        rx = 0.10 - (y + 0.18) * 0.04
        if -0.40 <= y <= 0.04 and (in_rrect(x, y, lx, -0.18, 0.045, 0.22, 0.025) or in_rrect(x, y, rx, -0.18, 0.045, 0.22, 0.025)):
            in_console = True
        if in_rrect(x, y, 0.0, -0.16, 0.04, 0.18, 0.015):
            in_console = True
        if in_rrect(x, y, -0.052, -0.18, 0.013, 0.20, 0.005) or in_rrect(x, y, 0.052, -0.18, 0.013, 0.20, 0.005):
            in_console = False
    in_text = in_vector_text(x, y, "PS5", 0.0, 0.25, 0.22, 0.025)
    return (255, 255, 255, 1.0 if (in_console or in_text) else 0.0)


def sample_switch(x, y):
    # Iconic Nintendo Switch symmetrical/asymmetrical Joy-Con pair:
    # Left solid Joy-Con with top dark stick cutout; Right outline Joy-Con with lower solid stick
    # Left pill: x in [-0.39, -0.04], y in [-0.36, 0.36]
    l_solid = in_rrect(x, y, -0.215, 0.0, 0.165, 0.35, 0.11)
    if l_solid:
        # Top analog stick circle cutout + tiny D-dot
        if math.hypot(x + 0.215, y + 0.13) <= 0.072:
            return (255, 255, 255, 0.0)
        return (255, 255, 255, 1.0)
    # Right Joy-Con outline + bottom analog stick
    r_outline = in_ring_rrect(x, y, 0.215, 0.0, 0.165, 0.35, 0.11, 0.062)
    r_stick = math.hypot(x - 0.215, y - 0.10) <= 0.070
    if r_outline or r_stick:
        return (255, 255, 255, 1.0)
    return (255, 255, 255, 0.0)


def sample_wii(x, y):
    # Sleek Wii vertical/slanted console + "Wii" badge
    # Slanted Wii tower silhouette centered slightly left, stand below, "Wii" on right/center
    sx = x + y * 0.10
    if in_rrect(sx, y, 0.0, 0.0, 0.21, 0.36, 0.035):
        # Disc slot line on right + power light bar
        if 0.08 <= sx <= 0.125 and -0.28 <= y <= 0.18:
            return (255, 255, 255, 0.0)
        if -0.14 <= sx <= -0.06 and -0.27 <= y <= -0.21:
            return (255, 255, 255, 0.0)
        return (255, 255, 255, 1.0)
    # Base stand
    if in_rrect(x, y, -0.03, 0.36, 0.27, 0.035, 0.015):
        return (255, 255, 255, 1.0)
    return (255, 255, 255, 0.0)


def sample_wiiu(x, y):
    # Wii U GamePad silhouette: wide rounded grip body + 16:9 screen cutout + dual stick rings
    body = in_rrect(x, y, 0.0, 0.0, 0.45, 0.26, 0.12)
    if not body:
        return (255, 255, 255, 0.0)
    # Screen cutout in center
    if in_rrect(x, y, 0.0, 0.01, 0.21, 0.14, 0.025):
        return (255, 255, 255, 0.0)
    # Left/right top analog stick cutouts
    if math.hypot(x + 0.32, y + 0.10) <= 0.052 or math.hypot(x - 0.32, y + 0.10) <= 0.052:
        return (255, 255, 255, 0.0)
    # Left D-pad + right buttons
    if abs(x + 0.32) < 0.018 and abs(y - 0.06) < 0.055:
        return (255, 255, 255, 0.0)
    if abs(y - 0.06) < 0.018 and abs(x + 0.32) < 0.055:
        return (255, 255, 255, 0.0)
    if math.hypot(x - 0.32, y - 0.06) <= 0.045:
        return (255, 255, 255, 0.0)
    return (255, 255, 255, 1.0)


def sample_consoles(x, y):
    # Multi-console icon: sleek modern gamepad over wide HDMI console dock base
    # Top gamepad: curved body + handles
    pad_top = in_rrect(x, y, 0.0, -0.10, 0.30, 0.15, 0.12)
    l_grip = in_ellipse(x, y, -0.23, 0.02, 0.10, 0.15, -0.35)
    r_grip = in_ellipse(x, y, 0.23, 0.02, 0.10, 0.15, 0.35)
    if pad_top or l_grip or r_grip:
        # D-pad cutout + 2 button cutouts
        if (abs(x + 0.15) < 0.022 and abs(y + 0.10) < 0.065) or (abs(y + 0.10) < 0.022 and abs(x + 0.15) < 0.065):
            return (255, 255, 255, 0.0)
        if math.hypot(x - 0.12, y + 0.07) <= 0.032 or math.hypot(x - 0.19, y + 0.13) <= 0.032:
            return (255, 255, 255, 0.0)
        return (255, 255, 255, 1.0)
    # Lower console dock bar with 2 indicator lights
    if in_rrect(x, y, 0.0, 0.30, 0.38, 0.075, 0.03):
        if math.hypot(x - 0.24, y - 0.30) <= 0.022 or in_rrect(x, y, -0.16, 0.30, 0.11, 0.016, 0.008):
            return (255, 255, 255, 0.0)
        return (255, 255, 255, 1.0)
    return (255, 255, 255, 0.0)


def sample_youtube_standard(x, y):
    # Standard YouTube Red (#FF0000) tile with crisp white rounded-rectangle play badge + red play triangle cutout
    RED = (255, 0, 0, 1.0)
    WHITE = (255, 255, 255, 1.0)
    # YouTube squircle/pill in center: ~64% width, ~44% height (classic YT TV proportion)
    if in_rrect(x, y, 0.0, 0.0, 0.31, 0.215, 0.095):
        # Play triangle inside
        if in_tri(x, y, -0.072, -0.098, -0.072, 0.098, 0.108, 0.0):
            return RED
        return WHITE
    return RED


def main():
    specs = [
        ("in-xbox.png", sample_xbox, 128),
        ("in-ps-white.png", sample_ps_white, 128),
        ("in-ps-color.png", sample_ps_color, 128),
        ("in-ps3.png", sample_badge("PS3"), 128),
        ("in-ps4.png", sample_badge("PS4"), 128),
        ("in-ps5.png", sample_ps5, 128),
        ("in-switch.png", sample_switch, 128),
        ("in-wii.png", sample_wii, 128),
        ("in-wiiu.png", sample_wiiu, 128),
        ("in-consoles.png", sample_consoles, 128),
    ]
    for name, fn, sz in specs:
        out = os.path.join(GLYPH_DIR, name)
        rgba = render_ss(sz, fn, ss=4)
        write_png(out, sz, sz, rgba)
        print(f"wrote {out} ({os.path.getsize(out)} bytes)")

    yt_out = os.path.join(ASSETS_DIR, "youtube-standard.png")
    yt_rgba = render_ss(192, sample_youtube_standard, ss=4)
    write_png(yt_out, 192, 192, yt_rgba)
    print(f"wrote {yt_out} ({os.path.getsize(yt_out)} bytes)")


if __name__ == "__main__":
    main()
