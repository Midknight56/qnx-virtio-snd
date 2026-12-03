"""Check the private entry draft against files in this worktree."""

import re
from pathlib import Path
from urllib.parse import unquote, urlsplit


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SECTIONS = (
    "Judging criteria at a glance",
    "In short",
    "What it does",
    "How it was built",
    "Challenges",
    "What we learned",
    "What is next",
    "Built with",
    "Codelab",
    "Video guide",
)
CRITERIA = (
    "Technological Implementation.",
    "Design.",
    "Potential Impact.",
    "Innovation & AI Creativity.",
)
CAPTIONS = "evidence/film/captions.srt"
CODELAB = "codelab/sound-for-qnx-in-qemu-in-10-minutes/sound-for-qnx-in-qemu-in-10-minutes.md"
DATA_SOURCE = "https://"
LINK = re.compile(r"\[([^\]\n]+)\]\(([^)\s]+)\)")
NUMBER = re.compile(r"(?<!\d)\d+(?:,\d{3})*(?:\.\d+)?(?!\d)")
BANNED = re.compile(
    r"\b(?:a[i]|agents?|workers?|lanes?|co[d]ex|clau[d]e|chatg[p]t|"
    r"open[a]i|g[p]t|gem[i]ni|cop[i]lot|ant[h]ropic)\b",
    re.I,
)
OPENING_BANNED = re.compile(r"\b(?:simulated|sample|fake|test\s+data)\b", re.I)
WORD_DASH = re.compile(r"[^\W\d_][ \t]*[-\u2010-\u2015][ \t]*[^\W\d_]")
LIMIT = "testing used qemu only"


def read(path):
    return path.read_text(encoding="utf-8")


def prose(markdown):
    labels = LINK.sub(r"\1", markdown)
    without_paths = re.sub(r"`[^`\n ]*/[^`\n ]+`", "", labels)
    return re.sub(r"<!--.*?-->", "", without_paths, flags=re.S)


def local_file(target):
    link = urlsplit(target)
    path = unquote(link.path)
    if link.scheme or link.netloc or not path or path.startswith(("/", "\\")):
        return None
    file = (HERE / path).resolve()
    return file if file.is_relative_to(ROOT) and file.is_file() else None


def numbers(text):
    return [value.replace(",", "") for value in NUMBER.findall(text)]


def check_criteria(section):
    rows = re.split(r"\n\s*\n", section.strip())
    parsed = [re.fullmatch(r"\*\*(.+?)\*\* (.+)", row, re.S) for row in rows]
    if [row[1] if row else None for row in parsed] != list(CRITERIA):
        return ["criteria names or order are wrong"]

    errors = []
    for name, body in (row.groups() for row in parsed):
        targets = [target for label, target in LINK.findall(body) if label == "Check it"]
        evidence = local_file(targets[0]) if len(targets) == 1 else None
        values = numbers(prose(body))
        if evidence is None:
            errors.append(f"{name} needs one Check it link to an existing file")
        elif len(values) != 1 or values[0] not in numbers(read(evidence)):
            errors.append(f"{name} needs one number found in its linked file")
    return errors


def video_guide():
    clips = re.split(r"\n\s*\n", read(ROOT / CAPTIONS).strip())
    guide = []
    for clip in clips:
        _, interval, *caption = clip.splitlines()
        start, _ = interval.split(" --> ")
        whole, fraction = start.split(",")
        hours, minutes, seconds = whole.split(":")
        time = f"{int(hours) * 60 + int(minutes)}:{seconds}"
        if fraction != "000":
            time += f".{fraction}"
        guide.append(f"- {time} {' '.join(caption)}")
    return guide


def check(text):
    parts = re.split(r"^## (.+)$", text, flags=re.M)
    opening = [line.strip() for line in parts[0].splitlines() if line.strip()]
    headings = parts[1::2]
    sections = dict(zip(headings, parts[2::2]))
    errors = []
    if headings != list(SECTIONS) or any(not sections.get(name, "").strip() for name in SECTIONS):
        errors.append("sections are missing, empty or out of order")
    if not opening or opening[0] != "# Virtio Sound Driver":
        errors.append("title must be Virtio Sound Driver")
    tagline = opening[1] if len(opening) > 1 else ""
    if not 0 < len(tagline) < 200 or tagline.startswith("<!--"):
        errors.append("tagline must have 1 to 199 characters")
    if opening[2:] != [f"<!-- {len(tagline)} characters -->"]:
        errors.append("tagline character count is missing or incorrect")

    criteria = sections.get(SECTIONS[0], "")
    errors.extend(check_criteria(criteria))
    plain = prose(text.replace(f"**{CRITERIA[-1]}**", "", 1))
    if match := BANNED.search(plain):
        errors.append(f"banned word: {match[0]}")
    early = "\n".join([tagline, *(sections.get(name, "") for name in SECTIONS[:4])])
    if match := OPENING_BANNED.search(prose(early)):
        errors.append(f"banned opening word: {match[0]}")
    if WORD_DASH.search(plain):
        errors.append("dash between words")
    if plain.lower().count(LIMIT) != 1:
        errors.append("QEMU limit must appear once")

    for _, target in LINK.findall(text):
        if not target.startswith(DATA_SOURCE) and local_file(target) is None:
            errors.append(f"missing or invalid file link: {target}")

    lab = ROOT / CODELAB
    title = next(line[2:] for line in read(lab).splitlines() if line.startswith("# "))
    lab_line = f"{title} [`{CODELAB}`](../../{CODELAB})"
    if sections.get("Codelab", "").strip() != lab_line:
        errors.append("codelab needs its published title and repository path")

    video = sections.get("Video guide", "").strip().splitlines()
    if video != video_guide():
        errors.append("video guide times or captions differ from captions.srt")
    return errors


def main():
    draft = HERE / "DRAFT.md"
    errors = check(read(draft)) if draft.is_file() else ["DRAFT.md is missing"]
    for error in errors:
        print(f"FAIL: {error}")
    if errors:
        return 1
    print("PASS: draft sections, wording, evidence links and video guide")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
