#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname -- "$0")/../.."

python3 - <<'PY'
import re
from pathlib import Path
from urllib.parse import unquote, urlsplit

readme = Path('README.md')
links = re.compile(r'\[[^\]\n]+\]\((?:<([^>\n]+)>|([^\s)]+))\)')
checked = 0
failed = False

for number, line in enumerate(readme.read_text(encoding='utf-8').splitlines(), 1):
    for match in links.finditer(line):
        target = match[1] or match[2]
        url = urlsplit(target)
        path = readme.parent / unquote(url.path)
        checked += 1
        if (url.scheme or url.netloc or url.query or url.fragment or not url.path
                or not path.resolve().is_relative_to(Path.cwd()) or not path.is_file()):
            print(f'FAIL: {readme}:{number}: expected a file in this repo: {target}')
            failed = True

if not checked:
    print(f'FAIL: {readme}: no file links found')
    failed = True
if failed:
    raise SystemExit(1)
print(f'PASS: all {checked} README file links resolve')
PY
