#!/usr/bin/env python3
"""Embed SaltMeta's mainland China songs and charts in the queue page."""

import argparse
import json
import re
from pathlib import Path


CATEGORIES = {
    "POPS＆アニメ": "流行&动漫",
    "niconico＆ボーカロイド": "niconico＆VOCALOID™",
    "東方Project": "东方Project",
    "ゲーム＆バラエティ": "其他游戏",
    "maimai": "舞萌",
    "オンゲキ＆CHUNITHM": "音击/中二节奏",
}


def project_song(song):
    charts = {"sd": [None] * 5, "dx": [None] * 5}
    for chart in song["charts"]:
        region = chart["regions"].get("cn")
        chart_type = chart["type"]
        slot = chart["difficulty"]
        if not region or chart_type not in charts or not 0 <= slot < 5:
            continue
        level = region["level"]
        if not isinstance(level, str) or not re.fullmatch(r"[0-9]+\+?", level):
            raise ValueError(f"invalid CN chart level {level!r}")
        if charts[chart_type][slot] is not None:
            raise ValueError(f"duplicate CN chart for {chart_type} difficulty {slot}")
        charts[chart_type][slot] = level

    if not any(level is not None for levels in charts.values() for level in levels):
        return None

    song_id, title, artist = (song[key] for key in ("id", "title", "artist"))
    if type(song_id) is not int or not 0 <= song_id < 10000:
        raise ValueError(f"invalid cover ID {song_id!r}")
    if not isinstance(title, str) or not isinstance(artist, str):
        raise ValueError("title and artist must be strings")
    for levels in charts.values():
        while levels and levels[-1] is None:
            levels.pop()
    return [title, artist, CATEGORIES[song["category"]], charts["sd"], charts["dx"], song_id]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path, help="Path to SaltMeta's meta.next.unformatted.json")
    args = parser.parse_args()

    data = json.loads(args.catalog.read_text(encoding="utf-8"))
    rows = data.get("musics") if isinstance(data, dict) else None
    if not isinstance(rows, list) or not rows:
        parser.error("expected a SaltMeta object with a non-empty musics array")

    songs = []
    for position, row in enumerate(rows, start=1):
        try:
            fields = project_song(row)
        except (KeyError, TypeError, ValueError) as error:
            parser.error(f"invalid SaltMeta song at position {position}: {error}")
        if fields:
            songs.append(json.dumps(fields, ensure_ascii=False, separators=(",", ":")).replace("<", r"\u003c"))
    if not songs:
        parser.error("no supported CN charts found")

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
