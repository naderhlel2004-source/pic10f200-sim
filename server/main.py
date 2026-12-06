"""server/main.py - API FastAPI du dashboard PIC10F200.

Une seule instance du simulateur reste en memoire (pilotee via ctypes) pour
permettre le pas a pas entre deux requetes.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
import threading
from pathlib import Path
from typing import Optional

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel, Field
import logging

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from p10_agent import (  # noqa: E402
    Agent, AgentConfig, LLMUnavailable, check_asm_source, make_provider,
)
from p10sim import P10Error, P10Sim  # noqa: E402

# Charge .env a la racine si present (ex. GEMINI_API_KEY)
_ENV_FILE = ROOT / ".env"
if _ENV_FILE.is_file():
    for _line in _ENV_FILE.read_text(encoding="utf-8").splitlines():
        _line = _line.strip()
        if _line and not _line.startswith("#") and "=" in _line:
            _k, _v = _line.split("=", 1)
            os.environ.setdefault(_k.strip(), _v.strip().strip('"').strip("'"))

app = FastAPI(title="PIC10F200 dashboard")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["http://localhost:5173", "http://127.0.0.1:5173"],
    allow_methods=["*"],
    allow_headers=["*"],
)
class _QuietPending(logging.Filter):
    def filter(self, record: logging.LogRecord) -> bool:
        return "/api/chat/pending" not in record.getMessage()


logging.getLogger("uvicorn.access").addFilter(_QuietPending())

sim = P10Sim()
lock = threading.Lock()       # une seule requete a la fois sur le simulateur
chat_lock = threading.Lock()  # une seule question IA a la fois, sans bloquer le simulateur
_agent: Optional[Agent] = None

# --- Confirmation humaine des actions de l'agent (assemblage) ---------------
CONFIRM_TIMEOUT_S = 90.0
_confirm_mu = threading.Lock()
_confirm_seq = 0
_confirm_cur: Optional[dict] = None


def _ui_confirm(question: str) -> bool:
    """Appelé par l'agent (thread de /api/chat) : attend la réponse du dashboard."""
    global _confirm_seq, _confirm_cur
    with _confirm_mu:
        _confirm_seq += 1
        item = {"id": _confirm_seq, "question": question,
                "event": threading.Event(), "approved": False}
        _confirm_cur = item
    answered = item["event"].wait(CONFIRM_TIMEOUT_S)
    with _confirm_mu:
        if _confirm_cur is item:
            _confirm_cur = None
    return bool(answered and item["approved"])


def _get_agent() -> Agent:
    global _agent
    if _agent is None:
        cfg_path = ROOT / "config.json"
        cfg = AgentConfig.load(str(cfg_path) if cfg_path.is_file() else None)
        cfg.workdir = str(ROOT / cfg.workdir)
        cfg.log_path = str(ROOT / cfg.log_path)
        _agent = Agent(sim, make_provider(cfg), cfg, confirm=lambda _q: True, sim_lock=lock)
    return _agent


# Format gpasm attendu : fichier.asm:12:Error[113]  message
DIAG = re.compile(
    r"^(?P<file>.*?):(?P<line>\d+):(?P<level>Error|Warning|Message)"
    r"\[(?P<code>\d+)\]\s*(?P<text>.*)$"
)


class AssembleReq(BaseModel):
    source: str = Field(max_length=100_000)


class RunReq(BaseModel):
    cycles: int = Field(1000, ge=1, le=5_000_000)


class StepReq(BaseModel):
    n: int = Field(1, ge=1, le=100_000)


class PinReq(BaseModel):
    pin: int = Field(ge=0, le=3)
    level: int = Field(ge=-1, le=1)


class ChatReq(BaseModel):
    message: str = Field(min_length=1, max_length=16_000)

class ConfirmReq(BaseModel):
    id: int
    approve: bool

def snapshot() -> dict:
    st = sim.state()
    try:
        nxt = sim.disassemble(int(st["pc"], 16))
    except (P10Error, ValueError):
        nxt = None
    return {
        "state": st,
        "trace": sim.trace(),
        "events": sim.events().get("events", []),
        "next": nxt,
    }


@app.get("/")
def root() -> dict:
    return {"status": "ok", "dashboard": "http://127.0.0.1:5173"}


@app.exception_handler(P10Error)
async def p10_error_handler(_request, exc: P10Error):
    from fastapi.responses import JSONResponse
    return JSONResponse(status_code=400, content={"error": exc.message, "code": exc.code})


@app.post("/api/assemble")
def assemble(req: AssembleReq) -> dict:
    bad = check_asm_source(req.source)
    if bad:
        err = {"file": "prog.asm", "line": bad[0], "level": "Error", "code": "0", "text": bad[1]}
        return {"ok": False, "errors": [err], "warnings": [], "raw": f"ligne {bad[0]} : {bad[1]}"}

    with tempfile.TemporaryDirectory() as tmp:
        asm = Path(tmp) / "prog.asm"
        hexf = Path(tmp) / "prog.hex"
        asm.write_text(req.source, encoding="utf-8")
        try:
            proc = subprocess.run(
                ["gpasm", "-p", "p10f200", "-o", str(hexf), str(asm)],
                capture_output=True, text=True, timeout=15, cwd=tmp,
            )
        except FileNotFoundError:
            raise HTTPException(500, "gpasm introuvable (sudo apt install gputils)")
        except subprocess.TimeoutExpired:
            raise HTTPException(504, "gpasm : delai depasse")

        raw = (proc.stdout + proc.stderr).replace(str(asm), "prog.asm")
        diags = []
        for line in raw.splitlines():
            m = DIAG.match(line.strip())
            if m:
                d = m.groupdict()
                d["line"] = int(d["line"])
                diags.append(d)

        errors = [d for d in diags if d["level"] == "Error"]
        warnings = [d for d in diags if d["level"] == "Warning" and d["code"] != "215"]
        if proc.returncode != 0 or not hexf.exists():
            return {"ok": False, "errors": errors, "warnings": warnings, "raw": raw}

        with lock:
            sim.load_hex_text(hexf.read_text())
            sim.clear_trace()
            if _agent is not None:
                _agent.set_loaded_program("dashboard_editor.asm")
            snap = snapshot()
    return {"ok": True, "errors": errors, "warnings": warnings, "raw": raw, **snap}


@app.post("/api/run")
def run(req: RunReq) -> dict:
    with lock:
        stop = sim.run(req.cycles)
        return {"stop": stop, **snapshot()}


@app.post("/api/step")
def step(req: StepReq) -> dict:
    with lock:
        used = sim.step(req.n)
        return {"cycles_used": used, **snapshot()}


@app.post("/api/reset")
def reset() -> dict:
    with lock:
        sim.reset()
        sim.clear_trace()
        return snapshot()


@app.post("/api/pin")
def set_pin(req: PinReq) -> dict:
    with lock:
        sim.set_pin(req.pin, req.level)
        return snapshot()


@app.get("/api/state")
def get_state() -> dict:
    with lock:
        return snapshot()


@app.post("/api/chat")
def chat(req: ChatReq) -> dict:
    if not chat_lock.acquire(blocking=False):
        raise HTTPException(409, "Une question IA est deja en cours")
    try:
        with lock:
            try:
                agent = _get_agent()
            except (LLMUnavailable, ValueError, OSError) as exc:
                raise HTTPException(500, f"Configuration LLM invalide : {exc}")
            words = sum(1 for a in range(255) if sim.read_rom(a) != 0x0FFF)
            if words > 0 and not agent.context_note:
                agent.set_loaded_program("programme_en_memoire")
        reply = agent.ask(req.message)   # le verrou du simulateur n'est pris que par les outils
        with lock:
            snap = snapshot()
        return {"reply": reply, "source": agent.editor_source, **snap}
    finally:
        chat_lock.release()


@app.post("/api/chat/reset")
def chat_reset() -> dict:
    global _agent
    if not chat_lock.acquire(blocking=False):
        raise HTTPException(409, "Une question IA est en cours")
    try:
        _agent = None
    finally:
        chat_lock.release()
    return {"ok": True}

@app.get("/api/chat/pending")
def chat_pending() -> dict:
    with _confirm_mu:
        cur = _confirm_cur
        return {"pending": {"id": cur["id"], "question": cur["question"]} if cur else None}


@app.post("/api/chat/confirm")
def chat_confirm(req: ConfirmReq) -> dict:
    with _confirm_mu:
        cur = _confirm_cur
        if cur is None or cur["id"] != req.id:
            raise HTTPException(404, "aucune confirmation en attente (délai dépassé ?)")
        cur["approved"] = req.approve
        cur["event"].set()
    return {"ok": True}

EXAMPLES_DIR = ROOT / "examples" / "asm"


@app.get("/api/examples")
def list_examples():
    return {"examples": sorted(p.stem for p in EXAMPLES_DIR.glob("*.asm"))}


@app.get("/api/examples/{name}")
def get_example(name: str):
    path = EXAMPLES_DIR / f"{name}.asm"
    if not re.fullmatch(r"[A-Za-z0-9_]+", name) or not path.is_file():
        raise HTTPException(status_code=404, detail="exemple inconnu")
    return {"name": name, "source": path.read_text(encoding="utf-8")}