"""server/main.py - API FastAPI du dashboard PIC10F200.

Une seule instance du simulateur reste en memoire (pilotee via ctypes) pour
permettre le pas a pas entre deux requetes.
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel, Field

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from p10sim import P10Error, P10Sim  # noqa: E402

app = FastAPI(title="PIC10F200 dashboard")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["http://localhost:5173", "http://127.0.0.1:5173"],
    allow_methods=["*"],
    allow_headers=["*"],
)

sim = P10Sim()
lock = threading.Lock()  # une seule requete a la fois sur le simulateur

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


@app.exception_handler(P10Error)
async def p10_error_handler(_request, exc: P10Error):
    from fastapi.responses import JSONResponse
    return JSONResponse(status_code=400, content={"error": exc.message, "code": exc.code})


@app.post("/api/assemble")
def assemble(req: AssembleReq) -> dict:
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


@app.get("/api/state")
def get_state() -> dict:
    with lock:
        return snapshot()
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
