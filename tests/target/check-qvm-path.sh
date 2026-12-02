#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname -- "$0")/../.."

python3 - <<'PY'
import re
from pathlib import Path

token_start = r'''(?:^|[\s;|&('"\[=])'''
bare_launcher = re.compile(
    token_start
    + r'''(?!\$(?:ROOT|\{ROOT\})/tools/qvm\b)(?:[^\s'"]*/)?qvm'''
    + r'''(?:['"],\s*['"]|['"]?\s+)(?:up|ssh|sudo|put|get|down|list|info|screen|shot)\b'''
)
service_manager = re.compile(
    token_start + r'''(?:[^\s'"]*/)?systemctl['"]?(?:\s|,)'''
)
failed = False
for directory in ('scripts', 'tests', 'tools', 'probes'):
    for path in sorted(Path(directory).rglob('*')):
        if path.suffix not in ('.sh', '.py') or not path.is_file():
            continue
        for number, line in enumerate(path.read_text().splitlines(), 1):
            if line.lstrip().startswith(('#', 'echo ', 'printf ')):
                continue
            if bare_launcher.search(line) or service_manager.search(line):
                print(f'FAIL: {path}:{number}: {line.strip()}')
                failed = True
if failed:
    raise SystemExit(1)
print('PASS: scripts use the repository guest launcher and its guest status')
PY
