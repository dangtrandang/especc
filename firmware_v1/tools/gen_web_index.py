#!/usr/bin/env python3
"""Generate firmware_v1/src/net/WebIndexHtmlGz.h from src/net/web_index.html."""
import gzip
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HTML_PATH = ROOT / "src" / "net" / "web_index.html"
OUT_PATH = ROOT / "src" / "net" / "WebIndexHtmlGz.h"


def main() -> None:
    raw = HTML_PATH.read_bytes()
    gz = gzip.compress(raw, compresslevel=9, mtime=0)
    # Round-trip integrity check
    assert gzip.decompress(gz) == raw, "Gzip round-trip mismatch!"

    lines = [
        "#pragma once",
        "#include <Arduino.h>",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "// Auto-generated from src/net/web_index.html by tools/gen_web_index.py",
        f"// Raw size: {len(raw)} bytes | Gzip size: {len(gz)} bytes ({(1 - len(gz) / len(raw)) * 100:.1f}% smaller)",
        "static const uint8_t INDEX_HTML_GZ[] PROGMEM = {",
    ]
    per_line = 16
    for i in range(0, len(gz), per_line):
        chunk = ", ".join(f"0x{b:02x}" for b in gz[i : i + per_line])
        comma = "," if i + per_line < len(gz) else ""
        lines.append(f"    {chunk}{comma}")
    lines.append("};")
    lines.append("static constexpr size_t INDEX_HTML_GZ_LEN = sizeof(INDEX_HTML_GZ);")
    lines.append("")

    OUT_PATH.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"Generated {OUT_PATH.relative_to(ROOT)}: {len(raw):,d} B -> {len(gz):,d} B (saved {len(raw) - len(gz):,d} B)")


if __name__ == "__main__":
    main()
