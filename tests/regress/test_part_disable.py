"""Disabled parts (specs/part-disable.md): a disabled part is "not fitted": its pins are cut from
their wires at the next simulation start, so the rest of the circuit sees an empty footprint.

Circuit: B1 10 V -> R1 1 kΩ -> node M; R2 1 kΩ and R3 1 kΩ from M to ground.
- All fitted: M = 10 V × (R2 ∥ R3) / (R1 + R2 ∥ R3) = 10 × 500 / 1500 = 3.333 V.
- R3 disabled: M = 10 × 1000 / 2000 = 5.000 V and R3 carries no current.
- Enabled again (or undone): 3.333 V.
- Saved and reopened: R3 is still disabled (Disabled="true" in the .sim1), M = 5 V.
A subcircuit (74HC04, input 1A on ground): its output 1Y drives R4 1 kΩ to ground high (> 4 V);
disabled, the chip is cut out and R4 reads 0 V.
"""

import os
import tempfile

from harness import run_test


def mid(sim):
    return abs(sim.read("R2")["voltage"])


def test(sim):
    sim.cli("circuit", "new", "--discard")
    sim.cli("comp", "add", "Battery", "--label", "B1", "--at", "0,0", "Voltage=10")
    sim.cli("comp", "add", "Resistor", "--label", "R1", "--at", "80,-40", "Resistance=1000")
    sim.cli("comp", "add", "Resistor", "--label", "R2", "--at", "160,0", "--rot", "90", "Resistance=1000")
    sim.cli("comp", "add", "Resistor", "--label", "R3", "--at", "240,0", "--rot", "90", "Resistance=1000")
    sim.cli("comp", "add", "Ground", "--label", "G", "--at", "0,80")
    sim.cli("wire", "add", "B1.lPin", "R1.lPin")
    sim.cli("wire", "add", "R1.rPin", "R2.lPin")
    sim.cli("wire", "add", "R2.lPin", "R3.lPin")
    sim.cli("wire", "add", "R2.rPin", "G.Gnd")
    sim.cli("wire", "add", "R3.rPin", "G.Gnd")
    sim.cli("wire", "add", "B1.rPin", "G.Gnd")

    sim.run("10ms")
    sim.check("all fitted: M", mid(sim), 10 * 500 / 1500, tol=0.01)

    sim.cli("disable", "R3")
    sim.check("disable stops the simulation", 1 if sim.cli("sim", "status")["state"] == "stopped" else 0, 1, absolute=0)
    sim.check("comp get: disabled", 1 if sim.cli("comp", "get", "R3").get("disabled") else 0, 1, absolute=0)
    sim.run("10ms")
    sim.check("R3 disabled: M", mid(sim), 5.0, tol=0.01)
    sim.check("R3 disabled: no current", abs(sim.read("R3").get("current", 0.0)), 0.0, absolute=1e-9)

    sim.cli("undo")
    sim.check("undo enables it", 1 if sim.cli("comp", "get", "R3").get("disabled") else 0, 0, absolute=0)
    sim.run("10ms")
    sim.check("undone: M", mid(sim), 10 * 500 / 1500, tol=0.01)

    sim.cli("disable", "R3")
    path = os.path.join(tempfile.mkdtemp(), "part_disable.sim1")
    sim.cli("circuit", "save", path)
    with open(path) as f:
        sim.check("saved as Disabled=\"true\"", f.read().count('Disabled="true"'), 1, absolute=0)
    sim.cli("circuit", "open", path, "--discard")
    sim.check("reopened: disabled", 1 if sim.cli("comp", "get", "R3").get("disabled") else 0, 1, absolute=0)
    sim.run("10ms")
    sim.check("reopened: M", mid(sim), 5.0, tol=0.01)

    sim.cli("enable", "R3")
    sim.run("10ms")
    sim.check("enabled: M", mid(sim), 10 * 500 / 1500, tol=0.01)

    # A subcircuit: the package pins are cut, so its output no longer drives R4
    sim.cli("circuit", "new", "--discard")
    sim.cli("comp", "add", "74HC04", "--label", "U1", "--at", "0,0")
    sim.cli("comp", "add", "Resistor", "--label", "R4", "--at", "120,40", "--rot", "90", "Resistance=1000")
    sim.cli("comp", "add", "Ground", "--label", "G", "--at", "0,120")
    sim.cli("wire", "add", "U1.1A", "G.Gnd")
    sim.cli("wire", "add", "U1.1Y", "R4.lPin")
    sim.cli("wire", "add", "R4.rPin", "G.Gnd")
    sim.run("1ms")
    sim.check("74HC04 fitted: 1Y high", 1 if abs(sim.read("R4")["voltage"]) > 4.0 else 0, 1, absolute=0)
    sim.cli("disable", "U1")
    sim.run("1ms")
    sim.check("74HC04 disabled: R4", abs(sim.read("R4")["voltage"]), 0.0, absolute=1e-6)


if __name__ == "__main__":
    run_test(test)
