"""p10_agent.py - agent IA du simulateur PIC10F200 (module 6 du cahier des charges).

Principe directeur (par. 8.2) : les resultats techniques proviennent du
simulateur. L'agent agit *uniquement* en appelant l'API de la bibliotheque
(outils ci-dessous) ; le LLM propose du code et des explications mais ne peut
pas produire un etat d'execution. Toute valeur citee dans la reponse finale
est verifiee contre ce que le simulateur a effectivement retourne (F39).

Garde-fous : validation utilisateur avant toute ecriture de fichier ou
lancement d'un outil externe (F40), journal sans cle d'acces (F41), mode
degrade sans LLM (F42), fournisseur/modele/delai/plafonds configurables et cle
lue dans l'environnement (F43, NF08), nombre d'iterations borne (F37).
"""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
from p10sim import P10Error, P10Sim  # noqa: E402

SYSTEM_PROMPT = """Tu es l'assistant du simulateur du microcontroleur PIC10F200 (Microchip, DS40001239F).
Perimetre strict : le PIC10F200 uniquement. Limites du composant : 256 mots de programme
de 12 bits, 16 octets de RAM (0x10-0x1F), pile materielle a 2 niveaux, 33 instructions
(pas de ADDLW ni SUBLW), horloge interne 4 MHz (1 instruction = 1 us, 2 cycles pour les
sauts et les tests vrais), 4 broches GP0-GP3 (GP3 entree seule).
Regles imperatives :
1. Toute valeur d'execution (registre, cycle, niveau de broche, evenement) que tu affirmes doit
   provenir d'un appel d'outil dans cette session. Ne devine jamais un etat : appelle l'outil.
2. Pour ecrire un programme : calcule d'abord le cout en cycles (voir regle 6), redige le code
   assembleur (gpasm, p=10f200), appelle `assemble`, charge le HEX avec `load_hex`, execute avec
   `run`, puis compare la mesure a la valeur demandee. Si l'ecart depasse la tolerance donnee
   (10 % par defaut), corrige le code et recommence dans la limite d'iterations autorisee, sans
   repondre avant. Ne presente jamais une mesure hors tolerance comme un succes.
3. Pour deboguer : utilise get_events, get_state, get_trace et disassemble, puis cite le cycle,
   le PC et les registres concernes.
4. Si un outil echoue, n'en deduis pas que le simulateur est vide : verifie d'abord avec get_state
   ou disassemble avant de conclure qu'aucun programme n'est charge.
5. Signale tout depassement des limites du composant. Reponds en francais, de facon concise.
6. gpasm : la base par defaut est l'HEXADECIMAL ('movlw 30' charge 0x30 = 48). Ecris toujours les
   decimaux avec d'NN' ou .NN, les binaires avec b'...'. Temporisation : une boucle
   `decfsz f,F` + `goto` avec compteur N coute 3*(N-1)+2 cycles (N=0 donne 256) ; ajoute les
   instructions voisines (movlw, movwf, bsf/bcf, xorwf = 1 cycle ; goto, call, retlw = 2) et des
   `nop` pour ajuster.
7. Inclus toujours `__CONFIG _MCLRE_OFF & _CP_OFF & _WDT_OFF` (sauf demande contraire) et
   affiche le code assembleur final dans ta reponse. Avant `tris GPIO`, charge toujours W
   explicitement (movlw b'1110' pour GP0 en sortie) : ne te fie jamais a la valeur de W au
   demarrage.
8. `run` retourne pin_periods (periode mesuree par le simulateur, par broche) : utilise-la pour
   comparer a la cible ; n'appelle get_trace que si tu as besoin du detail des fronts.
   Chaque appel d'outil est compte : n'appelle pas get_state ou get_trace sans besoin.
9. Ne montre pas tes hesitations : donne directement la mesure, l'ecart en % et le code final."""


# ----------------------------------------------------------------------
# Configuration (F43)
# ----------------------------------------------------------------------
@dataclass
class AgentConfig:
    provider: str = "anthropic"
    model: str = "claude-sonnet-5-5"
    api_url: str = "https://api.anthropic.com/v1/messages"
    api_key_env: str = "ANTHROPIC_API_KEY"
    timeout_s: float = 60.0
    max_tokens: int = 2000
    max_llm_calls: int = 12          # plafond d'appels au LLM par question
    max_iterations: int = 5          # plafond de la boucle assemblage/test (F37)
    max_total_s: float = 120.0       # duree totale maximale d'une question (tous appels LLM compris)
    thinking_level: str = ""         # Gemini 3+ : "low", "medium" ou "high" ; vide = defaut du modele
    assembler: str = "gpasm"
    workdir: str = "agent_work"
    log_path: str = "agent_log.jsonl"

    @staticmethod
    def load(path: Optional[str]) -> "AgentConfig":
        cfg = AgentConfig()
        if path:
            data = json.loads(Path(path).read_text(encoding="utf-8"))
            known = {f for f in cfg.__dataclass_fields__}
            for key, value in data.items():
                if key in known:
                    setattr(cfg, key, value)
        return cfg


class LLMUnavailable(RuntimeError):
    """Reseau coupe, quota epuise, cle absente : l'agent passe en mode degrade."""


# ----------------------------------------------------------------------
# Journal des echanges, sans cle d'acces (F41, NF08)
# ----------------------------------------------------------------------
class Journal:
    def __init__(self, path: Optional[str], secrets: Optional[List[str]] = None) -> None:
        self.path = Path(path) if path else None
        self.secrets = [s for s in (secrets or []) if s]
        self.entries: List[dict] = []

    def _scrub(self, text: str) -> str:
        for secret in self.secrets:
            text = text.replace(secret, "***")
        return text

    def log(self, kind: str, **data: Any) -> None:
        entry = {"ts": round(time.time(), 3), "kind": kind, **data}
        line = self._scrub(json.dumps(entry, ensure_ascii=False, default=str))
        self.entries.append(json.loads(line))
        if self.path:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            with self.path.open("a", encoding="utf-8") as fh:
                fh.write(line + "\n")


# ----------------------------------------------------------------------
# Fournisseurs de LLM (interface isolee pour pouvoir en changer)
# ----------------------------------------------------------------------
class Provider:
    def chat(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        """Retourne {"text": str, "tool_calls": [{"id","name","input"}], "content": [blocs]}."""
        raise NotImplementedError


class MockProvider(Provider):
    """LLM simule (reponses pre-enregistrees) pour des tests reproductibles."""

    def __init__(self, script: List[Any], fail: bool = False) -> None:
        self.script = list(script)
        self.fail = fail
        self.requests: List[dict] = []

    def chat(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        self.requests.append({"system": system, "messages": json.loads(json.dumps(messages)), "tools": tools})
        if self.fail:
            raise LLMUnavailable("LLM simule indisponible")
        if not self.script:
            raise LLMUnavailable("script du LLM simule epuise")
        item = self.script.pop(0)
        resp = item(messages) if callable(item) else item
        content: List[dict] = []
        if resp.get("text"):
            content.append({"type": "text", "text": resp["text"]})
        calls = []
        for i, call in enumerate(resp.get("tool_calls", [])):
            call = {"id": call.get("id", f"toolu_mock_{len(self.requests)}_{i}"),
                    "name": call["name"], "input": call.get("input", {})}
            calls.append(call)
            content.append({"type": "tool_use", **call})
        return {"text": resp.get("text", ""), "tool_calls": calls, "content": content}


class AnthropicProvider(Provider):
    """API Messages d'Anthropic (HTTPS, cle lue dans l'environnement)."""

    def __init__(self, cfg: AgentConfig) -> None:
        if not cfg.api_url.lower().startswith("https://"):
            raise ValueError("NF08 : l'URL du LLM doit etre en HTTPS")
        self.cfg = cfg

    def api_key(self) -> str:
        key = os.environ.get(self.cfg.api_key_env, "")
        if not key:
            raise LLMUnavailable(f"cle d'acces absente (variable d'environnement {self.cfg.api_key_env})")
        return key

    def build_payload(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        return {"model": self.cfg.model, "max_tokens": self.cfg.max_tokens, "system": system,
                "messages": messages, "tools": tools}

    def chat(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        key = self.api_key()
        body = json.dumps(self.build_payload(system, messages, tools)).encode("utf-8")
        req = urllib.request.Request(self.cfg.api_url, data=body, method="POST", headers={
            "content-type": "application/json", "x-api-key": key,
            "anthropic-version": "2023-06-01"})
        try:
            with urllib.request.urlopen(req, timeout=self.cfg.timeout_s) as resp:
                data = json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as exc:
            raise LLMUnavailable(f"erreur HTTP {exc.code} du fournisseur") from None
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            raise LLMUnavailable(f"fournisseur injoignable : {type(exc).__name__}") from None
        except json.JSONDecodeError:
            raise LLMUnavailable("reponse du fournisseur illisible") from None
        content = data.get("content", [])
        text = "".join(b.get("text", "") for b in content if b.get("type") == "text")
        calls = [{"id": b["id"], "name": b["name"], "input": b.get("input", {})}
                 for b in content if b.get("type") == "tool_use"]
        return {"text": text, "tool_calls": calls, "content": content}


class GeminiProvider(Provider):
    """API generateContent de Google Gemini (HTTPS, cle lue dans l'environnement).

    L'agent garde en interne le format de messages d'Anthropic (blocs text /
    tool_use / tool_result) ; ce fournisseur le convertit a l'aller et au
    retour. Les signatures de reflexion (thoughtSignature) des appels de
    fonction sont conservees telles quelles : les modeles Gemini 3 et plus les
    exigent a chaque etape (sinon erreur 400).
    """

    MAX_RETRIES = 2          # nouvelles tentatives sur 429 (limite par minute) et 503 (surcharge)
    MAX_WAIT_S = 60.0        # on n'attend jamais plus longtemps que cela
    BACKOFF_503_S = 5.0      # attente de base apres un 503, multipliee par le numero de tentative

    def __init__(self, cfg: AgentConfig, sleep: Callable[[float], None] = time.sleep) -> None:
        if not cfg.api_url.lower().startswith("https://"):
            raise ValueError("NF08 : l'URL du LLM doit etre en HTTPS")
        self.cfg = cfg
        self._sleep = sleep
        self._counter = 0

    def api_key(self) -> str:
        key = os.environ.get(self.cfg.api_key_env, "")
        if not key:
            raise LLMUnavailable(f"cle d'acces absente (variable d'environnement {self.cfg.api_key_env})")
        return key

    # -- conversion des outils et des messages --------------------------
    @staticmethod
    def convert_tools(tools: List[dict]) -> List[dict]:
        decls = []
        for t in tools:
            decl: dict = {"name": t["name"], "description": t["description"]}
            schema = t.get("input_schema", {})
            if schema.get("properties"):      # Gemini refuse un objet sans proprietes
                params = {"type": "object", "properties": schema["properties"]}
                if schema.get("required"):
                    params["required"] = schema["required"]
                decl["parameters"] = params
            decls.append(decl)
        return [{"functionDeclarations": decls}]

    @staticmethod
    def convert_messages(messages: List[dict]) -> List[dict]:
        contents: List[dict] = []
        names: Dict[str, tuple] = {}          # id d'appel -> (nom de la fonction, id fourni par Gemini ?)
        for msg in messages:
            blocks = msg["content"]
            if isinstance(blocks, str):
                blocks = [{"type": "text", "text": blocks}]
            parts: List[dict] = []
            for b in blocks:
                kind = b.get("type")
                if kind == "text":
                    if b.get("text"):
                        tpart: dict = {"text": b["text"]}
                        if b.get("thought_signature"):
                            tpart["thoughtSignature"] = b["thought_signature"]
                        parts.append(tpart)
                elif kind == "tool_use":
                    native = bool(b.get("gemini_id"))
                    names[b["id"]] = (b["name"], native)
                    call: dict = {"name": b["name"], "args": b.get("input", {})}
                    if native:
                        call["id"] = b["id"]            # Gemini 3+ : l'id doit revenir tel quel
                    part: dict = {"functionCall": call}
                    if b.get("thought_signature"):
                        part["thoughtSignature"] = b["thought_signature"]
                    parts.append(part)
                elif kind == "tool_result":
                    try:
                        value = json.loads(b["content"])
                    except (TypeError, ValueError):
                        value = b["content"]
                    resp = value if isinstance(value, dict) else {"result": value}
                    fname, native = names.get(b["tool_use_id"], ("unknown", False))
                    fr: dict = {"name": fname, "response": resp}
                    if native:
                        fr["id"] = b["tool_use_id"]
                    parts.append({"functionResponse": fr})
            if parts:
                contents.append({"role": "model" if msg["role"] == "assistant" else "user", "parts": parts})
        return contents

    def build_payload(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        gen: dict = {"maxOutputTokens": self.cfg.max_tokens}
        if self.cfg.thinking_level:
            gen["thinkingConfig"] = {"thinkingLevel": self.cfg.thinking_level}
        return {"system_instruction": {"parts": [{"text": system}]},
                "contents": self.convert_messages(messages),
                "tools": self.convert_tools(tools),
                "generationConfig": gen}

    def _url(self) -> str:
        return self.cfg.api_url.replace("{model}", self.cfg.model)

    @staticmethod
    def _retry_delay(body: bytes) -> Optional[float]:
        """Delai propose par Google dans l'erreur 429 ('retryDelay': '22s'), ou None."""
        try:
            for d in json.loads(body.decode("utf-8")).get("error", {}).get("details", []):
                delay = d.get("retryDelay")
                if delay:
                    return float(str(delay).rstrip("s"))
        except (ValueError, AttributeError):
            pass
        return None

    def chat(self, system: str, messages: List[dict], tools: List[dict]) -> dict:
        key = self.api_key()
        body = json.dumps(self.build_payload(system, messages, tools)).encode("utf-8")
        data: dict = {}
        for attempt in range(self.MAX_RETRIES + 1):
            req = urllib.request.Request(self._url(), data=body, method="POST", headers={
                "content-type": "application/json", "x-goog-api-key": key})
            try:
                with urllib.request.urlopen(req, timeout=self.cfg.timeout_s) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                break
            except urllib.error.HTTPError as exc:
                raw = exc.read() if hasattr(exc, "read") else b""
                if exc.code == 429 and attempt < self.MAX_RETRIES:
                    delay = self._retry_delay(raw)
                    if delay is not None and delay <= self.MAX_WAIT_S:
                        self._sleep(delay + 1)
                        continue
                if exc.code == 503 and attempt < self.MAX_RETRIES:
                    self._sleep(self.BACKOFF_503_S * (attempt + 1))
                    continue
                hint = {400: " (requete refusee : verifier le modele et la cle)",
                        403: " (acces refuse : cle invalide ou projet restreint)",
                        404: " (modele introuvable : verifier le nom dans config.json)",
                        429: " (quota gratuit epuise : attendre ou changer de modele)",
                        503: " (modele surcharge : reessayer plus tard ou changer de modele)"}.get(exc.code, "")
                raise LLMUnavailable(f"erreur HTTP {exc.code} du fournisseur{hint}") from None
            except (urllib.error.URLError, TimeoutError, OSError) as exc:
                raise LLMUnavailable(f"fournisseur injoignable : {type(exc).__name__}") from None
            except json.JSONDecodeError:
                raise LLMUnavailable("reponse du fournisseur illisible") from None
        cands = data.get("candidates") or []
        parts = (cands[0].get("content", {}).get("parts") or []) if cands else []
        if not parts:
            reason = (cands[0].get("finishReason") if cands
                      else data.get("promptFeedback", {}).get("blockReason")) or "inconnue"
            raise LLMUnavailable(f"reponse vide du fournisseur (raison : {reason} ; "
                                 "si MAX_TOKENS, augmenter max_tokens)")
        content: List[dict] = []
        calls: List[dict] = []
        text = ""
        for p in parts:
            if p.get("thought"):                # resume de reflexion : jamais reinjecte comme texte
                continue
            if "functionCall" in p:
                self._counter += 1
                fc = p["functionCall"]
                native_id = fc.get("id")            # Gemini 3+ renvoie toujours un id
                call = {"id": native_id or f"gemini_call_{self._counter}", "name": fc["name"],
                        "input": fc.get("args", {})}
                calls.append(call)
                block = {"type": "tool_use", **call}
                if native_id:
                    block["gemini_id"] = True
                if p.get("thoughtSignature"):
                    block["thought_signature"] = p["thoughtSignature"]
                content.append(block)
            elif "text" in p:
                text += p["text"]
                tblock = {"type": "text", "text": p["text"]}
                if p.get("thoughtSignature"):
                    tblock["thought_signature"] = p["thoughtSignature"]
                content.append(tblock)
        return {"text": text, "tool_calls": calls, "content": content}


def make_provider(cfg: AgentConfig) -> Provider:
    if cfg.provider == "anthropic":
        return AnthropicProvider(cfg)
    if cfg.provider == "gemini":
        return GeminiProvider(cfg)
    raise ValueError(f"fournisseur inconnu : {cfg.provider}")


# ----------------------------------------------------------------------
# Ancrage des valeurs (F39, V10)
# ----------------------------------------------------------------------
HEX_RE = re.compile(r"0x[0-9A-Fa-f]+")
CYCLE_RE = re.compile(r"(?:cycles?\s*(?:=|:)?\s*(\d+))|(?:(\d+)\s*cycles?)", re.IGNORECASE)


def collect_numbers(obj: Any, out: set) -> None:
    """Ajoute tous les nombres (entiers, chaines 0x..) d'une structure JSON."""
    if isinstance(obj, bool):
        return
    if isinstance(obj, int):
        out.add(obj)
    elif isinstance(obj, str):
        for m in HEX_RE.finditer(obj):
            out.add(int(m.group(0), 16))
        for m in re.finditer(r"\b\d+\b", obj):
            out.add(int(m.group(0)))
    elif isinstance(obj, dict):
        for v in obj.values():
            collect_numbers(v, out)
    elif isinstance(obj, list):
        for v in obj:
            collect_numbers(v, out)


def ungrounded_values(text: str, ledger: set) -> List[str]:
    bad: List[str] = []
    for m in HEX_RE.finditer(text):
        if int(m.group(0), 16) not in ledger:
            bad.append(m.group(0))
    for m in CYCLE_RE.finditer(text):
        num = int(m.group(1) or m.group(2))
        if num not in ledger:
            bad.append(f"{num} cycles")
    return bad


# ----------------------------------------------------------------------
# Outils exposes au LLM (par. 8.3)
# ----------------------------------------------------------------------
def _tool(name: str, description: str, props: Optional[dict] = None, required: Optional[list] = None) -> dict:
    return {"name": name, "description": description,
            "input_schema": {"type": "object", "properties": props or {}, "required": required or []}}

MAX_RUN_CYCLES = 5_000_000           # meme plafond que l'API REST du dashboard
MAX_STEP_INSTR = 100_000

_INC_RE = re.compile(r"\b(?:include|incbin)\b", re.IGNORECASE)
_INC_OK = re.compile(r"""^\s*#?\s*include\s*[<"][A-Za-z0-9_]+\.inc[>"]\s*$""", re.IGNORECASE)


def check_asm_source(source: str) -> Optional[tuple]:
    """Refuse les directives qui lisent d'autres fichiers (seul `#include <nom.inc>` est permis).
    Retourne (numero_de_ligne, message) ou None si la source est acceptable."""
    for n, raw in enumerate(source.splitlines(), 1):
        line = raw.split(";", 1)[0]
        if _INC_RE.search(line) and not _INC_OK.match(line):
            return n, "include/incbin non autorise (seul `#include <nom.inc>` est permis)"
    return None
INT = {"type": "integer"}
TOOLS: List[dict] = [
    _tool("load_hex", "Charge un fichier Intel HEX (reset POR).", {"path": {"type": "string"}}, ["path"]),
    _tool("configure", "Fixe MCLRE, WDTE et la periode du WDT (cycles).",
          {"mclre": {"type": "boolean"}, "wdte": {"type": "boolean"}, "wdt_period_cycles": INT}),
    _tool("run", "Execute jusqu'a max_cycles cycles ou un arret ; retourne la raison d'arret et l'etat.",
          {"max_cycles": INT}, ["max_cycles"]),
    _tool("step", "Execute n instructions.", {"n": INT}),
    _tool("set_pin", "Impose le niveau d'une broche (0-3) : 0, 1 ou -1 (libre).",
          {"pin": INT, "level": INT}, ["pin", "level"]),
    _tool("schedule_pin", "Impose une broche a un cycle donne.",
          {"cycle": INT, "pin": INT, "level": INT}, ["cycle", "pin", "level"]),
    _tool("set_breakpoint", "Pose un point d'arret (adresse 0-255).", {"addr": INT}, ["addr"]),
    _tool("clear_breakpoint", "Retire un point d'arret.", {"addr": INT}, ["addr"]),
    _tool("get_state", "Etat interne complet (PC, W, STATUS, FSR, TMR0, GPIO, RAM, pile, cycles)."),
    _tool("get_trace", "Trace horodatee en cycles des changements de niveau des broches."),
    _tool("get_events", "Evenements de simulation (E01-E09) ; la file est videe."),
    _tool("disassemble", "Desassemble count mots a partir de addr.", {"addr": INT, "count": INT}, ["addr"]),
    _tool("assemble", "Assemble du code gpasm (p=10f200) en HEX. Demande la validation de l'utilisateur.",
          {"name": {"type": "string", "description": "nom sans extension (lettres, chiffres, _)"},
           "source": {"type": "string"}}, ["name", "source"]),
]


# ----------------------------------------------------------------------
# Agent
# ----------------------------------------------------------------------
def _default_confirm(question: str) -> bool:
    if not sys.stdin.isatty():
        return False                      # non interactif : refus par defaut (F40)
    return input(f"{question} [o/N] ").strip().lower() in ("o", "oui", "y", "yes")


class Agent:
    def __init__(self, sim: P10Sim, provider: Provider, cfg: Optional[AgentConfig] = None,
                 confirm: Optional[Callable[[str], bool]] = None,
                 sim_lock: Optional[Any] = None) -> None:
        self.sim = sim
        # verrou pris uniquement pendant les appels d'outils (pas pendant l'attente du LLM)
        self._sim_lock = sim_lock if sim_lock is not None else contextlib.nullcontext()
        self.provider = provider
        self.cfg = cfg or AgentConfig()
        self.confirm = confirm or _default_confirm
        key = os.environ.get(self.cfg.api_key_env, "")
        self.journal = Journal(self.cfg.log_path, [key])
        self.messages: List[dict] = []
        self.ledger: set = set()
        self._iterations = 0
        self.context_note = ""            # etat du simulateur connu au demarrage (programme deja charge)
        self.editor_source: Optional[str] = None   # derniere source assemblee ET chargee pendant la question
        self._assembled: Dict[str, str] = {}       # chemin du .hex -> source assemblee
        self._human_wait_s = 0.0                   # temps passé à attendre l'utilisateur (exclu du délai total)

    def set_loaded_program(self, path: str) -> None:
        """Informe le LLM qu'un programme est deja charge (sinon il devine un nom de fichier)."""
        words = sum(1 for a in range(255) if self.sim.read_rom(a) != 0x0FFF)
        self.context_note = (f"Programme deja charge dans le simulateur : {path} ({words} mots de programme). "
                             "Ne le recharge pas avec load_hex sauf si l'utilisateur donne un autre fichier ; "
                             "inspecte-le avec disassemble, run, get_state et get_trace.")

    def _system(self) -> str:
        return SYSTEM_PROMPT + ("\n\n" + self.context_note if self.context_note else "")

    # -- outils --------------------------------------------------------
    def _summary(self) -> dict:
        st = self.sim.state()
        return {k: st[k] for k in ("cycles", "pc", "w", "status", "tmr0", "gpio_pins", "sleeping")}

    def _pin_periods(self) -> dict:
        """Periode complete (front montant a front montant) par broche, mesuree sur la trace."""
        rises: Dict[int, list] = {}
        for e in self.sim.trace().get("edges", []):
            if e["level"] == 1:
                rises.setdefault(e["pin"], []).append(e["cycle"])
        out = {}
        for pin, cyc in rises.items():
            if len(cyc) >= 2:
                gaps = sorted(b - a for a, b in zip(cyc, cyc[1:]))
                out[f"GP{pin}"] = {"rising_edges": len(cyc), "period_cycles": gaps[len(gaps) // 2]}
        return out

    def _assemble(self, name: str, source: str) -> dict:
        if not re.fullmatch(r"[A-Za-z0-9_]{1,40}", name or ""):
            return {"error": "nom invalide (lettres, chiffres, _ ; 40 caracteres max)"}
        bad = check_asm_source(source)
        if bad:
            return {"error": f"source refusee, ligne {bad[0]} : {bad[1]}"}
        exe = shutil.which(self.cfg.assembler)
        if exe is None:
            return {"error": f"assembleur {self.cfg.assembler} introuvable"}
        if self._iterations >= self.cfg.max_iterations:
            return {"error": f"nombre maximal d'iterations atteint ({self.cfg.max_iterations}) : "
                             "presente le resultat actuel et ses preuves"}
        wd = Path(self.cfg.workdir)
        asm, hexf = wd / f"{name}.asm", wd / f"{name}.hex"
        question = (f"L'agent veut ecrire {asm} et lancer `{self.cfg.assembler} -o {hexf.name} {asm.name}`.\n"
                    f"--- code ---\n{source}\n------------\nAutoriser ?")
        t0 = time.monotonic()
        approved = self.confirm(question)
        self._human_wait_s += time.monotonic() - t0
        if not approved:
            self.journal.log("refused", what="assemble", name=name)
            return {"error": "refuse par l'utilisateur : aucun fichier ecrit, aucun outil lance. "
                             "Ne redemande pas : explique a l'utilisateur ce que tu voulais faire."}
        self._iterations += 1
        wd.mkdir(parents=True, exist_ok=True)
        asm.write_text(source, encoding="utf-8")
        proc = subprocess.run([exe, "-o", hexf.name, asm.name], cwd=wd, capture_output=True,
                              text=True, timeout=30, check=False)
        errors = [ln for ln in (proc.stdout + proc.stderr).splitlines()
                  if "Error" in ln or "error" in ln or "Warning" in ln]
        if proc.returncode != 0 or not hexf.exists():
            return {"ok": False, "errors": errors[:20]}
        self._assembled[str(hexf.resolve())] = source
        return {"ok": True, "hex_path": str(hexf), "warnings": errors[:20]}

    def _run_tool(self, name: str, args: dict) -> dict:
        s = self.sim
        try:
            if name == "load_hex":
                p = Path(str(args["path"])).resolve()
                allowed = [Path(self.cfg.workdir).resolve(),
                           (Path(__file__).resolve().parent.parent / "examples").resolve()]
                if not any(p.is_relative_to(a) for a in allowed):
                    return {"error": "chemin refuse : seuls agent_work/ et examples/ sont autorises"}
                s.load_hex(str(p))
                src = self._assembled.get(str(p))
                if src is not None:
                    self.editor_source = src
                words = sum(1 for a in range(255) if s.read_rom(a) != 0x0FFF)
                return {"ok": True, "program_words": words, "words_free": 255 - words}
            if name == "configure":
                s.configure(bool(args.get("mclre", False)), bool(args.get("wdte", False)),
                            int(args.get("wdt_period_cycles", 0)))
                s.reset()
                return {"ok": True}
            if name == "run":
                limit = max(1, min(int(args["max_cycles"]), MAX_RUN_CYCLES))
                reason = s.run(limit)
                return {"stop_reason": reason, "max_cycles_used": limit, **self._summary(),
                        "pin_periods": self._pin_periods()}
            if name == "step":
                cycles = s.step(max(1, min(int(args.get("n", 1)), MAX_STEP_INSTR)))
                return {"cycles_consumed": cycles, **self._summary()}
            if name == "set_pin":
                s.set_pin(int(args["pin"]), int(args["level"]))
                return {"ok": True, **self._summary()}
            if name == "schedule_pin":
                s.schedule_pin(int(args["cycle"]), int(args["pin"]), int(args["level"]))
                return {"ok": True}
            if name == "set_breakpoint":
                s.set_breakpoint(int(args["addr"]))
                return {"ok": True}
            if name == "clear_breakpoint":
                s.clear_breakpoint(int(args["addr"]))
                return {"ok": True}
            if name == "get_state":
                return s.state()
            if name == "get_trace":
                trace = s.trace()
                edges = trace.get("edges", [])
                hist: Dict[int, list] = {}
                for e in edges:               # ecarts entre fronts voisins ET periode complete
                    prev = hist.setdefault(e["pin"], [])
                    for c in prev:
                        self.ledger.add(e["cycle"] - c)
                    prev.append(e["cycle"])
                    del prev[:-2]
                return trace
            if name == "get_events":
                return s.events()
            if name == "disassemble":
                addr, count = int(args["addr"]), int(args.get("count", 8))
                return {"listing": [{"addr": f"0x{a:03X}", "word": f"0x{s.read_rom(a):03X}",
                                     "asm": s.disassemble(a)} for a in range(addr, min(addr + count, 256))]}
            if name == "assemble":
                return self._assemble(args.get("name", ""), args.get("source", ""))
            return {"error": f"outil inconnu : {name}"}
        except P10Error as exc:
            return {"error": str(exc), "code": exc.code}
        except (KeyError, TypeError, ValueError) as exc:
            return {"error": f"arguments invalides : {exc}"}
        except subprocess.TimeoutExpired:
            return {"error": "l'assembleur a depasse le delai"}
        except OSError as exc:
            return {"error": f"erreur systeme : {type(exc).__name__}"}
        except Exception as exc:  # noqa: BLE001 - un appel d'outil doit toujours produire un resultat
            return {"error": f"erreur interne : {type(exc).__name__}: {exc}"}

    # -- boucle principale ---------------------------------------------
    def ask(self, question: str) -> str:
        self._iterations = 0
        self.editor_source = None
        self._human_wait_s = 0.0
        start_len = len(self.messages)
        collect_numbers(question, self.ledger)
        self.messages.append({"role": "user", "content": question})
        self.journal.log("question", text=question)
        calls = 0
        final = ""
        deadline = time.monotonic() + self.cfg.max_total_s
        while True:
            if time.monotonic() - self._human_wait_s >= deadline:
                final = (f"[Delai total de {self.cfg.max_total_s:.0f} s depasse : arret de la boucle. "
                         "Les resultats du simulateur restent disponibles.]")
                break
            if calls >= self.cfg.max_llm_calls:
                final = (f"[Plafond de {self.cfg.max_llm_calls} appels au LLM atteint : "
                         "arret de la boucle. Les resultats du simulateur restent disponibles.]")
                break
            payload_info = {"model": self.cfg.model, "n_messages": len(self.messages),
                            "system_sha256": hashlib.sha256(SYSTEM_PROMPT.encode()).hexdigest()[:12],
                            "messages": self.messages}
            self.journal.log("llm_request", **payload_info)
            try:
                resp = self.provider.chat(self._system(), self.messages, TOOLS)
            except LLMUnavailable as exc:
                self.journal.log("llm_unavailable", reason=str(exc))
                del self.messages[start_len:]       # historique coherent : question non traitee
                return (f"[LLM indisponible : {exc}. Le simulateur reste utilisable : "
                        "commandes /load, /run, /state, /trace, /events, /dis, /pin.]")
            except (KeyError, TypeError, ValueError, IndexError) as exc:
                self.journal.log("llm_bad_response", reason=repr(exc))
                del self.messages[start_len:]
                return f"[Reponse du LLM inexploitable ({type(exc).__name__}). Reessaie.]"
            calls += 1
            self.messages.append({"role": "assistant", "content": resp["content"]})
            if not resp["tool_calls"]:
                final = resp["text"]
                break
            results = []
            for call in resp["tool_calls"]:
                self.journal.log("tool_call", name=call["name"], input=call["input"])
                if call["name"] == "assemble":      # ne touche pas au simulateur : pas de verrou
                    result = self._run_tool(call["name"], call["input"])
                else:
                    with self._sim_lock:
                        result = self._run_tool(call["name"], call["input"])
                collect_numbers(result, self.ledger)
                if call["name"] == "assemble":
                    collect_numbers(call["input"].get("source", ""), self.ledger)
                text = json.dumps(result, ensure_ascii=False)
                self.journal.log("tool_result", name=call["name"], result=text[:4000])
                results.append({"type": "tool_result", "tool_use_id": call["id"], "content": text})
            self.messages.append({"role": "user", "content": results})
        bad = ungrounded_values(final, self.ledger)
        if bad:
            final += ("\n\n[Avertissement d'ancrage : valeurs citees mais non lues dans le simulateur "
                      f"pendant cette session : {', '.join(sorted(set(bad)))}. A verifier avec les outils.]")
            self.journal.log("ungrounded", values=sorted(set(bad)))
        self.journal.log("answer", text=final)
        return final


# ----------------------------------------------------------------------
# Interface en ligne de commande (mode degrade inclus)
# ----------------------------------------------------------------------
CONSENT = ("Les donnees suivantes seront envoyees au fournisseur du LLM ({provider}, modele {model}) : "
           "votre question, le code assembleur, l'etat du simulateur, les evenements et la trace. "
           "Les echanges sont journalises dans {log} (sans cle d'acces). Continuer ?")


def local_command(sim: P10Sim, line: str) -> Optional[str]:
    """Commandes du simulateur disponibles sans LLM ni reseau (F42)."""
    parts = line.split()
    cmd = parts[0]
    try:
        if cmd == "/load":
            sim.load_hex(parts[1])
            return "programme charge"
        if cmd == "/run":
            return f"arret : {sim.run(int(parts[1]))}"
        if cmd == "/step":
            return f"{sim.step(int(parts[1]) if len(parts) > 1 else 1)} cycles"
        if cmd == "/state":
            return sim.render_text()
        if cmd == "/trace":
            return json.dumps(sim.trace(), indent=1)
        if cmd == "/events":
            return json.dumps(sim.events(), indent=1)
        if cmd == "/dis":
            a, n = int(parts[1], 0), int(parts[2]) if len(parts) > 2 else 8
            return "\n".join(f"{x:03X}  {sim.disassemble(x)}" for x in range(a, min(a + n, 256)))
        if cmd == "/pin":
            sim.set_pin(int(parts[1]), int(parts[2]))
            return "ok"
    except (IndexError, ValueError):
        return "arguments invalides"
    except P10Error as exc:
        return f"erreur : {exc}"
    return None


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Agent IA du simulateur PIC10F200")
    ap.add_argument("--config", help="fichier de configuration JSON (F43)")
    ap.add_argument("--no-llm", action="store_true", help="mode degrade : simulateur seul")
    ap.add_argument("hex", nargs="?", help="programme HEX a charger au demarrage")
    args = ap.parse_args(argv)

    cfg = AgentConfig.load(args.config)
    sim = P10Sim()
    if args.hex:
        sim.load_hex(args.hex)
    agent: Optional[Agent] = None
    if not args.no_llm:
        print(CONSENT.format(provider=cfg.provider, model=cfg.model, log=cfg.log_path))
        if _default_confirm("Autoriser l'envoi ?"):
            agent = Agent(sim, make_provider(cfg), cfg)
            if args.hex:
                agent.set_loaded_program(args.hex)
        else:
            print("Envoi refuse : mode degrade (simulateur seul).")
    print("Commandes locales : /load f.hex  /run N  /step N  /state  /trace  /events  "
          "/dis ADDR N  /pin P L  /quit")
    while True:
        try:
            line = input("> ").strip()
        except EOFError:
            break
        if not line:
            continue
        if line in ("/quit", "/q"):
            break
        if line.startswith("/"):
            out = local_command(sim, line)
            print(out if out is not None else "commande inconnue")
            if agent is not None and out == "programme charge":
                agent.set_loaded_program(line.split()[1])
        elif agent is None:
            print("Agent IA inactif (mode degrade) : utilisez les commandes locales.")
        else:
            print(agent.ask(line))
    sim.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
