"""BJT with a very high threshold (Vcrit) and breakdown voltages set: the solver crawled
(electronics TODO `bjt-breakdown-slow`, specs/part-ratings.md § 2, 0a).

Seen 2026-12-01 on the soldering station's circuit: T1 with Vcrit = 1 kV (to stand in for an
open junction) and BVceo 20 V, BVebo 5 V ran 6 ms of circuit time in 12 s, with no solver report.
Cause: setThreshold() computed IS = Vt / (e^(Vcrit/Vt) * sqrt 2) without the 1e-20 A clamp of
setSatCur(); at 1 kV it underflows to 0, the breakdown offset becomes -inf, limitBreak() returns
inf + (-inf) = NaN, and the 1 mV convergence test never passes.

Right result: the threshold is clamped as IS is (IS = 1e-20 A, a junction that barely conducts),
the run is as fast as without breakdown voltages, every voltage is finite. The E-B breakdown
still works: its knee is 5 mA at BVebo whatever IS is (e-bjt.cpp breakdown()), so a base driven
from -12 V through 10 k sits at VBE = -(5 V + Vt ln(0.7 mA / 5 mA)) = -4.95 V.

Circuit: NPN, emitter grounded, collector to +5 V through 1 k, base from -12 V through 10 k.
"""

import time
from harness import run_test


def build(sim, extra):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "BJT", "--label", "Q1", "--at", "0,0", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "0,120")
    c("comp", "add", "Fixed Voltage", "--label", "VCC", "--at", "-40,-160", "Voltage=5", "Out=true")
    c("comp", "add", "Resistor", "--label", "RC", "--at", "8,-80", "--rot", "90", "Resistance=1000")
    c("comp", "add", "Fixed Voltage", "--label", "VB", "--at", "-160,0", "Voltage=-12", "Out=true")
    c("comp", "add", "Resistor", "--label", "RB", "--at", "-80,0", "Resistance=10000")
    c("wire", "add", "VCC.outnod", "RC.lPin")
    c("wire", "add", "RC.rPin", "Q1.collector")
    c("wire", "add", "Q1.emiter", "G.Gnd")
    c("wire", "add", "VB.outnod", "RB.lPin")
    c("wire", "add", "RB.rPin", "Q1.base")


def run(sim, finite=None):
    t0 = time.time()
    sim.cli("sim", "run", "--for", "50ms", timeout=60)
    wall = time.time() - t0
    vbe = sim.cli("probe", "Q1.base")[0]["voltage"]
    vc = sim.cli("probe", "Q1.collector")[0]["voltage"]
    if finite:
        sim.finite(finite, "Q1")
    sim.cli("sim", "stop")
    return wall, vbe, vc


def test(sim):
    build(sim, ["BVceo=20 V", "BVebo=5 V"])
    ref, _, _ = run(sim)                       # the same circuit with the default threshold

    build(sim, ["BVceo=20 V", "BVebo=5 V", "Vcrit=1000 V"])
    wall, vbe, vc = run(sim, "Vcrit 1 kV with breakdown voltages")
    sim.check("50 ms run, wall time (s; default threshold %.2f s)" % ref, wall, 0, absolute=max(3, 5 * ref))
    sim.check("VBE held by E-B breakdown at 5 V (V)", vbe, -4.95, absolute=0.05)
    sim.check("collector off (V)", vc, 5, absolute=0.05)
    props = {q["name"]: q["value"] for q in sim.cli("comp", "get", "Q1")["properties"]}
    sim.check("IS clamped to 1e-20 A (%s)" % props.get("IS"), int("1e-20" in str(props.get("IS")).replace(" ", "")
                                                                   or "10 zA" in str(props.get("IS"))), 1, absolute=0)


run_test(test)
