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
