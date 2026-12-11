"""A pin's current sums its part's internal ePins on the node, from a cached list (speed).

Pin::getCurrent() used to build a QString prefix and compare it with every ePin of the node at
every call; triggers on a current call it at every step (about 40 % of the simulation thread on
solder_station's zd919 controller). The list of ePins to add is now built once per node layout
(the node and its epinsGen, which changes whenever an ePin joins or leaves it).

This checks that the cache follows the layout: an op amp with Iq 1 mA (two internal ePins on its
supply nodes, specs/opamp-supply-current.md) and V- through 1 k to ground:
- run 1, Iq 1 mA: the V+ pin carries +1 mA (Ohm's law: nothing else flows into the part there);
- run 2, Iq set to 0 between the runs (the internal ePins leave the nodes): 0 A, not a stale 1 mA;
- run 3, Iq 2 mA again: +2 mA.
And a current trigger on that pin, which reads it at every step: the supply is switched on
0.5 ms into run 1 (S between the rail and V+), so the current rises through 0.5 mA once: one hit.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from harness import run_test


def test(sim):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Rail", "--label", "VP", "--at", "-200,-100", "Voltage=9")
    c("comp", "add", "Ground", "--label", "G0", "--at", "-200,200")
    c("comp", "add", "Resistor", "--label", "R1", "--at", "-100,-40", "Resistance=10k")
    c("comp", "add", "Resistor", "--label", "R2", "--at", "-100,60", "Resistance=10k")
    c("comp", "add", "opAmp", "--label", "U", "--at", "0,0", "Power_Pins=true", "Iq=1mA")
    c("comp", "add", "Resistor", "--label", "RN", "--at", "0,120", "Resistance=1k")
    c("comp", "add", "Switch", "--label", "S", "--at", "-120,-140")
    c("wire", "add", "VP.outnod", "S.pinP0")
    c("wire", "add", "S.switch0pinN", "U.powerPos")
    c("wire", "add", "VP.outnod", "R1.lPin")
    c("wire", "add", "R1.rPin", "R2.lPin")
    c("wire", "add", "R2.rPin", "G0.Gnd")
    c("wire", "add", "R1.rPin", "U.inputNinv")
    c("wire", "add", "U.output", "U.inputInv")
    c("wire", "add", "U.powerNeg", "RN.lPin")
    c("wire", "add", "RN.rPin", "G0.Gnd")
    t = c("trigger", "add", "U.powerPos:i", "rise:0.5mA", "--name", "supply current up")

    def run(iq):
        c("sim", "stop")
        c("comp", "set", "U", "Iq=%gmA" % iq)
        c("ui", "set", "S", "off")
        c("sim", "run", "--for", "0.5ms")
        c("ui", "set", "S", "on")
        c("sim", "run", "--for", "0.5ms")
        i = c("probe", "U.powerPos")[0]["current"]
        hits = {x["name"]: x["hits"] for x in c("trigger", "list")}["supply current up"]
        return i, hits

    i1, h1 = run(1)
    sim.check("run 1, Iq 1 mA: V+ pin current (A)", i1, 1e-3, absolute=5e-6)
    sim.check("run 1: the current trigger fired once", h1, 1, absolute=0)
    i2, _ = run(0)
    sim.check("run 2, Iq 0: V+ pin current (A), not a stale 1 mA", i2, 0.0, absolute=1e-9)
    i3, _ = run(2)
    sim.check("run 3, Iq 2 mA: V+ pin current (A)", i3, 2e-3, absolute=1e-5)
    c("sim", "stop")


run_test(test)
