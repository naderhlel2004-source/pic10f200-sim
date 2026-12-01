"""p10sim.py - liaison Python (ctypes) de la bibliotheque du simulateur PIC10F200.

Exemple minimal (F30) :

    from p10sim import P10Sim
    sim = P10Sim()
    sim.load_hex("examples/hex/blink.hex")
    sim.run(2000)
    print(sim.state()["pc"], sim.trace()["edges"][:3])

La bibliotheque est cherchee dans : la variable d'environnement P10_LIB, puis
build/libpic10sim.(so|dll|dylib) relativement a la racine du projet.
"""
from __future__ import annotations

import ctypes
import json
import os
import sys
from pathlib import Path
from typing import Any, Optional

# Codes de retour (identiques a p10_status_t)
P10_OK, P10_ERR_ARG, P10_ERR_HEX_SYNTAX, P10_ERR_HEX_CHECKSUM, P10_ERR_RANGE, \
    P10_ERR_STATE, P10_ERR_BUFFER, P10_ERR_IO, P10_ERR_FULL = range(9)

RESET_POR, RESET_MCLR, RESET_WDT = 0, 1, 2
STOP_NAMES = {0: "none", 1: "cycles", 2: "breakpoint", 3: "sleep", 4: "loop"}

_ROOT = Path(__file__).resolve().parent.parent


class P10Error(RuntimeError):
    """Erreur retournee par la bibliotheque (code + message)."""

    def __init__(self, code: int, message: str, where: str = "") -> None:
        super().__init__(f"{where}: {message} (code {code})" if where else f"{message} (code {code})")
        self.code = code
        self.message = message


def _find_library() -> str:
    env = os.environ.get("P10_LIB")
    if env:
        return env
    ext = "dll" if sys.platform.startswith("win") else "dylib" if sys.platform == "darwin" else "so"
    candidate = _ROOT / "build" / f"libpic10sim.{ext}"
    if candidate.exists():
        return str(candidate)
    raise FileNotFoundError(
        f"bibliotheque introuvable ({candidate}) : lancez `make lib` ou definissez P10_LIB")


class P10Sim:
    """Une instance independante du simulateur (contexte opaque cote C)."""

    def __init__(self, lib_path: Optional[str] = None, json_buffer: int = 1 << 20) -> None:
        self._lib = ctypes.CDLL(lib_path or _find_library())
        self._json_buffer = json_buffer
        lib = self._lib
        c_void_p, c_int, c_uint, c_u32, c_u64 = (ctypes.c_void_p, ctypes.c_int, ctypes.c_uint,
                                                 ctypes.c_uint32, ctypes.c_uint64)
        c_char_p, c_size_t = ctypes.c_char_p, ctypes.c_size_t

        def sig(name: str, restype: Any, *argtypes: Any) -> None:
            fn = getattr(lib, name)
            fn.restype = restype
            fn.argtypes = list(argtypes)

        sig("p10_create", c_void_p)
        sig("p10_destroy", None, c_void_p)
        sig("p10_reset", c_int, c_void_p, c_int)
        sig("p10_configure", c_int, c_void_p, c_int, c_int, c_u32, c_int)
        sig("p10_load_hex", c_int, c_void_p, c_char_p)
        sig("p10_load_hex_buffer", c_int, c_void_p, c_char_p)
        sig("p10_read_rom", c_int, c_void_p, c_uint, ctypes.POINTER(ctypes.c_uint16))
        sig("p10_disassemble", c_int, c_void_p, c_uint, ctypes.c_char_p, c_size_t)
        sig("p10_step", c_int, c_void_p, c_u32, ctypes.POINTER(c_u64))
        sig("p10_run", c_int, c_void_p, c_u64, ctypes.POINTER(c_int))
        sig("p10_set_breakpoint", c_int, c_void_p, c_uint)
        sig("p10_clear_breakpoint", c_int, c_void_p, c_uint)
        sig("p10_set_pin", c_int, c_void_p, c_int, c_int)
        sig("p10_schedule_pin", c_int, c_void_p, c_u64, c_int, c_int)
        sig("p10_get_state_json", c_int, c_void_p, ctypes.c_char_p, c_size_t)
        sig("p10_get_trace_json", c_int, c_void_p, ctypes.c_char_p, c_size_t)
        sig("p10_get_events_json", c_int, c_void_p, ctypes.c_char_p, c_size_t)
        sig("p10_clear_trace", c_int, c_void_p)
        sig("p10_render_text", c_int, c_void_p, ctypes.c_char_p, c_size_t)
        sig("p10_strerror", c_char_p, c_int)
        sig("p10_version", c_char_p)
        sig("p10_schema_version", c_int)

        self._ctx = lib.p10_create()
        if not self._ctx:
            raise MemoryError("p10_create a echoue")

    # -- gestion de la ressource --------------------------------------
    def close(self) -> None:
        if getattr(self, "_ctx", None):
            self._lib.p10_destroy(self._ctx)
            self._ctx = None

    def __enter__(self) -> "P10Sim":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    def __del__(self) -> None:  # pragma: no cover - filet de securite
        try:
            self.close()
        except Exception:
            pass

    # -- utilitaires --------------------------------------------------
    def _check(self, rc: int, where: str) -> None:
        if rc != P10_OK:
            msg = self._lib.p10_strerror(rc).decode("utf-8")
            raise P10Error(rc, msg, where)

    def _json(self, fn_name: str) -> dict:
        if not self._ctx:
            raise ValueError("simulateur ferme")
        size = 1 << 16
        while True:
            buf = ctypes.create_string_buffer(size)
            rc = getattr(self._lib, fn_name)(self._ctx, buf, size)
            if rc == P10_ERR_BUFFER and size < self._json_buffer:
                size *= 4          # tampon trop petit : on reessaie plus grand
                continue
            self._check(rc, fn_name)
            return json.loads(buf.value.decode("utf-8"))

    def _live(self) -> int:
        if not self._ctx:
            raise ValueError("simulateur ferme")
        return self._ctx

    # -- API ----------------------------------------------------------
    @property
    def version(self) -> str:
        return self._lib.p10_version().decode("utf-8")

    @property
    def schema_version(self) -> int:
        return int(self._lib.p10_schema_version())

    def reset(self, cause: int = RESET_POR) -> None:
        self._check(self._lib.p10_reset(self._live(), cause), "reset")

    def configure(self, mclre: bool = False, wdte: bool = False,
                  wdt_period_cycles: int = 0, calibration: int = -1) -> None:
        self._check(self._lib.p10_configure(self._live(), int(mclre), int(wdte),
                                            wdt_period_cycles, calibration), "configure")

    def load_hex(self, path: str) -> None:
        self._check(self._lib.p10_load_hex(self._live(), str(path).encode("utf-8")), "load_hex")

    def load_hex_text(self, text: str) -> None:
        self._check(self._lib.p10_load_hex_buffer(self._live(), text.encode("utf-8")), "load_hex")

    def read_rom(self, addr: int) -> int:
        word = ctypes.c_uint16()
        self._check(self._lib.p10_read_rom(self._live(), addr, ctypes.byref(word)), "read_rom")
        return int(word.value)

    def disassemble(self, addr: int) -> str:
        buf = ctypes.create_string_buffer(64)
        self._check(self._lib.p10_disassemble(self._live(), addr, buf, 64), "disassemble")
        return buf.value.decode("utf-8")

    def step(self, n: int = 1) -> int:
        cycles = ctypes.c_uint64()
        self._check(self._lib.p10_step(self._live(), n, ctypes.byref(cycles)), "step")
        return int(cycles.value)

    def run(self, max_cycles: int) -> str:
        reason = ctypes.c_int()
        self._check(self._lib.p10_run(self._live(), max_cycles, ctypes.byref(reason)), "run")
        return STOP_NAMES.get(reason.value, str(reason.value))

    def set_breakpoint(self, addr: int) -> None:
        self._check(self._lib.p10_set_breakpoint(self._live(), addr), "set_breakpoint")

    def clear_breakpoint(self, addr: int) -> None:
        self._check(self._lib.p10_clear_breakpoint(self._live(), addr), "clear_breakpoint")

    def set_pin(self, pin: int, level: int) -> None:
        """level : 0, 1 ou -1 (broche non pilotee)."""
        self._check(self._lib.p10_set_pin(self._live(), pin, level), "set_pin")

    def schedule_pin(self, cycle: int, pin: int, level: int) -> None:
        self._check(self._lib.p10_schedule_pin(self._live(), cycle, pin, level), "schedule_pin")

    def state(self) -> dict:
        return self._json("p10_get_state_json")

    def trace(self) -> dict:
        return self._json("p10_get_trace_json")

    def events(self) -> dict:
        """Retourne puis vide la file d'evenements du simulateur."""
        return self._json("p10_get_events_json")

    def clear_trace(self) -> None:
        self._check(self._lib.p10_clear_trace(self._live()), "clear_trace")

    def render_text(self) -> str:
        size = 1 << 16
        buf = ctypes.create_string_buffer(size)
        self._check(self._lib.p10_render_text(self._live(), buf, size), "render_text")
        return buf.value.decode("utf-8")


if __name__ == "__main__":  # exemple d'utilisation (F30)
    path = sys.argv[1] if len(sys.argv) > 1 else str(_ROOT / "examples" / "hex" / "blink.hex")
    with P10Sim() as sim:
        sim.load_hex(path)
        print("arret :", sim.run(500))
        st = sim.state()
        print("cycles =", st["cycles"], " pc =", st["pc"], " w =", st["w"])
        print("fronts :", sim.trace()["edges"][:4])
        print(sim.render_text())
