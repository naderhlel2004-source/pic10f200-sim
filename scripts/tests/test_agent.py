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


if __name__ == "__main__":
    unittest.main()
