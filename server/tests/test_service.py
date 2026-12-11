import json
import pytest
from fastapi.testclient import TestClient
from maimai_queue.app import create_app
from maimai_queue.service import Store

TOKEN = "test-secret-at-least-16-characters"
HEADERS = {"X-Requested-With": "maimai-admin"}


@pytest.fixture
def store():
    result = Store(":memory:", clock=lambda: 100.0)
    yield result
    result.close()


def frame(revision=1, boot="0123456789abcdef", entries=None):
    return {"type":"state", "boot":boot, "revision":revision, "uptime_ms":1000,
            "ready":True, "entries":["1234","5678"] if entries is None else entries}


def test_only_device_changes_queue(store):
    store.ingest(frame())
    ident = store.create_command("remove_head", "0123456789abcdef", 1)
    assert store.state()["device"]["entries"] == ["1234","5678"]
    cmd = store.next_command()
    assert cmd["id"] == ident and cmd["deadline"] == 6000
    assert store.next_command()["id"] == ident  # Retry uses the same identifier.
    store.ingest(frame(revision=2, entries=["5678"]))
    store.ingest({"type":"ack","id":ident,"status":"succeeded","reason":""})
    assert store.next_command() is None
    assert store.state()["commands"][0]["status"] == "succeeded"
    assert store.state()["device"]["entries"] == ["5678"]


@pytest.mark.parametrize("change,expected", [
    ({"boot":"ffffffffffffffff"},"stale_queue"),
    ({"revision":0},"stale_queue"),
    ({"action":"insert"},"invalid_action"),
])
def test_reject_invalid_commands(store, change, expected):
    store.ingest(frame())
    args = {"action":"clear","boot":"0123456789abcdef","revision":1, **change}
    with pytest.raises(ValueError, match=expected):
        store.create_command(**args)


def test_pending_and_empty(store):
    store.ingest(frame())
    store.create_command("clear","0123456789abcdef",1)
    with pytest.raises(ValueError, match="command_pending"):
        store.create_command("remove_head","0123456789abcdef",1)
    other = Store(":memory:", clock=lambda:100)
    other.ingest(frame(entries=[]))
    with pytest.raises(ValueError, match="queue_empty"):
        other.create_command("clear","0123456789abcdef",1)
    other.close()


def test_timeout_is_unknown_after_send(store):
    store.ingest(frame())
    ident = store.create_command("clear","0123456789abcdef",1)
    store.next_command()
    store.clock = lambda:106
    assert store.next_command() is None
    assert store.state()["commands"][0]["status"] == "unknown"
    # A late genuine device acknowledgement can still resolve the outcome.
    store.ingest({"type":"ack","id":ident,"status":"succeeded","reason":""})
    assert store.state()["commands"][0]["status"] == "succeeded"


def test_unsent_command_expires(store):
    store.ingest(frame())
    store.create_command("clear","0123456789abcdef",1)
    store.clock = lambda:106
    assert store.state()["commands"][0]["status"] == "expired"


def test_disconnect_does_not_erase_mirror(store):
    store.ingest(frame())
    store.disconnected()
    assert not store.state()["online"]
    assert store.state()["device"]["entries"] == ["1234","5678"]
    with pytest.raises(ValueError, match="device_offline"):
        store.create_command("clear","0123456789abcdef",1)


def test_restart_keeps_cache_but_requires_heartbeat(tmp_path):
    path = tmp_path / "queue.db"
    first = Store(path, clock=lambda:100)
    first.ingest(frame())
    first.close()
    second = Store(path, clock=lambda:101)
    assert second.state()["device"]["revision"] == 1
    assert not second.state()["online"]
    second.close()


def test_out_of_order_and_reboot(store):
    store.ingest(frame(revision=4))
    with pytest.raises(ValueError, match="out of order"):
        store.ingest(frame(revision=3))
    store.ingest(frame(revision=0, boot="ffffffffffffffff"))
    assert store.state()["device"]["revision"] == 0


@pytest.mark.parametrize("change", [
    {"boot":"x"}, {"revision":-1}, {"revision":True}, {"uptime_ms":0x100000000},
    {"ready":"yes"}, {"entries":["<script>"]}, {"entries":["1234"]*25},
])
def test_bad_device_frames(store, change):
    with pytest.raises(ValueError):
        store.ingest({**frame(), **change})
    assert store.state()["device"] is None


def test_private_fields_not_stored(store):
    store.ingest({**frame(), "salt":"secret","card_number":"full-card"})
    assert "secret" not in json.dumps(store.state())
    assert "full-card" not in json.dumps(store.state())


def test_api_auth_and_no_optimistic_success(store):
    app = create_app(store, TOKEN, demo=False, port="")
    with TestClient(app) as client:
        assert client.get("/").status_code == 200
        assert client.get("/api/state").status_code == 401
        assert client.post("/api/login",json={"token":TOKEN}).status_code == 403
        assert client.post("/api/login",json={"token":"wrong"},headers=HEADERS).status_code == 401
        response = client.post("/api/login",json={"token":TOKEN},headers=HEADERS)
        assert response.status_code == 200
        assert "HttpOnly" in response.headers["set-cookie"]
        assert "SameSite=strict" in response.headers["set-cookie"]
        store.ingest(frame())
        command = {"action":"remove_head","boot":"0123456789abcdef","revision":1}
        assert client.post("/api/commands",json=command).status_code == 403
        response = client.post("/api/commands",json=command,headers=HEADERS)
        assert response.status_code == 202 and response.json()["status"] == "queued"
        assert client.get("/api/state").json()["device"]["entries"] == ["1234","5678"]
        assert client.post("/api/logout",headers=HEADERS).status_code == 200
        assert client.get("/api/state").status_code == 401


def test_requires_configured_secret(store):
    with pytest.raises(RuntimeError):
        create_app(store, "", demo=False, port="")
    with pytest.raises(RuntimeError):
        create_app(store, TOKEN, demo=True, port="COM3")


def test_song_index_is_a_slim_catalog():
    from maimai_queue.songs import INDEX
    text = INDEX.read_text(encoding="utf-8")
    assert INDEX.stat().st_size < 250_000
    payload = json.loads(text)
    assert payload["count"] == len(payload["songs"]) == 1306
    assert payload["commit"] == "f4b416f951ad327faee7d8eca9fdb661807078a2"
    assert payload["edition"] == "Ver.CN1.56-F"
    assert payload["source"] == "https://github.com/misumiaoi/maimaiDX-CN-songs-database"
    assert "maidata.json" == payload["file"]
    assert '"cover/' not in text


def test_preselect_solo_and_duo_from_real_catalog(store):
    app = create_app(store, TOKEN, demo=False, port="")
    with TestClient(app) as client:
        assert client.get("/api/songs", params={"q": "link"}).status_code == 401
        assert client.post("/api/login", json={"token": TOKEN}, headers=HEADERS).status_code == 200
        store.ingest(frame(entries=["0826", "3951", "7204"]))
        pre = client.get("/api/state").json()["preselect"]
        assert pre["mode"] == "solo" and pre["next"] == 0 and not pre["complete"]
        assert [slot["player"] for slot in pre["slots"]] == ["A", "A", "A"]
        assert pre["catalog"]["count"] == 1306
        assert client.get("/api/songs", params={"q": "   "}).json()["results"] == []
        hot = client.get("/api/songs", params={"q": "hot limit"}).json()["results"]
        assert hot[0]["title"] == "HOT LIMIT" and "光吉" in hot[0]["artist"]
        assert client.get("/api/songs", params={"q": "tmrevolution"}).json()["results"][0]["title"] == "HOT LIMIT"
        robot = client.get("/api/songs", params={"q": "ロボット"}).json()["results"]
        assert robot[0]["title"] == "ダンスロボットダンス"
        links = client.get("/api/songs", params={"q": "link"}).json()["results"]
        assert [song["title"] for song in links] == ["Link", "Link"]
        assert links[0]["artist"] != links[1]["artist"]
        ids = [hot[0]["id"], robot[0]["id"], links[0]["id"], links[1]["id"]]
        for song_id in ids[:3]:
            response = client.post("/api/preselect", json={"action": "pick", "song_id": song_id}, headers=HEADERS)
            assert response.status_code == 200
        solo = response.json()
        assert solo["complete"] and solo["labels"] == ["0826"]
        assert [slot["song"]["title"] for slot in solo["slots"]] == ["HOT LIMIT", "ダンスロボットダンス", "Link"]
        assert client.get("/api/state").json()["device"]["entries"] == ["0826", "3951", "7204"]
        blocked = client.post("/api/preselect", json={"action": "pick", "song_id": ids[3]}, headers=HEADERS)
        assert blocked.status_code == 409 and blocked.json()["detail"] == "set_full"
        duo = client.post("/api/preselect", json={"action": "mode", "mode": "duo"}, headers=HEADERS).json()
        assert [slot["player"] for slot in duo["slots"]] == ["A", "B", "A", "B"]
        assert all(slot["song"] is None for slot in duo["slots"])
        turns = []
        for song_id in ids:
            picked = client.post("/api/preselect", json={"action": "pick", "song_id": song_id}, headers=HEADERS).json()
            turns.append(picked["turn"])
        assert turns == ["B", "A", "B", None]
        assert picked["complete"] and picked["labels"] == ["0826", "3951"]
        assert [slot["player"] for slot in picked["slots"]] == ["A", "B", "A", "B"]
        store.ingest(frame(revision=2, entries=["1111", "2222"]))
        changed = client.get("/api/state").json()["preselect"]
        assert changed["queue_changed"] and changed["labels"] == ["0826", "3951"]
        bound = client.post("/api/preselect", json={"action": "bind"}, headers=HEADERS).json()
        assert bound["labels"] == ["1111", "2222"] and not bound["queue_changed"]
        undone = client.post("/api/preselect", json={"action": "undo"}, headers=HEADERS).json()
        assert undone["turn"] == "B" and not undone["complete"]
        cleared = client.post("/api/preselect", json={"action": "clear"}, headers=HEADERS).json()
        assert all(slot["song"] is None for slot in cleared["slots"])
        missing = client.post("/api/preselect", json={"action": "pick", "song_id": "0123456789abcdef"}, headers=HEADERS)
        assert missing.status_code == 404 and missing.json()["detail"] == "unknown_song"
