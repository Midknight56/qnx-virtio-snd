#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname -- "$0")/../.."

python3 - <<'PY'
import datetime
import re
import sys
from pathlib import Path
from urllib.parse import unquote, urlsplit

folder = Path("codelab/sound-for-qnx-in-qemu-in-10-minutes")
guide = folder / f"{folder.name}.md"
lines = guide.read_text(encoding="utf-8").splitlines()


def fail(message):
    sys.exit(f"FAIL: {guide}: {message}")


header = {}
for line in lines:
    if not line.strip():
        break
    key, separator, value = line.partition(": ")
    if not separator or not value.strip() or key in header:
        fail(f"invalid header line: {line}")
    header[key] = value

required = {
    "summary": None,
    "id": folder.name,
    "categories": "qnx, audio",
    "tags": "beginner, audio, virtio, drivers",
    "status": "Published",
    "published": None,
    "authors": "Adrian Ferguson",
}
for key, expected in required.items():
    if key not in header:
        fail(f"missing header field: {key}")
    if expected is not None and header[key] != expected:
        fail(f"expected {key}: {expected}")
if header["id"] != guide.stem:
    fail("id must match the folder and file name")
try:
    date = datetime.date.fromisoformat(header["published"])
except ValueError:
    fail("published must be a date in YYYY-MM-DD format")
if date.isoformat() != header["published"]:
    fail("published must be a date in YYYY-MM-DD format")

link_pattern = re.compile(
    r'\[[^\]\n]+\]\(\s*(?:<([^>\n]+)>|([^\s)]+))'
)
anchor_pattern = re.compile(r"^#{1,6}\s+(.+)$", re.MULTILINE)
steps = links = 0
fence = None
for index, line in enumerate(lines):
    marker = re.match(r"^\s*(`{3,}|~{3,})", line)
    if marker:
        marks = marker[1]
        if fence is None:
            fence = marks
        elif marks.startswith(fence) and line.strip() == marks:
            fence = None
        continue
    if fence:
        continue
    if line.startswith("## "):
        steps += 1
        next_line = next((item for item in lines[index + 1:] if item.strip()), "")
        if not re.fullmatch(r"Duration: \d{2}:[0-5]\d", next_line):
            fail(f"line {index + 1}: missing or invalid Duration for {line[3:]}")
    for match in link_pattern.finditer(line):
        target = urlsplit(match[1] or match[2])
        if target.scheme or target.netloc:
            continue
        resolved = guide.parent / unquote(target.path) if target.path else guide
        if not resolved.exists():
            fail(f"line {index + 1}: link target missing: {match[1] or match[2]}")
        if target.fragment and resolved.suffix.lower() == ".md":
            headings = anchor_pattern.findall(resolved.read_text(encoding="utf-8"))
            anchors = {
                re.sub(r"[^\w -]", "", heading.lower()).replace(" ", "-")
                for heading in headings
            }
            if unquote(target.fragment) not in anchors:
                fail(f"line {index + 1}: link anchor missing: #{target.fragment}")
        links += 1

if not steps or not links:
    fail("expected at least one step and one relative link")
print(f"PASS: 7 header fields, {steps} step durations, {links} relative links")
PY
