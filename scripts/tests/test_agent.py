"""Tests de l'agent IA avec un LLM simule (reponses pre-enregistrees) :
ancrage (F39, V10), validation utilisateur (F40), journal sans cle (F41),
mode degrade (F42), configuration (F43), plafonds (F37), scenarios UC04-UC06."""
import json
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import p10_agent as pa  # noqa: E402
from p10sim import P10Sim  # noqa: E402

HEX = ROOT / "examples" / "hex"
SECRET = "sk-test-SECRET-1234567890"
BLINK_ASM = """        list p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_OFF
        org 0
start:  movlw b'11011111'
        option
        movlw b'11111110'
        tris GPIO
loop:   bsf GPIO,GP0
        bcf GPIO,GP0
        goto loop
        end
"""


class AgentBase(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        os.environ["P10_TEST_KEY"] = SECRET
        self.cfg = pa.AgentConfig(api_key_env="P10_TEST_KEY", workdir=os.path.join(self.tmp, "work"),
                                  log_path=os.path.join(self.tmp, "log.jsonl"), max_iterations=2)
        self.sim = P10Sim()

    def tearDown(self):
        self.sim.close()
        shutil.rmtree(self.tmp, ignore_errors=True)
        os.environ.pop("P10_TEST_KEY", None)

    def agent(self, script, confirm=None, fail=False):
        self.provider = pa.MockProvider(script, fail=fail)
        return pa.Agent(self.sim, self.provider, self.cfg, confirm=confirm or (lambda q: False))


class GroundingTests(AgentBase):
    def test_uc04_answer_with_values_read_from_simulator(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        agent = self.agent([
            {"tool_calls": [{"name": "run", "input": {"max_cycles": 100}}]},
            {"tool_calls": [{"name": "get_state", "input": {}}]},
            lambda msgs: {"text": "Apres 100 cycles le PC vaut %s." % self.sim.state()["pc"]},
        ])
        answer = agent.ask("Ou en est le programme apres 100 cycles ?")
        self.assertNotIn("Avertissement", answer)
        # chaque appel d'outil a recu un resultat du simulateur reflete dans l'echange (V08)
        results = [b for m in agent.messages if m["role"] == "user" and isinstance(m["content"], list)
                   for b in m["content"] if b["type"] == "tool_result"]
        self.assertEqual(len(results), 2)
        self.assertEqual(json.loads(results[1]["content"])["pc"], self.sim.state()["pc"])

    def test_invented_value_is_flagged(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        agent = self.agent([
            {"tool_calls": [{"name": "step", "input": {"n": 1}}]},
            {"text": "W vaut 0x99 et le programme a consomme 12345 cycles."},
        ])
        answer = agent.ask("Qu'a fait la premiere instruction ?")
        self.assertIn("Avertissement d'ancrage", answer)
        self.assertIn("0x99", answer)
        self.assertIn("12345 cycles", answer)

    def test_value_read_is_not_flagged(self):
        agent = self.agent([
            {"tool_calls": [{"name": "step", "input": {"n": 1}}]},
            {"text": "Apres l'instruction de calibration, W vaut 0xFE (1 cycles ecoules)."},
        ])
        self.sim.load_hex(str(HEX / "blink.hex"))
        answer = agent.ask("Que contient W ?")
        self.assertNotIn("Avertissement", answer)

    def test_derived_period_from_trace_is_grounded(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        agent = self.agent([
            {"tool_calls": [{"name": "run", "input": {"max_cycles": 400}},
                            {"name": "get_trace", "input": {}}]},
            {"text": "Le GP0 reste a l'etat haut 36 cycles puis bas 38 cycles."},
        ])
        self.assertNotIn("Avertissement", agent.ask("Quelle est la forme du signal ?"))

    def test_uc06_debug_cites_events(self):
        # programme fautif : 3 CALL imbriques -> E01
        words = {0: 0x910, 0x10: 0x920, 0x20: 0x930}
        lines = ":020000040000FA\n"
        for addr, w in words.items():
            data = [w & 0xFF, (w >> 8) & 0x0F]
            body = [2, (addr * 2) >> 8, (addr * 2) & 0xFF, 0] + data
            lines += ":" + "".join(f"{b:02X}" for b in body) + f"{(-sum(body)) & 0xFF:02X}\n"
        lines += ":00000001FF\n"
        self.sim.load_hex_text(lines)
        agent = self.agent([
            {"tool_calls": [{"name": "step", "input": {"n": 4}}, {"name": "get_events", "input": {}}]},
            {"text": "Evenement E01 : pile depassee, 3 CALL imbriques."},
        ])
        out = agent.ask("Pourquoi le programme se comporte mal ?")
        self.assertIn("E01", out)
        ev_result = json.loads([b for m in agent.messages if m["role"] == "user" and isinstance(m["content"], list)
                                for b in m["content"]][1]["content"])
        self.assertEqual(ev_result["events"][0]["id"], "E01")


class SafetyTests(AgentBase):
    def test_assemble_refused_writes_nothing(self):
        agent = self.agent([
            {"tool_calls": [{"name": "assemble", "input": {"name": "blink", "source": BLINK_ASM}}]},
            {"text": "L'utilisateur a refuse l'assemblage."},
        ], confirm=lambda q: False)
        agent.ask("Ecris un programme qui fait clignoter GP0")
        self.assertFalse(Path(self.cfg.workdir).exists())
        kinds = [e["kind"] for e in agent.journal.entries]
        self.assertIn("refused", kinds)

    @unittest.skipUnless(shutil.which("gpasm"), "gpasm (gputils) non installe")
    def test_uc05_write_assemble_run_loop(self):
        seen = []

        def confirm(question):
            seen.append(question)
            return True

        agent = self.agent([
            {"tool_calls": [{"name": "assemble", "input": {"name": "blink", "source": BLINK_ASM}}]},
            {"tool_calls": [{"name": "load_hex", "input": {"path": os.path.join(self.cfg.workdir, "blink.hex")}},
                            {"name": "run", "input": {"max_cycles": 100}},
                            {"name": "get_trace", "input": {}}]},
            {"text": "Programme assemble et execute : GP0 bascule."},
        ], confirm=confirm)
        out = agent.ask("Ecris un programme qui fait clignoter GP0")
        self.assertEqual(len(seen), 1)                       # une validation, code montre
        self.assertIn("bsf GPIO,GP0", seen[0])
        self.assertTrue((Path(self.cfg.workdir) / "blink.hex").exists())
        trace = self.sim.trace()["edges"]
        self.assertGreater(len(trace), 10)                   # le simulateur a bien execute
        self.assertNotIn("Avertissement", out)

    @unittest.skipUnless(shutil.which("gpasm"), "gpasm (gputils) non installe")
    def test_assembly_errors_are_returned_to_agent(self):
        agent = self.agent([
            {"tool_calls": [{"name": "assemble", "input": {"name": "bad", "source":
                             "        list p=10f200\n        addlw 1\n        end\n"}}]},
            {"text": "ADDLW n'existe pas sur le PIC10F200."},
        ], confirm=lambda q: True)
        agent.ask("Ajoute 1 a W")
        result = [b for m in agent.messages if m["role"] == "user" and isinstance(m["content"], list)
                  for b in m["content"]][0]
        data = json.loads(result["content"])
        self.assertFalse(data["ok"])
        self.assertTrue(any("addlw" in e.lower() for e in data["errors"]))

    @unittest.skipUnless(shutil.which("gpasm"), "gpasm (gputils) non installe")
    def test_iteration_cap(self):
        call = {"name": "assemble", "input": {"name": "x", "source": BLINK_ASM}}
        agent = self.agent([{"tool_calls": [dict(call)]} for _ in range(3)] + [{"text": "fin"}],
                           confirm=lambda q: True)
        agent.ask("essaie encore")
        results = [json.loads(b["content"]) for m in agent.messages if m["role"] == "user"
                   and isinstance(m["content"], list) for b in m["content"]]
        self.assertTrue(results[0]["ok"] and results[1]["ok"])
        self.assertIn("maximal d'iterations", results[2]["error"])

    def test_invalid_assemble_name_and_tool_arguments(self):
        agent = self.agent([
            {"tool_calls": [{"name": "assemble", "input": {"name": "../evil", "source": "x"}},
                            {"name": "set_pin", "input": {"pin": 9, "level": 1}},
                            {"name": "run", "input": {}},
                            {"name": "nope", "input": {}}]},
            {"text": "ok"},
        ], confirm=lambda q: True)
        agent.ask("test")
        res = [json.loads(b["content"]) for m in agent.messages if m["role"] == "user"
               and isinstance(m["content"], list) for b in m["content"]]
        self.assertTrue(all("error" in r for r in res))
        self.assertFalse(Path(self.cfg.workdir).exists())

    def test_llm_call_cap(self):
        self.cfg.max_llm_calls = 3
        agent = self.agent([{"tool_calls": [{"name": "get_state", "input": {}}]} for _ in range(10)])
        out = agent.ask("boucle")
        self.assertIn("Plafond", out)
        self.assertEqual(len(self.provider.requests), 3)

    def test_key_never_in_log_or_requests(self):
        agent = self.agent([{"text": "voici la cle %s (fuite simulee)" % SECRET}])
        out = agent.ask("ma cle est %s" % SECRET)
        log_text = Path(self.cfg.log_path).read_text(encoding="utf-8")
        self.assertNotIn(SECRET, log_text)
        self.assertIn("***", log_text)
        # la cle n'est jamais ajoutee par l'agent aux requetes envoyees au fournisseur
        sent = json.dumps(self.provider.requests[0]["tools"]) + self.provider.requests[0]["system"]
        self.assertNotIn(SECRET, sent)
        self.assertIsInstance(out, str)

    def test_https_only_and_missing_key(self):
        bad = pa.AgentConfig(api_url="http://example.com/v1/messages")
        with self.assertRaises(ValueError):
            pa.AnthropicProvider(bad)
        os.environ.pop("P10_TEST_KEY", None)
        provider = pa.AnthropicProvider(pa.AgentConfig(api_key_env="P10_TEST_KEY"))
        with self.assertRaises(pa.LLMUnavailable):
            provider.chat("s", [], [])

    def test_payload_has_only_expected_fields(self):
        provider = pa.AnthropicProvider(self.cfg)
        payload = provider.build_payload("sys", [{"role": "user", "content": "q"}], pa.TOOLS)
        self.assertEqual(set(payload), {"model", "max_tokens", "system", "messages", "tools"})
        self.assertNotIn(SECRET, json.dumps(payload))
        names = {t["name"] for t in pa.TOOLS}
        self.assertTrue({"run", "get_state", "assemble", "load_hex"} <= names)


class LoadedProgramContextTests(AgentBase):
    def test_loaded_program_is_announced_to_the_llm(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        agent = self.agent([{"text": "ok"}])
        agent.set_loaded_program("examples/hex/blink.hex")
        agent.ask("Que fait ce programme ?")
        system = self.provider.requests[0]["system"]
        self.assertIn("examples/hex/blink.hex", system)
        self.assertIn("deja charge", system)
        self.assertTrue(system.startswith(pa.SYSTEM_PROMPT))

    def test_no_note_without_loaded_program(self):
        agent = self.agent([{"text": "ok"}])
        agent.ask("Bonjour ?")
        self.assertEqual(self.provider.requests[0]["system"], pa.SYSTEM_PROMPT)

    def test_failed_load_hex_keeps_program(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        before = self.sim.read_rom(0)
        agent = self.agent([])
        out = agent._run_tool("load_hex", {"path": "current.hex"})
        self.assertIn("error", out)
        self.assertEqual(self.sim.read_rom(0), before)


class DegradedModeTests(AgentBase):
    def test_llm_down_simulator_still_works(self):
        agent = self.agent([], fail=True)
        out = agent.ask("Bonjour ?")
        self.assertIn("LLM indisponible", out)
        self.assertEqual(agent.messages, [])                 # historique inchange
        self.sim.load_hex(str(HEX / "blink.hex"))            # le simulateur reste pleinement utilisable
        self.assertEqual(self.sim.run(200), "cycles")
        self.assertEqual(pa.local_command(self.sim, "/dis 0 1").split()[1], "MOVLW")
        self.assertIn("PIC10F200", pa.local_command(self.sim, "/state"))
        self.assertEqual(pa.local_command(self.sim, "/pin 0 1"), "ok")
        self.assertEqual(pa.local_command(self.sim, "/run abc"), "arguments invalides")
        self.assertIsNone(pa.local_command(self.sim, "/inconnue"))

    def test_config_file(self):
        path = Path(self.tmp) / "cfg.json"
        path.write_text(json.dumps({"model": "autre-modele", "timeout_s": 5, "max_llm_calls": 2,
                                    "inconnu": 1}), encoding="utf-8")
        cfg = pa.AgentConfig.load(str(path))
        self.assertEqual((cfg.model, cfg.timeout_s, cfg.max_llm_calls), ("autre-modele", 5, 2))
        example = pa.AgentConfig.load(str(ROOT / "scripts" / "config.example.json"))
        self.assertEqual(example.api_key_env, "ANTHROPIC_API_KEY")


GEMINI_URL = "https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent"


class FakeHTTP:
    """Remplace urllib.request.urlopen : renvoie des reponses Gemini pre-enregistrees."""

    def __init__(self, replies):
        self.replies = list(replies)
        self.requests = []

    def __call__(self, req, timeout=None):
        import io
        import urllib.error
        self.requests.append(req)
        reply = self.replies.pop(0)
        if isinstance(reply, int):                     # code d'erreur HTTP
            raise urllib.error.HTTPError(req.full_url, reply, "err", {}, io.BytesIO(b"{}"))
        if isinstance(reply, tuple):                   # (code, corps JSON)
            raise urllib.error.HTTPError(req.full_url, reply[0], "err", {},
                                         io.BytesIO(json.dumps(reply[1]).encode()))
        outer = self

        class Resp:
            def read(self):
                return json.dumps(reply).encode()

            def __enter__(self):
                return self

            def __exit__(self, *a):
                return False
        return Resp()


def gem_parts(*parts):
    return {"candidates": [{"content": {"role": "model", "parts": list(parts)}, "finishReason": "STOP"}]}


class GeminiTests(AgentBase):
    def setUp(self):
        super().setUp()
        self.cfg.provider, self.cfg.model, self.cfg.api_url = "gemini", "gemini-test", GEMINI_URL
        self.sleeps = []
        self.gp = pa.GeminiProvider(self.cfg, sleep=self.sleeps.append)

    def with_http(self, replies):
        import unittest.mock as mock
        self.http = FakeHTTP(replies)
        patcher = mock.patch.object(pa.urllib.request, "urlopen", self.http)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_make_provider_and_https_and_missing_key(self):
        self.assertIsInstance(pa.make_provider(self.cfg), pa.GeminiProvider)
        with self.assertRaises(ValueError):
            pa.GeminiProvider(pa.AgentConfig(provider="gemini", api_url="http://x/{model}"))
        os.environ.pop("P10_TEST_KEY", None)
        with self.assertRaises(pa.LLMUnavailable):
            self.gp.chat("s", [], [])

    def test_tools_conversion(self):
        decls = pa.GeminiProvider.convert_tools(pa.TOOLS)[0]["functionDeclarations"]
        by_name = {d["name"]: d for d in decls}
        self.assertNotIn("parameters", by_name["get_state"])          # pas d'objet vide
        self.assertEqual(by_name["run"]["parameters"]["required"], ["max_cycles"])
        self.assertNotIn("required", by_name["step"]["parameters"])   # liste vide retiree
        self.assertEqual(len(decls), len(pa.TOOLS))

    def test_messages_conversion_keeps_signature_and_names(self):
        msgs = [{"role": "user", "content": "Q"},
                {"role": "assistant", "content": [
                    {"type": "text", "text": "je regarde"},
                    {"type": "tool_use", "id": "gemini_call_1", "name": "run", "input": {"max_cycles": 5},
                     "thought_signature": "SIG-A"}]},
                {"role": "user", "content": [
                    {"type": "tool_result", "tool_use_id": "gemini_call_1", "content": json.dumps({"pc": "0x001"})}]}]
        c = pa.GeminiProvider.convert_messages(msgs)
        self.assertEqual([x["role"] for x in c], ["user", "model", "user"])
        fc = c[1]["parts"][1]
        self.assertEqual(fc["functionCall"], {"name": "run", "args": {"max_cycles": 5}})
        self.assertEqual(fc["thoughtSignature"], "SIG-A")
        self.assertEqual(c[2]["parts"][0]["functionResponse"], {"name": "run", "response": {"pc": "0x001"}})
        self.assertNotIn("id", fc["functionCall"])                    # id genere par nous : jamais envoye

    def test_native_gemini_ids_round_trip(self):
        """Gemini 3+ : l'id du functionCall doit revenir dans le functionResponse (3.8 Flash)."""
        self.with_http([gem_parts({"functionCall": {"id": "8f2b1a3c", "name": "get_state", "args": {}},
                                   "thoughtSignature": "SIG-N"})])
        out = self.gp.chat("s", [{"role": "user", "content": "q"}], pa.TOOLS)
        self.assertEqual(out["tool_calls"][0]["id"], "8f2b1a3c")
        msgs = [{"role": "user", "content": "q"}, {"role": "assistant", "content": out["content"]},
                {"role": "user", "content": [{"type": "tool_result", "tool_use_id": "8f2b1a3c",
                                              "content": json.dumps({"pc": "0x000"})}]}]
        c = pa.GeminiProvider.convert_messages(msgs)
        self.assertEqual(c[1]["parts"][0]["functionCall"]["id"], "8f2b1a3c")
        self.assertEqual(c[1]["parts"][0]["thoughtSignature"], "SIG-N")
        self.assertEqual(c[2]["parts"][0]["functionResponse"]["id"], "8f2b1a3c")

    def test_text_signature_kept_and_thinking_level(self):
        out = pa.GeminiProvider.convert_messages([{"role": "assistant", "content": [
            {"type": "text", "text": "ok", "thought_signature": "SIG-T"}]}])
        self.assertEqual(out[0]["parts"][0], {"text": "ok", "thoughtSignature": "SIG-T"})
        self.assertNotIn("thinkingConfig", self.gp.build_payload("s", [], [])["generationConfig"])
        self.cfg.thinking_level = "low"
        gen = pa.GeminiProvider(self.cfg).build_payload("s", [], [])["generationConfig"]
        self.assertEqual(gen["thinkingConfig"], {"thinkingLevel": "low"})

    def test_retry_on_503_then_success(self):
        self.with_http([503, 503, gem_parts({"text": "ok"})])
        self.assertEqual(self.gp.chat("s", [{"role": "user", "content": "q"}], [])["text"], "ok")
        self.assertEqual(self.sleeps, [5.0, 10.0])
        self.with_http([503, 503, 503])
        with self.assertRaises(pa.LLMUnavailable) as ctx:
            self.gp.chat("s", [{"role": "user", "content": "q"}], [])
        self.assertIn("surcharge", str(ctx.exception))

    def test_full_agent_loop_over_gemini_format(self):
        self.sim.load_hex(str(HEX / "blink.hex"))
        self.with_http([
            gem_parts({"functionCall": {"name": "run", "args": {"max_cycles": 100}}, "thoughtSignature": "SIG-1"}),
            gem_parts({"thought": True, "text": "reflexion interne"},
                      {"text": "Le programme a tourne, PC = %s." % "{pc}"}),
        ])
        agent = pa.Agent(self.sim, self.gp, self.cfg, confirm=lambda q: False)
        pc = None

        # la reponse finale cite le PC reel : on le calcule apres l'execution de l'outil
        orig = agent._run_tool

        def spy(name, args):
            nonlocal pc
            out = orig(name, args)
            pc = out.get("pc", pc)
            self.http.replies[0]["candidates"][0]["content"]["parts"][1]["text"] = f"PC = {pc}."
            return out
        agent._run_tool = spy
        answer = agent.ask("Que fait le programme ?")
        self.assertEqual(answer, f"PC = {pc}.")                       # le resume de reflexion n'est pas reinjecte
        second = json.loads(self.http.requests[1].data)
        parts = [p for c in second["contents"] for p in c["parts"]]
        self.assertTrue(any(p.get("thoughtSignature") == "SIG-1" for p in parts))
        self.assertTrue(any("functionResponse" in p and p["functionResponse"]["name"] == "run" for p in parts))
        req = self.http.requests[0]
        self.assertEqual(req.get_header("X-goog-api-key"), SECRET)
        self.assertNotIn(SECRET, req.full_url)                         # cle jamais dans l'URL
        self.assertIn("gemini-test:generateContent", req.full_url)
        log = Path(self.cfg.log_path).read_text(encoding="utf-8")
        self.assertNotIn(SECRET, log)

    def test_retry_on_429_then_success(self):
        retry = {"error": {"details": [{"retryDelay": "22s"}]}}
        self.with_http([(429, retry), gem_parts({"text": "ok"})])
        self.assertEqual(self.gp.chat("s", [{"role": "user", "content": "q"}], [])["text"], "ok")
        self.assertEqual(self.sleeps, [23.0])
        self.assertEqual(len(self.http.requests), 2)

    def test_429_daily_quota_is_not_retried(self):
        self.with_http([(429, {"error": {"details": [{"retryDelay": "70236s"}]}})])
        with self.assertRaises(pa.LLMUnavailable) as ctx:
            self.gp.chat("s", [{"role": "user", "content": "q"}], [])
        self.assertIn("quota", str(ctx.exception))
        self.assertEqual(self.sleeps, [])

    def test_errors_become_degraded_mode(self):
        for code, word in ((404, "modele introuvable"), (403, "acces refuse"), (400, "requete refusee")):
            self.with_http([code])
            with self.assertRaises(pa.LLMUnavailable) as ctx:
                self.gp.chat("s", [{"role": "user", "content": "q"}], [])
            self.assertIn(word, str(ctx.exception))
        self.with_http([{"candidates": [{"finishReason": "MAX_TOKENS"}]}])
        with self.assertRaises(pa.LLMUnavailable) as ctx:
            self.gp.chat("s", [{"role": "user", "content": "q"}], [])
        self.assertIn("max_tokens", str(ctx.exception))
        self.with_http([404])
        agent = pa.Agent(self.sim, self.gp, self.cfg, confirm=lambda q: False)
        self.assertIn("LLM indisponible", agent.ask("Bonjour ?"))

    def test_gemini_config_example(self):
        cfg = pa.AgentConfig.load(str(ROOT / "scripts" / "config.gemini.example.json"))
        self.assertEqual((cfg.provider, cfg.api_key_env), ("gemini", "GEMINI_API_KEY"))
        self.assertIsInstance(pa.make_provider(cfg), pa.GeminiProvider)


if __name__ == "__main__":
    unittest.main()
