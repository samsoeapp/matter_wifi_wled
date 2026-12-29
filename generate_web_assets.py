# ── generate_web_assets.py ────────────────────────────────────────────────────
# Pre-build script that packs web/ into one compressed page.
#
# index.html refers to its stylesheet and scripts as separate files, so it can
# be opened and tested on a PC. The bridge serves a single file: this script
# puts them inline, compresses the result and writes include/web_assets.h.
#
# Can also be run by hand: python3 generate_web_assets.py
# ──────────────────────────────────────────────────────────────────────────────

import gzip
import re
from pathlib import Path

try:
    Import("env")  # noqa: F821 - provided by PlatformIO
    project_dir = Path(env["PROJECT_DIR"]).resolve()  # noqa: F821
except NameError:
    project_dir = Path(__file__).resolve().parent

WEB_DIR = project_dir / "web"
HEADER = project_dir / "include" / "web_assets.h"
BYTES_PER_LINE = 16


def inline_assets(html):
    """Replace <link rel="stylesheet"> and <script src> by the file contents."""
    def read(name):
        return (WEB_DIR / name).read_text(encoding="utf-8")

    html = re.sub(r'<link rel="stylesheet" href="([^"]+)">',
                  lambda m: f"<style>\n{read(m.group(1))}</style>", html)
    return re.sub(r'<script src="([^"]+)"></script>',
                  lambda m: f"<script>\n{read(m.group(1))}</script>", html)


def to_header(data):
    lines = [", ".join(f"0x{b:02x}" for b in data[i:i + BYTES_PER_LINE])
             for i in range(0, len(data), BYTES_PER_LINE)]
    return ("// Generated from web/ by generate_web_assets.py - do not edit\n"
            "#pragma once\n\n#include <stdint.h>\n\n"
            "static const uint8_t WEB_PAGE_GZ[] = {\n  " + ",\n  ".join(lines) + "\n};\n")


page = inline_assets((WEB_DIR / "index.html").read_text(encoding="utf-8"))
packed = gzip.compress(page.encode("utf-8"), 9, mtime=0)
header = to_header(packed)
if not HEADER.exists() or HEADER.read_text() != header:
    HEADER.write_text(header)
print(f"Web page: {len(page)} bytes, {len(packed)} compressed")
