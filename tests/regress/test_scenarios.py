"""Scenarios (specs/scenarios.md): named sets of control settings, saved with the circuit.

Circuit: B1 10 V -> SW1 -> R1 1 kΩ -> node M -> R2 1 kΩ -> ground; R3 1 kΩ from M to ground.
- "all on": SW1 closed, R3 fitted: M = 10 × 500 / 1500 = 3.333 V.
- "no R3": SW1 closed, R3 disabled: M = 10 × 1000 / 2000 = 5.000 V.
- "off": SW1 open, R3 fitted: M = 0 V.
Applying a scenario sets every captured control (the switch) and the disabled list (R3 fitted
again when the scenario has it fitted), in one undo step; the active scenario is the one the
circuit matches now; scenarios survive save + reopen; rename, describe, delete work.
"""

import os
import tempfile

from harness import run_test


def mid(sim):
    return abs(sim.read("R2")["voltage"])


def active(sim):
    return [s["name"] for s in sim.cli("scenario", "list")["scenarios"] if s["active"]]


def test(sim):
    sim.cli("circuit", "new", "--discard")
    sim.cli("comp", "add", "Battery", "--label", "B1", "--at", "0,0", "Voltage=10")
    sim.cli("comp", "add", "Switch", "--label", "SW1", "--at", "40,-40")
    sim.cli("comp", "add", "Resistor", "--label", "R1", "--at", "120,-40", "Resistance=1000")
    sim.cli("comp", "add", "Resistor", "--label", "R2", "--at", "200,0", "--rot", "90", "Resistance=1000")
    sim.cli("comp", "add", "Resistor", "--label", "R3", "--at", "280,0", "--rot", "90", "Resistance=1000")
    sim.cli("comp", "add", "Ground", "--label", "G", "--at", "0,80")
    sim.cli("wire", "add", "B1.lPin", "SW1.pinP0")
    sim.cli("wire", "add", "SW1.switch0pinN", "R1.lPin")
    sim.cli("wire", "add", "R1.rPin", "R2.lPin")
    sim.cli("wire", "add", "R2.lPin", "R3.lPin")
    sim.cli("wire", "add", "R2.rPin", "G.Gnd")
    sim.cli("wire", "add", "R3.rPin", "G.Gnd")
    sim.cli("wire", "add", "B1.rPin", "G.Gnd")

    sim.cli("ui", "set", "SW1", "on")
    sim.cli("scenario", "save", "all on", "--desc", "switch closed, R3 fitted")
    sim.cli("disable", "R3")
    sim.cli("scenario", "save", "no R3")
    sim.cli("enable", "R3")
    sim.cli("ui", "set", "SW1", "off")
    sim.cli("scenario", "save", "off")
    sim.check("three scenarios", len(sim.cli("scenario", "list")["scenarios"]), 3, absolute=0)
    sim.check("active now: off", 1 if active(sim) == ["off"] else 0, 1, absolute=0)

    sim.cli("scenario", "apply", "no R3")
    sim.check("no R3: R3 disabled", 1 if sim.cli("comp", "get", "R3").get("disabled") else 0, 1, absolute=0)
    sim.check("active now: no R3", 1 if active(sim) == ["no R3"] else 0, 1, absolute=0)
    sim.run("10ms")
    sim.check("no R3: M", mid(sim), 5.0, tol=0.01)

    sim.cli("scenario", "apply", "all on")   # Also switches the running simulation off
    sim.check("all on: R3 fitted again", 1 if sim.cli("comp", "get", "R3").get("disabled") else 0, 0, absolute=0)
    sim.run("10ms")
    sim.check("all on: M", mid(sim), 10 * 500 / 1500, tol=0.01)

    sim.cli("scenario", "apply", "off")
    sim.run("10ms")
    sim.check("off: M", mid(sim), 0.0, absolute=1e-6)

    sim.cli("undo")                          # One step back: all on
    sim.check("undo: active all on", 1 if active(sim) == ["all on"] else 0, 1, absolute=0)

    sim.cli("scenario", "rename", "no R3", "R3 out")
    sim.cli("scenario", "desc", "R3 out", "R3 not fitted")
    path = os.path.join(tempfile.mkdtemp(), "scenarios.sim1")
    sim.cli("circuit", "save", path)
    sim.cli("circuit", "open", path, "--discard")
    names = [s["name"] for s in sim.cli("scenario", "list")["scenarios"]]
    sim.check("reopened: names", 1 if names == ["all on", "R3 out", "off"] else 0, 1, absolute=0)
    show = sim.cli("scenario", "show", "R3 out")
    sim.check("reopened: description", 1 if show["desc"] == "R3 not fitted" else 0, 1, absolute=0)
    sim.cli("scenario", "apply", "R3 out")
    sim.run("10ms")
    sim.check("reopened, R3 out: M", mid(sim), 5.0, tol=0.01)

    sim.cli("scenario", "delete", "off")
    sim.check("deleted", len(sim.cli("scenario", "list")["scenarios"]), 2, absolute=0)


if __name__ == "__main__":
    run_test(test)
