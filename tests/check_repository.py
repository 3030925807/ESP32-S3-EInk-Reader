"""Check local Markdown links, case, preview dimensions and the timing table."""
import csv
import os
import re
from pathlib import Path
import struct
import subprocess
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
files = set(filter(None, tracked))
dirs = {p.as_posix() for f in files for p in Path(f).parents}
links = 0
for name in sorted(files):
    source = ROOT / name
    if name.endswith(".md"):
        text = source.read_text(encoding="utf-8")
        assert text.count(chr(96) * 3) % 2 == 0, name
        for target in re.findall(r"\]\(([^)\n]+)\)", text):
            url = urlsplit(target)
            if url.scheme or not url.path:
                continue
            path = source.parent / unquote(url.path)
            rel = Path(os.path.normpath(path)).relative_to(ROOT).as_posix()
            assert rel in files or rel in dirs, (name, target)
            links += 1
    if name.endswith(".png"):
        header = source.read_bytes()[:24]
        assert header[:8] == b"\x89PNG\r\n\x1a\n"
        assert struct.unpack(">2I", header[16:24]) == (1404, 1872)
with (ROOT / "docs/measurements.csv").open(encoding="utf-8", newline="") as data:
    rows = list(csv.DictReader(data))
    assert all(r["pclk_mhz"] == "40" for r in rows)
    for row in rows:
        times = [int(row[k]) for k in ("drive_us", "accepted_to_low_us",
                 "accepted_to_settled_us") if row[k]]
        assert times and times == sorted(times) and times[0] > 0, row
print(f"PASS {links} local links, preview dimensions and {len(rows)} timing records")
