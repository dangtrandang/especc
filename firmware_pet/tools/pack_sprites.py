"""
pack_sprites.py
---------------
Packs all 5 MVP animations (Idle, Blink, Happy, Walk, Sleep) from
assets/sprites/<size>x<size>/*.png into src/gfx/SpriteBank.h using
Indexed 8-bit + PackBits RLE with a single shared 256-entry RGB565
palette (pre-swapped to big-endian ST7789 wire order; index 0 = transparent).

Usage:
  python tools/pack_sprites.py            # default 72x72
  python tools/pack_sprites.py --size 80  # switch to 80x80
"""

import argparse
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SPRITES_DIR = ROOT / "assets" / "sprites"
OUT_HEADER = ROOT / "src" / "gfx" / "SpriteBank.h"

ANIM_SPEC = [
    ("IDLE",  "idle",  4),
    ("BLINK", "blink", 2),
    ("HAPPY", "happy", 4),
    ("WALK",  "walk",  4),
    ("SLEEP", "sleep", 4),
]

RGB565_KEY_NATIVE = 0xF81F
RGB565_KEY_SWAPPED = 0x1FF8


def rgb_to_565_swapped(r: int, g: int, b: int) -> int:
    c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    if c == RGB565_KEY_NATIVE:
        c = 0xF81E
    return ((c & 0xFF) << 8) | ((c >> 8) & 0xFF)


def packbits_encode(data: list[int]) -> list[int]:
    n = len(data)
    out = []
    i = 0
    while i < n:
        run_val = data[i]
        run_len = 1
        while i + run_len < n and data[i + run_len] == run_val and run_len < 129:
            run_len += 1

        if run_len >= 3 or (run_len == 2 and i + 2 >= n):
            out.append(0x80 | (run_len - 2))
            out.append(run_val)
            i += run_len
        else:
            lit_start = i
            lit_len = 0
            while i < n and lit_len < 128:
                if i + 2 < n and data[i] == data[i + 1] == data[i + 2]:
                    break
                i += 1
                lit_len += 1
            out.append(lit_len - 1)
            out.extend(data[lit_start : lit_start + lit_len])
    return out


def packbits_decode(encoded: list[int], expected_len: int) -> list[int]:
    out = []
    i = 0
    n = len(encoded)
    while i < n:
        ctrl = encoded[i]
        i += 1
        if ctrl & 0x80:
            count = (ctrl & 0x7F) + 2
            val = encoded[i]
            i += 1
            out.extend([val] * count)
        else:
            count = ctrl + 1
            out.extend(encoded[i : i + count])
            i += count
    if len(out) != expected_len:
        raise RuntimeError(f"RLE roundtrip mismatch: {len(out)} != {expected_len}")
    return out


def quantize_shared_palette(images: list[Image.Image]):
    opaque_pixels = []
    for im in images:
        for r, g, b, a in im.getdata():
            if a >= 128:
                opaque_pixels.append((r, g, b))

    strip = Image.new("RGB", (len(opaque_pixels), 1))
    strip.putdata(opaque_pixels)
    q_strip = strip.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    raw_pal = q_strip.getpalette()

    used_indices = sorted(set(q_strip.getdata()))
    num_colors = len(used_indices)

    pal_rgb = [(0, 0, 0)]
    idx_map = {}
    for new_i, old_i in enumerate(used_indices, start=1):
        r, g, b = raw_pal[old_i * 3 : old_i * 3 + 3]
        pal_rgb.append((r, g, b))
        idx_map[old_i] = new_i

    pal_565 = [0] * 256
    pal_565[0] = RGB565_KEY_SWAPPED
    for i in range(1, len(pal_rgb)):
        pal_565[i] = rgb_to_565_swapped(*pal_rgb[i])

    q_data = list(q_strip.getdata())
    cursor = 0
    indexed_frames = []
    for im in images:
        frame_idx = []
        for r, g, b, a in im.getdata():
            if a < 128:
                frame_idx.append(0)
            else:
                frame_idx.append(idx_map[q_data[cursor]])
                cursor += 1
        indexed_frames.append(frame_idx)

    return pal_565, num_colors, indexed_frames


def format_u8_array(name: str, data: list[int]) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def format_u16_array(name: str, data: list[int]) -> str:
    lines = [f"static const uint16_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 12):
        chunk = ", ".join(f"0x{v:04X}" for v in data[i : i + 12])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--size", type=int, default=72, choices=[48, 72, 80], help="Sprite size to pack (default: 72)")
    args = parser.parse_args()
    sz = args.size
    scale = 2 if sz == 48 else 1

    sdir = SPRITES_DIR / f"{sz}x{sz}"
    frame_meta = []
    images = []
    for enum_name, prefix, count in ANIM_SPEC:
        for i in range(count):
            p = sdir / f"{prefix}_{i}.png"
            if not p.exists():
                raise FileNotFoundError(f"Missing frame {p}. Run prepare_artwork.py --size {sz} first.")
            images.append(Image.open(p).convert("RGBA"))
            frame_meta.append((enum_name, prefix, i))

    px_count = sz * sz
    pal_565, num_colors, idx_frames = quantize_shared_palette(images)

    rle_frames = []
    for fi, fdata in enumerate(idx_frames):
        enc = packbits_encode(fdata)
        dec = packbits_decode(enc, px_count)
        if dec != fdata:
            raise RuntimeError(f"RLE verification failed for frame {fi}")
        rle_frames.append(enc)

    total_rle_bytes = sum(len(x) for x in rle_frames)
    total_raw_idx8 = len(images) * px_count
    total_raw_rgb565 = total_raw_idx8 * 2

    parts = [
        "#pragma once",
        f"// Auto-generated by tools/pack_sprites.py --size {sz}",
        "// Format: Indexed 8-bit + PackBits RLE (shared 256-entry RGB565 palette, pre-swapped ST7789 wire order)",
        "// DO NOT EDIT BY HAND.",
        "",
        "#include <stdint.h>",
        "",
        "enum class AnimId : uint8_t {",
        "    IDLE = 0,",
        "    BLINK,",
        "    HAPPY,",
        "    WALK,",
        "    SLEEP,",
        "    COUNT",
        "};",
        "",
        "namespace SpriteBank {",
        "",
        f"static constexpr uint16_t SPRITE_W      = {sz};",
        f"static constexpr uint16_t SPRITE_H      = {sz};",
        f"static constexpr uint8_t  SPRITE_SCALE  = {scale};",
        f"static constexpr uint16_t PALETTE_USED  = {num_colors};",
        f"static constexpr uint8_t  TOTAL_FRAMES  = {len(images)};",
        f"static constexpr uint32_t TOTAL_FLASH_B = {total_rle_bytes + 512}U;",
        "",
        "struct RleFrame {",
        "    const uint8_t* data;",
        "    uint16_t       size;",
        "};",
        "",
        format_u16_array("PALETTE", pal_565),
        "",
    ]

    for fi, (_, prefix, idx) in enumerate(frame_meta):
        parts.append(format_u8_array(f"RLE_{prefix}_{idx}", rle_frames[fi]))

    parts.append("")
    parts.append("static const RleFrame FRAMES[TOTAL_FRAMES] = {")
    for fi, (_, prefix, idx) in enumerate(frame_meta):
        parts.append(f"    {{ RLE_{prefix}_{idx}, {len(rle_frames[fi])}U }}, // [{fi}] {prefix}_{idx}")
    parts.append("};")
    parts.append("")

    # Index offsets per animation
    offset = 0
    for enum_name, _, count in ANIM_SPEC:
        parts.append(f"static constexpr uint8_t {enum_name}_START = {offset};")
        parts.append(f"static constexpr uint8_t {enum_name}_COUNT = {count};")
        offset += count

    parts.append("")
    parts.append("inline const char* animName(AnimId id) {")
    parts.append("    switch (id) {")
    parts.append('        case AnimId::IDLE:  return "IDLE";')
    parts.append('        case AnimId::BLINK: return "BLINK";')
    parts.append('        case AnimId::HAPPY: return "HAPPY";')
    parts.append('        case AnimId::WALK:  return "WALK";')
    parts.append('        case AnimId::SLEEP: return "SLEEP";')
    parts.append('        default:            return "?";')
    parts.append("    }")
    parts.append("}")
    parts.append("")
    parts.append("} // namespace SpriteBank")
    parts.append("")

    OUT_HEADER.parent.mkdir(parents=True, exist_ok=True)
    OUT_HEADER.write_text("\n".join(parts), encoding="utf-8")

    ratio_idx8 = (1.0 - total_rle_bytes / float(total_raw_idx8)) * 100.0
    ratio_565 = (1.0 - (total_rle_bytes + 512) / float(total_raw_rgb565)) * 100.0
    print(f"[PACK] Generated {OUT_HEADER}")
    print(f"[PACK] Size={sz}x{sz} (scale {scale}x) | Frames={len(images)} (5 anims) | Colors={num_colors}/255")
    print(f"[PACK] Flash: {total_rle_bytes + 512:,} B (512B pal + {total_rle_bytes:,}B RLE)")
    print(f"[PACK] Savings: {ratio_idx8:.1f}% vs Idx8 raw ({total_raw_idx8:,} B) | {ratio_565:.1f}% vs RGB565 raw ({total_raw_rgb565:,} B)")


if __name__ == "__main__":
    main()
