"""Tests de la liaison Python (F30) : memes comportements que l'API C."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

from p10sim import P10Error, P10Sim, P10_ERR_HEX_CHECKSUM, P10_ERR_RANGE, P10_ERR_IO  # noqa: E402

HEX = ROOT / "examples" / "hex"


class BindingTests(unittest.TestCase):
    def test_version(self):
        with P10Sim() as sim:
            self.assertEqual(sim.version, "1.0.0")
            self.assertEqual(sim.schema_version, 1)

    def test_blink_trace(self):
        with P10Sim() as sim:
            sim.load_hex(str(HEX / "blink.hex"))
            self.assertEqual(sim.run(1000), "cycles")
            edges = sim.trace()["edges"]
            self.assertEqual([e["cycle"] for e in edges[:4]], [6, 42, 80, 116])
            self.assertEqual([e["level"] for e in edges[:4]], [1, 0, 1, 0])
            st = sim.state()
            self.assertEqual(st["api_version"], 1)
            self.assertTrue(st["pc"].startswith("0x"))
            self.assertEqual(len(st["ram"]), 16)

    def test_step_cycles_and_disassembly(self):
        with P10Sim() as sim:
            sim.load_hex(str(HEX / "blink.hex"))
            self.assertEqual(sim.step(1), 1)            # instruction de calibration
            self.assertEqual(sim.state()["pc"], "0x000")
            self.assertEqual(sim.disassemble(0).split()[0], "MOVLW")
            self.assertEqual(sim.read_rom(0), 0xCDF)

    def test_errors_raise(self):
        with P10Sim() as sim:
            with self.assertRaises(P10Error) as ctx:
                sim.load_hex("/nonexistent.hex")
            self.assertEqual(ctx.exception.code, P10_ERR_IO)
            with self.assertRaises(P10Error) as ctx:
                sim.load_hex_text(":0100000001FF\n:00000001FF\n")   # somme erronee
            self.assertEqual(ctx.exception.code, P10_ERR_HEX_CHECKSUM)
            with self.assertRaises(P10Error) as ctx:
                sim.set_pin(7, 1)
            self.assertEqual(ctx.exception.code, P10_ERR_RANGE)
            with self.assertRaises(P10Error):
                sim.read_rom(999)

    def test_pins_events_and_text(self):
        with P10Sim() as sim:
            sim.set_pin(0, 1)
            self.assertEqual(sim.state()["gpio_pins"], "0x01")
            sim.set_breakpoint(3)
            self.assertEqual(sim.state()["breakpoints"], ["0x003"])
            sim.clear_breakpoint(3)
            self.assertEqual(sim.events()["events"], [])
            self.assertIn("Chronogramme", sim.render_text())

    def test_two_instances_are_independent(self):
        with P10Sim() as a, P10Sim() as b:
            a.set_pin(1, 1)
            self.assertEqual(a.state()["gpio_pins"], "0x02")
            self.assertEqual(b.state()["gpio_pins"], "0x00")

    def test_closed_instance(self):
        sim = P10Sim()
        sim.close()
        with self.assertRaises(ValueError):
            sim.state()


if __name__ == "__main__":
    unittest.main()
