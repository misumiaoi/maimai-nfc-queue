#!/usr/bin/env python3
"""Embed searchable metadata from maimaiDX-CN-songs-database in the queue page."""

import argparse
import json
import re
from pathlib import Path


DIFFICULTIES = ("bas", "adv", "exp", "mas", "remas")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path, help="Path to the database's maidata.json")
    args = parser.parse_args()

    rows = json.loads(args.catalog.read_text(encoding="utf-8"))
    if not isinstance(rows, list) or not rows:
        parser.error("expected a non-empty array of songs")

    songs = []
    for position, row in enumerate(rows, start=1):
        if not isinstance(row, dict):
            parser.error(f"song {position} must be an object")
        fields = [row.get(key) for key in ("title", "artist", "category")]
        if not all(isinstance(field, str) for field in fields) or not fields[2].strip():
            parser.error(f"song {position} must have text metadata and a non-empty category")
        for prefix in ("lev_", "dx_lev_"):
            levels = [row.get(prefix + difficulty) for difficulty in DIFFICULTIES]
            for level in levels:
                if level is not None and (not isinstance(level, str) or not re.fullmatch(r"[0-9]+\+?", level)):
                    parser.error(f"song {position} has an invalid chart level: {level!r}")
            while levels and levels[-1] is None:
                levels.pop()
            fields.append(levels)
        songs.append(json.dumps(fields, ensure_ascii=False, separators=(",", ":")).replace("<", r"\u003c"))

    page_path = Path(__file__).resolve().parents[1] / "web" / "index.html"
    page = page_path.read_text(encoding="utf-8")
    start_tag = '<script type="application/json" id="song-catalog">'
    before, marker, after = page.partition(start_tag)
    _, end_tag, rest = after.partition("</script>")
    if not marker or not end_tag:
        parser.error("song catalog block was not found in web/index.html")

    catalog = "[\n  " + ",\n  ".join(songs) + "\n]"
    page_path.write_text(f"{before}{marker}\n{catalog}\n  {end_tag}{rest}", encoding="utf-8")
    print(f"Embedded {len(songs)} songs in {page_path.name}")


if __name__ == "__main__":
    main()
