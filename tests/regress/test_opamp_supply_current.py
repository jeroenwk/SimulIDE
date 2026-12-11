"""An op amp draws its own supply current, Iq (specs/opamp-supply-current.md).

Before: with Power_Pins the supply pins carried only the output's current (#506), none of the
op amp's own. A board whose negative supply has no source of its own (the ZD-919-2 controller on
a bench supply without its VEE-COM link, solder_station SPEC §6.4.2) simulated as if it had one.

Model: Iq flows into V+ and out of V- when the supply span Vs = V(V+) - V(V-) is at least
Vk = 1 V; below it, a resistor Vk / Iq (the current Iq * Vs / Vk, reversed supplies included),
so an unpowered op amp pumps nothing into a floating node.

Circuits (a follower of a 10k/10k divider of a 9 V rail, no load, so the output carries no current):
- V- through 1 k to ground, Iq 1 mA: V- = Iq * 1k = 1.000 V; V+ pin +1 mA, V- pin -1 mA
  (Ohm's law: nothing else flows through the 1 k).
- Iq 0: V- = 0 V, both pin currents 0: today's numbers exactly.
- Rail at 0.5 V, V- on ground, Iq 1 mA: below the knee, 1 mA * 0.5 V / 1 V = 0.5 mA.
- Rail at -5 V on V+, V- on ground: the resistor region, -5 mA (the model's choice for a
  reversed supply: no runaway, no constant current forced backwards).
- V- on 1 uF to ground only, V+ 9 V, Iq 1 mA: the capacitor charges at 1 mA/uF = 1 V/ms until Vs
  nears Vk, then exponentially (tau = C * Vk / Iq = 1 ms). After 50 ms V- is within 0.05 V of
  9 V and never above it.
Speed (the spec's criterion 2): with Iq on and a stiff supply, the run's LU factorizations are at
most 2 more than with Iq 0 (the knee at power-up).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from harness import run_test


def build(sim, rail, vneg, iq):
    """vneg: '1k' (V- through 1 k to ground), 'gnd' (on ground), 'cap' (1 uF to ground only)."""
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Rail", "--label", "VP", "--at", "-200,-100", "Voltage=%g" % rail)
    c("comp", "add", "Ground", "--label", "G0", "--at", "-200,200")
    c("comp", "add", "Resistor", "--label", "R1", "--at", "-100,-40", "Resistance=10k")
    c("comp", "add", "Resistor", "--label", "R2", "--at", "-100,60", "Resistance=10k")
    c("comp", "add", "opAmp", "--label", "U", "--at", "0,0", "Power_Pins=true", "Gain=100000",
      "Iq=%gmA" % iq)
    c("wire", "add", "VP.outnod", "U.powerPos")
    c("wire", "add", "VP.outnod", "R1.lPin")
    c("wire", "add", "R1.rPin", "R2.lPin")
    c("wire", "add", "R2.rPin", "G0.Gnd")
    c("wire", "add", "R1.rPin", "U.inputNinv")
    c("wire", "add", "U.output", "U.inputInv")
    if vneg == "gnd":
        c("wire", "add", "U.powerNeg", "G0.Gnd")
    else:
        part = ("Resistor", "Resistance=1k") if vneg == "1k" else ("Capacitor", "Capacitance=1u")
        c("comp", "add", part[0], "--label", "RN", "--at", "0,120", part[1])
        c("wire", "add", "U.powerNeg", "RN.lPin")
        c("wire", "add", "RN.rPin", "G0.Gnd")


def run(sim, rail, vneg, iq, span="1ms"):
    c = sim.cli
    build(sim, rail, vneg, iq)
    c("sim", "run", "--for", span)
    vp = c("probe", "U.powerPos")[0]
    vm = c("probe", "U.powerNeg")[0]
    info = c("circuit", "info")
    c("sim", "stop")
    return vp["current"], vm["current"], vm["voltage"], info


def factorizations(info):
    """The run's LU factorizations, summed over the solver groups ('circuit info' matrix line)."""
    m = info.get("matrix")
    if isinstance(m, list):
        return sum(int(g.get("factor", g.get("factorizations", 0))) for g in m)
    import re
    return sum(int(x) for x in re.findall(r"(\d+) factor", str(m)))


def test(sim):
    ip, im, vm, info1 = run(sim, 9, "1k", 1)
    sim.check("Iq 1 mA, V- through 1k: V- (V)", vm, 1.0, absolute=0.005)
    sim.check("Iq 1 mA: V+ pin current (A)", ip, 1e-3, absolute=5e-6)
    sim.check("Iq 1 mA: V- pin current (A)", im, -1e-3, absolute=5e-6)

    ip, im, vm, info0 = run(sim, 9, "1k", 0)
    sim.check("Iq 0: V- (V)", vm, 0.0, absolute=1e-6)   # 1 nA in the 1 k: no supply current
    sim.check("Iq 0: V+ pin current (A)", ip, 0.0, absolute=1e-9)
    sim.check("Iq 0: V- pin current (A)", im, 0.0, absolute=1e-9)

    f1, f0 = factorizations(info1), factorizations(info0)
    sim.check("Iq on: extra LU factorizations (at most 2)", 1 if f1 - f0 <= 2 else 0, 1, absolute=0,
              note="Iq 0: %d, Iq 1 mA: %d" % (f0, f1))

    ip, im, vm, _ = run(sim, 0.5, "gnd", 1)
    sim.check("below the knee, 0.5 V: V+ pin current (A)", ip, 0.5e-3, absolute=5e-6)

    ip, im, vm, _ = run(sim, -5, "gnd", 1)
    sim.check("reversed supply -5 V: V+ pin current (A)", ip, -5e-3, absolute=5e-5)

    ip, im, vm, _ = run(sim, 9, "cap", 1, span="50ms")
    sim.check("V- on a capacitor only: V- (V), no runaway", vm, 9.0, absolute=0.05)
    sim.check("V- on a capacitor only: V- not above V+", 1 if vm <= 9.0 + 1e-6 else 0, 1, absolute=0,
              note="V- %.6f V" % vm)


run_test(test)
