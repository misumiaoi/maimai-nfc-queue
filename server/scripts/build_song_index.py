"""Build the slim search index from maidata.json.

The queue console does not vendor the song database. Covers and the full
maidata.json stay in the source repository. This script keeps only the fields
the preselect page searches and displays.

Source (fork used by this project):
  https://github.com/misumiaoi/maimaiDX-CN-songs-database
Upstream:
  https://github.com/CrazyKidCN/maimaiDX-CN-songs-database
File: maidata.json on main, commit f4b416f951ad327faee7d8eca9fdb661807078a2
Edition: Ver.CN1.56-F (2026-11-13)

Usage:
  python server/scripts/build_song_index.py /path/to/maidata.json
"""
import json
import sys
from pathlib import Path

SOURCE = "https://github.com/misumiaoi/maimaiDX-CN-songs-database"
UPSTREAM = "https://github.com/CrazyKidCN/maimaiDX-CN-songs-database"
COMMIT = "f4b416f951ad327faee7d8eca9fdb661807078a2"
EDITION = "Ver.CN1.56-F"
UPDATED = "2026-11-13"
FIELDS = ["id", "title", "artist", "category", "version", "std_mas", "dx_mas", "std_remas", "dx_remas"]
OUTPUT = Path(__file__).resolve().parents[1] / "src" / "maimai_queue" / "data" / "song_index.json"


def row(song):
    image = song.get("image_file") or ""
    if not image.endswith(".png"):
        raise SystemExit(f"unexpected image_file: {image!r}")
    return [
        image[:-4],
        song.get("title") or "",
        song.get("artist") or "",
        song.get("category") or "",
        song.get("version") or "",
        song.get("lev_mas") or "",
        song.get("dx_lev_mas") or "",
        song.get("lev_remas") or "",
        song.get("dx_lev_remas") or "",
    ]


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: build_song_index.py /path/to/maidata.json")
    songs = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    if not isinstance(songs, list) or not songs:
        raise SystemExit("maidata.json must be a non-empty list")
    payload = {
        "source": SOURCE,
        "upstream": UPSTREAM,
        "file": "maidata.json",
        "commit": COMMIT,
        "updated": UPDATED,
        "edition": EDITION,
        "count": len(songs),
        "fields": FIELDS,
        "songs": [row(song) for song in songs],
    }
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_text(json.dumps(payload, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"wrote {payload['count']} songs to {OUTPUT}")


if __name__ == "__main__":
    main()
