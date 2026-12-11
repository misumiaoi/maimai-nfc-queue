"""Persist a device mirror and commands; never mutate the queue on the server."""
import json
import re
import sqlite3
import threading
import time
import uuid

HEX16 = re.compile(r"^[0-9a-f]{16}$")
LABEL = re.compile(r"^[0-9A-Fa-f]{4,6}$")
SONG_ID = HEX16
MAX_U32 = 0xFFFFFFFF
PRESELECT_PLAYERS = {"solo": ("A", "A", "A"), "duo": ("A", "B", "A", "B")}


class Store:
    def __init__(self, path, clock=time.time):
        self.clock = clock
        self.lock = threading.RLock()
        self.db = sqlite3.connect(path, check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.db.executescript("""
            CREATE TABLE IF NOT EXISTS mirror (id INTEGER PRIMARY KEY, body TEXT NOT NULL);
            CREATE TABLE IF NOT EXISTS commands (
                id TEXT PRIMARY KEY, action TEXT NOT NULL, boot TEXT NOT NULL,
                revision INTEGER NOT NULL, deadline INTEGER NOT NULL,
                status TEXT NOT NULL, reason TEXT, created REAL NOT NULL);
            CREATE TABLE IF NOT EXISTS preselect (
                id INTEGER PRIMARY KEY, mode TEXT NOT NULL, picks TEXT NOT NULL, labels TEXT NOT NULL);
        """)
        self.last_seen = 0.0  # A persisted mirror is not proof the device is connected.
        self.active_boot = None

    def close(self):
        self.db.close()

    def ingest(self, message):
        with self.lock:
            kind = message.get("type")
            if kind == "state":
                boot, rev = message.get("boot"), message.get("revision")
                uptime, entries = message.get("uptime_ms"), message.get("entries")
                if not isinstance(boot, str) or not HEX16.fullmatch(boot):
                    raise ValueError("invalid boot")
                for number in (rev, uptime):
                    if type(number) is not int or not 0 <= number <= MAX_U32:
                        raise ValueError("invalid counter")
                if type(message.get("ready")) is not bool:
                    raise ValueError("invalid readiness")
                if not isinstance(entries, list) or len(entries) > 24:
                    raise ValueError("invalid queue")
                if any(not isinstance(s, str) or not LABEL.fullmatch(s) for s in entries):
                    raise ValueError("invalid display labels")
                previous = self._mirror()
                if self.active_boot == boot and previous and rev < previous["revision"]:
                    raise ValueError("out of order snapshot")
                # Store only the public wire fields, never arbitrary device/card data.
                clean = {k: message[k] for k in ("boot", "revision", "uptime_ms", "ready", "entries")}
                with self.db:
                    self.db.execute("INSERT OR REPLACE INTO mirror VALUES (1, ?)", (json.dumps(clean),))
                self.active_boot = boot
                self.last_seen = self.clock()
            elif kind == "ack":
                ident, status = message.get("id"), message.get("status")
                if status not in ("succeeded", "rejected"):
                    raise ValueError("invalid acknowledgement")
                reason = str(message.get("reason", ""))[:80]
                with self.db:
                    self.db.execute(
                        "UPDATE commands SET status=?, reason=? WHERE id=? AND status IN ('queued','sent','unknown')",
                        (status, reason, ident))
            else:
                raise ValueError("unknown device message")

    def _mirror(self):
        row = self.db.execute("SELECT body FROM mirror WHERE id=1").fetchone()
        return json.loads(row["body"]) if row else None

    def _expire(self):
        with self.db:
            self.db.execute(
                """UPDATE commands SET status=CASE WHEN status='sent' THEN 'unknown' ELSE 'expired' END,
                reason='confirmation_timeout' WHERE status IN ('queued','sent') AND created<=?""",
                (self.clock() - 5,))

    def state(self):
        with self.lock:
            self._expire()
            mirror = self._mirror()
            online = bool(self.last_seen and self.clock() - self.last_seen < 3)
            commands = [dict(r) for r in self.db.execute(
                "SELECT id,action,status,reason,created FROM commands ORDER BY created DESC LIMIT 30")]
            return {"device": mirror, "online": online,
                    "last_seen": self.last_seen or None, "commands": commands}

    def create_command(self, action, boot, revision):
        with self.lock:
            state = self.state()
            mirror = state["device"]
            if not state["online"] or not mirror or not mirror["ready"]:
                raise ValueError("device_offline")
            if boot != mirror["boot"] or revision != mirror["revision"]:
                raise ValueError("stale_queue")
            if action not in ("remove_head", "clear"):
                raise ValueError("invalid_action")
            if not mirror["entries"]:
                raise ValueError("queue_empty")
            if any(c["status"] in ("queued", "sent") for c in state["commands"]):
                raise ValueError("command_pending")
            ident = uuid.uuid4().hex
            deadline = (mirror["uptime_ms"] + 5000) & MAX_U32
            with self.db:
                self.db.execute("INSERT INTO commands VALUES (?,?,?,?,?,'queued',NULL,?)",
                                (ident, action, boot, revision, deadline, self.clock()))
            return ident

    def next_command(self):
        with self.lock:
            self._expire()
            row = self.db.execute(
                "SELECT * FROM commands WHERE status IN ('queued','sent') ORDER BY created LIMIT 1").fetchone()
            if not row:
                return None
            with self.db:
                self.db.execute("UPDATE commands SET status='sent' WHERE id=?", (row["id"],))
            return dict(row)

    def disconnected(self):
        with self.lock:
            self.last_seen = 0.0

    def _preselect_row(self):
        row = self.db.execute("SELECT mode, picks, labels FROM preselect WHERE id=1").fetchone()
        if row:
            return {"mode": row["mode"], "picks": json.loads(row["picks"]), "labels": json.loads(row["labels"])}
        record = {"mode": "solo", "picks": [], "labels": []}
        self._save_preselect(record)
        return record

    def _save_preselect(self, record):
        with self.db:
            self.db.execute("INSERT OR REPLACE INTO preselect VALUES (1,?,?,?)",
                            (record["mode"], json.dumps(record["picks"]), json.dumps(record["labels"])))

    def _queue_entries(self):
        mirror = self._mirror()
        return list(mirror["entries"]) if mirror else []

    def preselect_snapshot(self):
        with self.lock:
            return self._preselect_row(), self._queue_entries()

    def _live_labels(self, mode):
        count = 1 if mode == "solo" else 2
        return self._queue_entries()[:count]

    def apply_preselect(self, action, mode=None, song_id=None):
        """Store the next song in turn order. Does not change the device queue."""
        with self.lock:
            record = self._preselect_row()
            players = PRESELECT_PLAYERS.get(record["mode"])
            if action == "mode":
                if mode not in PRESELECT_PLAYERS:
                    raise ValueError("invalid_mode")
                record = {"mode": mode, "picks": [], "labels": []}
            elif action == "pick":
                if not isinstance(song_id, str) or not SONG_ID.fullmatch(song_id):
                    raise ValueError("invalid_song")
                if len(record["picks"]) >= len(players):
                    raise ValueError("set_full")
                if not record["picks"]:
                    record["labels"] = self._live_labels(record["mode"])
                record["picks"].append(song_id)
            elif action == "undo":
                if not record["picks"]:
                    raise ValueError("nothing_to_undo")
                record["picks"].pop()
                if not record["picks"]:
                    record["labels"] = []
            elif action == "clear":
                record["picks"] = []
                record["labels"] = []
            elif action == "bind":
                record["labels"] = self._live_labels(record["mode"]) if record["picks"] else []
            else:
                raise ValueError("invalid_action")
            self._save_preselect(record)
            return record, self._queue_entries()


class SerialDevice:
    def __init__(self, store, port, stop):
        self.store, self.port, self.stop = store, port, stop

    def run(self):
        import serial
        while not self.stop.is_set():
            try:
                # Opening some ESP32 boards resets them. Wait for a new state heartbeat.
                with serial.Serial(self.port, 115200, timeout=0.2, write_timeout=1) as link:
                    self.store.disconnected()
                    last_send = 0.0
                    buffer = bytearray()
                    dropping = False
                    while not self.stop.is_set():
                        chunk = link.read_until(b"\n", 2048)
                        if dropping:
                            if chunk.endswith(b"\n"):
                                dropping = False
                        else:
                            buffer.extend(chunk)
                            if len(buffer) > 2048:
                                buffer.clear()
                                dropping = not chunk.endswith(b"\n")
                            elif buffer.endswith(b"\n"):
                                line = bytes(buffer)
                                buffer.clear()
                                if line.startswith(b"MQ "):
                                    try:
                                        self.store.ingest(json.loads(line[3:]))
                                    except (ValueError, UnicodeError, TypeError, KeyError, AttributeError):
                                        pass  # Boot logs/malformed frames never become queue state.
                        if time.monotonic() - last_send >= 1:
                            state = self.store.state()
                            if state["online"]:
                                cmd = self.store.next_command()
                                if cmd:
                                    frame = "MQCMD {id} {boot} {revision} {deadline} {action}\n".format(**cmd)
                                    link.write(frame.encode("ascii"))
                                    last_send = time.monotonic()
            except (serial.SerialException, OSError):
                self.store.disconnected()
                self.stop.wait(1)
        self.store.disconnected()


class DemoDevice:
    """Explicitly simulated device; never connects to physical serial hardware."""
    def __init__(self, store, stop):
        self.store, self.stop = store, stop
        self.boot = "de00000000000001"
        self.revision = 0
        self.entries = ["0826", "3951", "7204", "0618", "9042", "1583", "2479", "6310"]
        self.started = time.monotonic()

    def run(self):
        while not self.stop.is_set():
            uptime = int((time.monotonic() - self.started) * 1000) & MAX_U32
            self.store.ingest({"type": "state", "boot": self.boot, "revision": self.revision,
                               "uptime_ms": uptime, "ready": True, "entries": self.entries})
            cmd = self.store.next_command()
            if cmd:
                valid = cmd["boot"] == self.boot and cmd["revision"] == self.revision
                if valid:
                    self.entries = self.entries[1:] if cmd["action"] == "remove_head" else []
                    self.revision += 1
                    self.store.ingest({"type": "state", "boot": self.boot, "revision": self.revision,
                                       "uptime_ms": uptime, "ready": True, "entries": self.entries})
                self.store.ingest({"type": "ack", "id": cmd["id"],
                                   "status": "succeeded" if valid else "rejected", "reason": "demo"})
            self.stop.wait(0.25)
