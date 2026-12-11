import hmac
import os
from pathlib import Path
import secrets
import threading
import time
from contextlib import asynccontextmanager
from typing import Literal

from fastapi import Depends, FastAPI, HTTPException, Request, Response
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, ConfigDict, Field

from .service import DemoDevice, SerialDevice, Store
from .songs import Catalog, describe_preselect

STATIC = Path(__file__).with_name("static")


class Login(BaseModel):
    model_config = ConfigDict(extra="forbid")
    token: str = Field(min_length=1, max_length=512)


class Command(BaseModel):
    model_config = ConfigDict(extra="forbid")
    action: str
    boot: str = Field(pattern=r"^[0-9a-f]{16}$")
    revision: int = Field(ge=0, le=0xFFFFFFFF)


class Preselect(BaseModel):
    model_config = ConfigDict(extra="forbid")
    action: Literal["mode", "pick", "undo", "clear", "bind"]
    mode: Literal["solo", "duo"] | None = None
    song_id: str | None = Field(default=None, pattern=r"^[0-9a-f]{16}$")


def create_app(store=None, admin_token=None, demo=None, port=None):
    token = admin_token if admin_token is not None else os.getenv("MAIMAI_ADMIN_TOKEN", "")
    demo = (os.getenv("MAIMAI_DEMO") == "1") if demo is None else demo
    port = os.getenv("MAIMAI_SERIAL_PORT") if port is None else port
    if not token or len(token) < 16:
        raise RuntimeError("Set MAIMAI_ADMIN_TOKEN to a secret of at least 16 characters.")
    if demo and port:
        raise RuntimeError("Demo mode cannot be combined with a real serial port.")
    owned = store is None
    if owned:
        path = Path(os.getenv("MAIMAI_DB", "queue.sqlite3"))
        path.parent.mkdir(parents=True, exist_ok=True)
        store = Store(path)
    sessions = {}
    session_lock = threading.Lock()
    secure_cookie = os.getenv("MAIMAI_SECURE_COOKIE") == "1"
    catalog = Catalog()

    def preselect_view():
        record, entries = store.preselect_snapshot()
        return describe_preselect(record, entries, catalog)

    @asynccontextmanager
    async def lifespan(app):
        stop = threading.Event()
        adapter = DemoDevice(store, stop) if demo else SerialDevice(store, port, stop) if port else None
        thread = threading.Thread(target=adapter.run, daemon=True) if adapter else None
        if thread:
            thread.start()
        yield
        stop.set()
        if thread:
            thread.join(timeout=4)
        if owned:
            store.close()

    app = FastAPI(title="maimai queue", lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None)

    @app.middleware("http")
    async def headers(request, call_next):
        response = await call_next(request)
        response.headers["Cache-Control"] = "no-store"
        response.headers["X-Content-Type-Options"] = "nosniff"
        response.headers["Referrer-Policy"] = "no-referrer"
        response.headers["Content-Security-Policy"] = (
            "default-src 'self'; script-src 'self'; style-src 'self'; "
            "img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'")
        return response

    def require_user(request: Request):
        with session_lock:
            sid = request.cookies.get("mq_session")
            if sessions.get(sid, 0) <= time.time():
                sessions.pop(sid, None)
                raise HTTPException(401, "login_required")
        if request.method != "GET" and request.headers.get("X-Requested-With") != "maimai-admin":
            raise HTTPException(403, "invalid_request")

    @app.get("/")
    def home():
        return FileResponse(STATIC / "index.html")

    @app.post("/api/login")
    def login(body: Login, response: Response, request: Request):
        if request.headers.get("X-Requested-With") != "maimai-admin":
            raise HTTPException(403, "invalid_request")
        if not hmac.compare_digest(body.token.encode(), token.encode()):
            raise HTTPException(401, "invalid_token")
        now = time.time()
        sid = secrets.token_urlsafe(32)
        with session_lock:
            for expired in [key for key, end in sessions.items() if end <= now]:
                del sessions[expired]
            if len(sessions) >= 64:
                raise HTTPException(429, "too_many_sessions")
            sessions[sid] = now + 8 * 3600
        response.set_cookie("mq_session", sid, httponly=True, samesite="strict",
                            secure=secure_cookie, max_age=8 * 3600, path="/")
        return {"ok": True}

    @app.post("/api/logout", dependencies=[Depends(require_user)])
    def logout(request: Request, response: Response):
        with session_lock:
            sessions.pop(request.cookies.get("mq_session"), None)
        response.delete_cookie("mq_session", path="/")
        return {"ok": True}

    @app.get("/api/state", dependencies=[Depends(require_user)])
    def state():
        return {**store.state(), "demo": demo, "preselect": preselect_view()}

    @app.get("/api/songs", dependencies=[Depends(require_user)])
    def songs(q: str = "", limit: int = 15):
        return {"query": q, "results": catalog.search(q, limit), "catalog": catalog.meta}

    @app.post("/api/preselect", dependencies=[Depends(require_user)])
    def preselect(body: Preselect):
        if body.action == "pick":
            if not catalog.get(body.song_id or ""):
                raise HTTPException(404, "unknown_song")
        try:
            record, entries = store.apply_preselect(body.action, body.mode, body.song_id)
        except ValueError as exc:
            code = str(exc)
            status = 409 if code in ("set_full", "nothing_to_undo") else 400
            raise HTTPException(status, code) from exc
        return describe_preselect(record, entries, catalog)

    @app.post("/api/commands", status_code=202, dependencies=[Depends(require_user)])
    def command(body: Command):
        try:
            ident = store.create_command(body.action, body.boot, body.revision)
        except ValueError as exc:
            raise HTTPException(409, str(exc)) from exc
        return {"id": ident, "status": "queued"}

    app.mount("/static", StaticFiles(directory=STATIC), name="static")
    return app


def main():
    import uvicorn
    uvicorn.run(create_app(), host=os.getenv("MAIMAI_HOST", "127.0.0.1"),
                port=int(os.getenv("MAIMAI_PORT", "3000")))


if __name__ == "__main__":
    main()
