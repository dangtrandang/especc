"""
prepare_artwork.py
------------------
Generates consistent, transparent, bottom-aligned PNG sprite frames for all
5 MVP animations derived directly from the single canonical orange cat artwork
(assets/raw/orange_cat_base.png):
  - Idle  (4 frames): gentle breathing + smooth tail sway
  - Blink (2 frames): half-closed & closed relaxed eyes
  - Happy (4 frames): joyful curved ^_^ eyes, brighter blush, cheerful bounce & lively tail
  - Walk  (4 frames): alternating front/back paw lift, slight stride bob & tail swing
  - Sleep (4 frames): lowered relaxed posture, closed resting eyes (u u), slow breathing

Default target size is 72x72 (pass --size 80 to generate 80x80).
Outputs:
  - assets/sprites/<size>x<size>/<anim>_<idx>.png (18 frames)
  - assets/preview_5anims.png (labeled visual review sheet of all 5 animations)
"""

import argparse
from collections import deque
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
RAW_BASE = ROOT / "assets" / "raw" / "orange_cat_base.png"
RAW_CLEAN = ROOT / "assets" / "raw" / "orange_cat_clean.png"
SPRITES_DIR = ROOT / "assets" / "sprites"
PREVIEW_PATH = ROOT / "assets" / "preview_5anims.png"


def is_magenta_bg(r: int, g: int, b: int) -> bool:
    return (r > 150 and b > 140 and g < 120 and (r - g) > 55 and (b - g) > 45)


def remove_magenta_background(img: Image.Image) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    visited = [[False] * w for _ in range(h)]
    q = deque()

    for x in range(w):
        for y in (0, h - 1):
            if is_magenta_bg(*px[x, y][:3]):
                visited[y][x] = True
                q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            if not visited[y][x] and is_magenta_bg(*px[x, y][:3]):
                visited[y][x] = True
                q.append((x, y))

    while q:
        x, y = q.popleft()
        px[x, y] = (0, 0, 0, 0)
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h and not visited[ny][nx]:
                if is_magenta_bg(*px[nx, ny][:3]):
                    visited[ny][nx] = True
                    q.append((nx, ny))

    for _ in range(2):
        to_clear = []
        for y in range(h):
            for x in range(w):
                r, g, b, a = px[x, y]
                if a == 0:
                    continue
                adj_trans = any(
                    0 <= nx < w and 0 <= ny < h and px[nx, ny][3] == 0
                    for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1))
                )
                if adj_trans and b > g + 25 and r > g + 25 and b > 100:
                    to_clear.append((x, y))
        for x, y in to_clear:
            px[x, y] = (0, 0, 0, 0)
    return rgba


def fit_to_square(cat_rgba: Image.Image, target_size: int) -> Image.Image:
    """Fit cat cleanly into target_size x target_size, bottom-aligned with bounce headroom."""
    bbox = cat_rgba.getbbox()
    if bbox is None:
        raise RuntimeError("Empty image after background removal!")
    cropped = cat_rgba.crop(bbox)
    cw, ch = cropped.size

    margin_x = max(3, round(target_size * 0.06))
    margin_top = max(5, round(target_size * 0.10))  # headroom for happy bounce
    margin_bot = max(2, round(target_size * 0.03))
    avail_w = target_size - 2 * margin_x
    avail_h = target_size - margin_top - margin_bot

    scale = min(avail_w / cw, avail_h / ch)
    nw = max(1, round(cw * scale))
    nh = max(1, round(ch * scale))

    resized = cropped.resize((nw, nh), Image.Resampling.BOX)
    rpx = resized.load()
    for y in range(nh):
        for x in range(nw):
            r, g, b, a = rpx[x, y]
            rpx[x, y] = (0, 0, 0, 0) if a < 140 else (r, g, b, 255)

    canvas = Image.new("RGBA", (target_size, target_size), (0, 0, 0, 0))
    ox = (target_size - nw) // 2
    oy = target_size - margin_bot - nh
    canvas.paste(resized, (ox, oy), resized)
    return canvas


def shear_tail(base: Image.Image, max_dx: int, drop_y: int = 0) -> Image.Image:
    """Smoothly sway the tail horizontally (row-by-row shear) with optional gentle droop."""
    w, h = base.size
    out = base.copy()
    src = base.load()
    dst = out.load()

    tail_x1 = round(w * 0.30)
    tail_y0 = round(h * 0.08)
    tail_y1 = round(h * 0.68)

    # Clear tail region first
    for y in range(tail_y0, tail_y1):
        for x in range(tail_x1):
            dst[x, y] = (0, 0, 0, 0)

    for y in range(tail_y0, tail_y1):
        t = (tail_y1 - y) / float(max(1, tail_y1 - tail_y0))
        dx = round(max_dx * (t ** 1.25))
        dy = round(drop_y * (t ** 1.15))
        ny = y + dy
        if not (0 <= ny < h):
            continue
        for x in range(tail_x1):
            c = src[x, y]
            if c[3] > 0:
                nx = x + dx
                if 0 <= nx < tail_x1:
                    dst[nx, ny] = c
    return out


def vertical_breathe(base: Image.Image, dy: int, split_ratio: float = 0.72) -> Image.Image:
    """Shift upper body down/up by dy pixels while keeping paws anchored."""
    if dy == 0:
        return base.copy()
    w, h = base.size
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    split_y = round(h * split_ratio)
    lower = base.crop((0, split_y, w, h))
    upper = base.crop((0, 0, w, split_y))
    out.paste(lower, (0, split_y), lower)
    out.paste(upper, (0, dy), upper)
    return out


def shift_whole(base: Image.Image, dx: int, dy: int) -> Image.Image:
    w, h = base.size
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    out.paste(base, (dx, dy), base)
    return out


def find_eye_clusters(img: Image.Image):
    """Locate the two dark eye clusters inside the face region."""
    w, h = img.size
    px = img.load()
    fx0, fx1 = round(w * 0.44), round(w * 0.94)
    fy0, fy1 = round(h * 0.34), round(h * 0.58)

    dark = [[False] * w for _ in range(h)]
    for y in range(fy0, fy1):
        for x in range(fx0, fx1):
            r, g, b, a = px[x, y]
            if a > 0 and r < 115 and g < 85 and b < 85:
                dark[y][x] = True

    visited = [[False] * w for _ in range(h)]
    clusters = []
    min_pts = max(4, (w // 22) ** 2)
    for y in range(fy0, fy1):
        for x in range(fx0, fx1):
            if dark[y][x] and not visited[y][x]:
                q = deque([(x, y)])
                visited[y][x] = True
                pts = []
                while q:
                    cx, cy = q.popleft()
                    pts.append((cx, cy))
                    for nx in range(cx - 1, cx + 2):
                        for ny in range(cy - 1, cy + 2):
                            if fx0 <= nx < fx1 and fy0 <= ny < fy1 and dark[ny][nx] and not visited[ny][nx]:
                                visited[ny][nx] = True
                                q.append((nx, ny))
                if len(pts) >= min_pts:
                    xs = [p[0] for p in pts]
                    ys = [p[1] for p in pts]
                    # Reject outer silhouette outline: eyes are strictly interior to the face
                    # (never within 2px of transparent background)
                    touches_outline = False
                    for (px_x, px_y) in pts:
                        for ox in range(-2, 3):
                            for oy in range(-2, 3):
                                tx, ty = px_x + ox, px_y + oy
                                if tx < 0 or tx >= w or ty < 0 or ty >= h or px[tx, ty][3] == 0:
                                    touches_outline = True
                                    break
                            if touches_outline:
                                break
                        if touches_outline:
                            break
                    if not touches_outline:
                        clusters.append((len(pts), min(xs), min(ys), max(xs), max(ys)))

    clusters.sort(key=lambda c: c[0], reverse=True)
    eyes = [(c[1], c[2], c[3], c[4]) for c in clusters[:2]]
    eyes.sort(key=lambda e: e[0])
    if len(eyes) != 2:
        raise RuntimeError(f"Expected 2 eyes, found {len(eyes)}: {eyes}")
    return eyes


def draw_eye_expression(img: Image.Image, eyes, mode: str) -> Image.Image:
    """
    Replace eyes cleanly with surrounding fur color and draw expression:
      - 'half':   half-closed eyelid (blink transition)
      - 'closed': gently closed line (blink full)
      - 'happy':  upward joyful arc ^ ^
      - 'sleep':  downward peaceful arc u u
    """
    w, h = img.size
    out = img.copy()
    src = img.load()
    dst = out.load()

    lx0, ly0, lx1, ly1 = eyes[0]
    fur_color = src[(lx0 + lx1) // 2, max(0, ly0 - 2)]
    if fur_color[3] == 0:
        fur_color = (247, 179, 82, 255)
    line_color = (58, 22, 18, 255)
    thick = 2 if w >= 72 else 1

    for (x0, y0, x1, y1) in eyes:
        ey0 = max(0, y0 - 1)
        ey1 = min(h - 1, y1 + 1)
        ew = max(1, x1 - x0 + 1)
        cx = (x0 + x1) / 2.0

        if mode == "half":
            mid_y = (y0 + y1) // 2
            for y in range(ey0, mid_y + 1):
                for x in range(x0, x1 + 1):
                    if src[x, y][3] > 0:
                        dst[x, y] = fur_color
            for x in range(x0, x1 + 1):
                dst[x, mid_y] = line_color
        else:
            for y in range(ey0, ey1 + 1):
                for x in range(x0, x1 + 1):
                    if src[x, y][3] > 0:
                        dst[x, y] = fur_color

            for x in range(x0, x1 + 1):
                rel = (x - cx) / max(1.0, ew / 2.0)  # -1..+1
                if mode == "closed":
                    base_y = y0 + round((y1 - y0) * 0.58)
                    dy = 1 if abs(rel) > 0.72 else 0
                elif mode == "happy":
                    # Upward arch ^ ^
                    base_y = y0 + round((y1 - y0) * 0.42)
                    dy = round((rel * rel) * 2.2)
                elif mode == "sleep":
                    # Downward peaceful U curve
                    base_y = y0 + round((y1 - y0) * 0.72)
                    dy = -round((rel * rel) * 1.8)
                else:
                    base_y = (y0 + y1) // 2
                    dy = 0

                for t in range(thick):
                    yy = max(ey0, min(ey1, base_y + dy + t))
                    dst[x, yy] = line_color
    return out


def boost_rosy_cheeks(img: Image.Image) -> Image.Image:
    """Slightly brighten pink cheek pixels for the Happy animation."""
    w, h = img.size
    out = img.copy()
    px = out.load()
    for y in range(round(h * 0.46), round(h * 0.62)):
        for x in range(round(w * 0.42), round(w * 0.96)):
            r, g, b, a = px[x, y]
            if a > 0 and r > 210 and g < 155 and b < 155 and (r - g) > 80:
                px[x, y] = (min(255, r + 12), max(80, g - 14), min(160, b + 8), 255)
    return out


def lift_paw_region(img: Image.Image, x0_ratio: float, x1_ratio: float, lift_px: int) -> Image.Image:
    """Lift a paw slice up by lift_px pixels for walking stride."""
    if lift_px <= 0:
        return img.copy()
    w, h = img.size
    out = img.copy()
    src = img.load()
    dst = out.load()
    x0 = round(w * x0_ratio)
    x1 = round(w * x1_ratio)
    y0 = round(h * 0.78)
    y1 = h

    # Clear target paw zone
    for y in range(y0, y1):
        for x in range(x0, x1):
            dst[x, y] = (0, 0, 0, 0)
    # Shift paw pixels upward
    for y in range(y0, y1):
        ny = y - lift_px
        if ny < 0:
            continue
        for x in range(x0, x1):
            c = src[x, y]
            if c[3] > 0:
                dst[x, ny] = c
    return out


def make_idle_frames(base: Image.Image) -> list[Image.Image]:
    sway = 2 if base.width >= 72 else 1
    return [
        base.copy(),
        shear_tail(base, -sway),
        vertical_breathe(base, 1),
        shear_tail(base, +sway),
    ]


def make_blink_frames(base: Image.Image, eyes) -> list[Image.Image]:
    return [
        draw_eye_expression(base, eyes, "half"),
        draw_eye_expression(base, eyes, "closed"),
    ]


def make_happy_frames(base: Image.Image, eyes) -> list[Image.Image]:
    """4 joyful frames: ^ ^ eyes, rosy cheeks, cheerful hop & lively tail wag."""
    happy_face = boost_rosy_cheeks(draw_eye_expression(base, eyes, "happy"))
    sway = 3 if base.width >= 72 else 2
    hop = 3 if base.width >= 72 else 2

    f0 = shear_tail(happy_face, -sway)
    f1 = shift_whole(shear_tail(happy_face, +sway), 0, -hop)
    f2 = vertical_breathe(shear_tail(happy_face, +sway), 1)
    f3 = shift_whole(shear_tail(happy_face, -sway), 0, -max(1, hop - 1))
    return [f0, f1, f2, f3]


def make_walk_frames(base: Image.Image) -> list[Image.Image]:
    """
    4-frame walk cycle:
      walk_0: left/back paws lifted, body up 1px, tail left
      walk_1: contact passing (grounded), tail center
      walk_2: right/front paws lifted, body up 1px, tail right
      walk_3: contact passing (slight dip down 1px), tail center
    """
    lift = 3 if base.width >= 72 else 2
    sway = 2 if base.width >= 72 else 1

    # Step A: lift back paw (0.34..0.56) and right front paw (0.72..0.88)
    w0 = lift_paw_region(base, 0.34, 0.56, lift)
    w0 = lift_paw_region(w0, 0.72, 0.88, max(1, lift - 1))
    w0 = shift_whole(shear_tail(w0, -sway), 0, -1)

    # Step B: contact grounded
    w1 = base.copy()

    # Step C: lift middle/front paw (0.56..0.72) and far-left hind edge (0.30..0.44)
    w2 = lift_paw_region(base, 0.56, 0.74, lift)
    w2 = shift_whole(shear_tail(w2, +sway), 0, -1)

    # Step D: contact with gentle weight-down breathe
    w3 = vertical_breathe(base, 1)

    return [w0, w1, w2, w3]


def make_sleep_frames(base: Image.Image, eyes) -> list[Image.Image]:
    """
    4 peaceful sleeping frames:
      - Closed resting eyes (u u)
      - Slightly lowered relaxed body + gently drooped tail
      - Slow, calm breathing cycle (in / hold / out / hold)
    """
    sleep_face = draw_eye_expression(base, eyes, "sleep")
    relaxed = shear_tail(sleep_face, +2, drop_y=3)

    # Compress slightly downward into resting posture
    s0 = vertical_breathe(relaxed, 2, split_ratio=0.68)
    s1 = vertical_breathe(relaxed, 3, split_ratio=0.68)
    s2 = vertical_breathe(shear_tail(sleep_face, +3, drop_y=4), 3, split_ratio=0.68)
    s3 = vertical_breathe(relaxed, 2, split_ratio=0.68)
    return [s0, s1, s2, s3]


def build_preview_sheet(anims: dict[str, list[Image.Image]], sz: int, out_path: Path):
    """Build a crisp, labeled dark-slate contact sheet of all 5 animations for visual review."""
    order = ["idle", "blink", "happy", "walk", "sleep"]
    max_cols = max(len(anims[k]) for k in order)
    label_w = 64
    pad = 10
    cell = max(sz, 80)

    sheet_w = label_w + pad + max_cols * (cell + pad)
    sheet_h = pad + len(order) * (cell + pad)
    sheet = Image.new("RGBA", (sheet_w, sheet_h), (26, 30, 44, 255))
    draw = ImageDraw.Draw(sheet)

    for row, name in enumerate(order):
        ry = pad + row * (cell + pad)
        # Subtle row divider and floor baseline preview
        draw.rectangle([label_w, ry, sheet_w - pad, ry + cell], fill=(32, 37, 54, 255))
        draw.line([label_w, ry + cell - 4, sheet_w - pad, ry + cell - 4], fill=(88, 64, 48, 255), width=2)
        draw.text((10, ry + cell // 2 - 6), name.upper(), fill=(255, 204, 102, 255))

        for col, im in enumerate(anims[name]):
            cx = label_w + pad + col * (cell + pad) + (cell - im.width) // 2
            cy = ry + cell - 4 - im.height
            sheet.paste(im, (cx, cy), im)

    sheet.save(out_path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--size", type=int, default=72, choices=[48, 72, 80], help="Sprite square size (default: 72)")
    args = parser.parse_args()
    sz = args.size

    if RAW_CLEAN.exists():
        cat_clean = Image.open(RAW_CLEAN).convert("RGBA")
    elif RAW_BASE.exists():
        cat_clean = remove_magenta_background(Image.open(RAW_BASE))
        cat_clean.save(RAW_CLEAN)
    else:
        raise FileNotFoundError(f"Canonical artwork not found at {RAW_BASE}")

    base = fit_to_square(cat_clean, sz)
    eyes = find_eye_clusters(base)

    anims = {
        "idle":  make_idle_frames(base),
        "blink": make_blink_frames(base, eyes),
        "happy": make_happy_frames(base, eyes),
        "walk":  make_walk_frames(base),
        "sleep": make_sleep_frames(base, eyes),
    }

    out_dir = SPRITES_DIR / f"{sz}x{sz}"
    out_dir.mkdir(parents=True, exist_ok=True)
    total = 0
    for name, frames in anims.items():
        for idx, im in enumerate(frames):
            im.save(out_dir / f"{name}_{idx}.png")
            total += 1

    build_preview_sheet(anims, sz, PREVIEW_PATH)
    print(f"[ART] Generated {total} frames ({sz}x{sz}) in {out_dir}")
    print(f"[ART] Saved 5-animation preview sheet: {PREVIEW_PATH}")


if __name__ == "__main__":
    main()
