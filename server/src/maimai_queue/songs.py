"""Search index for the CN maimai song catalog.

The full database, including cover art, lives in
misumiaoi/maimaiDX-CN-songs-database (fork of
CrazyKidCN/maimaiDX-CN-songs-database). This module reads the slim index
built by server/scripts/build_song_index.py.
"""
import json
from pathlib import Path

PLAYERS = {"solo": ("A", "A", "A"), "duo": ("A", "B", "A", "B")}
INDEX = Path(__file__).with_name("data") / "song_index.json"


def compact(text):
    return "".join(ch for ch in str(text).casefold() if ch.isalnum())


def charts(std_mas, dx_mas, std_remas, dx_remas):
    parts = []
    if std_mas:
        parts.append("标准 " + std_mas + (f" / Re:{std_remas}" if std_remas else ""))
    if dx_mas:
        parts.append("DX " + dx_mas + (f" / Re:{dx_remas}" if dx_remas else ""))
    return " · ".join(parts)


class Catalog:
    def __init__(self, path=INDEX):
        payload = json.loads(Path(path).read_text(encoding="utf-8"))
        fields = payload["fields"]
        self.meta = {key: payload[key] for key in
                     ("source", "upstream", "file", "commit", "updated", "edition", "count")}
        self.songs = []
        self.by_id = {}
        for order, raw in enumerate(payload["songs"]):
            song = dict(zip(fields, raw))
            song["order"] = order
            song["title_key"] = compact(song["title"])
            song["artist_key"] = compact(song["artist"])
            song["charts"] = charts(song["std_mas"], song["dx_mas"], song["std_remas"], song["dx_remas"])
            if song["id"] in self.by_id:
                raise ValueError("duplicate song id")
            self.by_id[song["id"]] = song
            self.songs.append(song)
        if len(self.songs) != self.meta["count"]:
            raise ValueError("song index count does not match")

    def public(self, song):
        if song is None:
            return None
        return {key: song[key] for key in ("id", "title", "artist", "category", "version", "charts")}

    def get(self, song_id):
        return self.by_id.get(song_id)

    def search(self, query, limit=15):
        needle = compact(query)[:80]
        if not needle:
            return []
        limit = min(max(int(limit), 1), 30)
        ranked = []
        for song in self.songs:
            if needle in song["title_key"]:
                rank = 0 if song["title_key"].startswith(needle) else 1
            elif needle in song["artist_key"]:
                rank = 2
            else:
                continue
            ranked.append((rank, song["order"], song))
        ranked.sort()
        return [self.public(song) for _, _, song in ranked[:limit]]


def describe_preselect(record, entries, catalog):
    """Turn a stored pick list into the slots the page renders.

    Solo is one player and three songs. Duo alternates one song at a time:
    player A, player B, player A, player B. Labels freeze on the first pick
    so a later queue change does not retarget the set.
    """
    mode = record["mode"]
    players = PLAYERS[mode]
    picks = record["picks"]
    live = list(entries[:1 if mode == "solo" else 2])
    labels = live if not picks else list(record["labels"])
    slots = []
    for index, player in enumerate(players):
        label_at = 0 if mode == "solo" or player == "A" else 1
        song_id = picks[index] if index < len(picks) else None
        song = catalog.get(song_id) if song_id else None
        slots.append({
            "index": index,
            "player": player,
            "label": labels[label_at] if label_at < len(labels) else "",
            "song": catalog.public(song) if song else None,
            "missing": bool(song_id and song is None),
        })
    nxt = len(picks) if len(picks) < len(players) else None
    return {
        "mode": mode,
        "complete": nxt is None,
        "next": nxt,
        "turn": None if nxt is None else players[nxt],
        "slots": slots,
        "labels": labels,
        "queue_changed": bool(picks) and labels != live,
        "catalog": catalog.meta,
    }
