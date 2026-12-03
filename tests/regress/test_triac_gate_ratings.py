"""Triac: a gate junction instead of a plain resistor, and a Ratings check
(electronics TODO `triac-gate`, specs/part-ratings.md § 5).

The model's gate was GateRes (100 ohm) from the gate pin to MT1: no forward drop, and it passed only
a few hundred mA. On the soldering station's board the heater current came back through the
triac's gate once R3 had burnt open: a real BT136 gate passes amperes (IGM 2 A, VGM 5 V; VGT 0.7 V
typ, 1.5 V max at IGT 5-35 mA [DOC: Philips BT136 1997, p. 1-2]).

New gate (Gate = Junction, for new parts): GateRes (1 ohm) in series with two anti-parallel
diodes to MT1, n = 2, IS = 13 nA: 0.70 V at 10 mA [INFERRED from VGT typ]. TrigCurr is still
compared with the current into the gate pin. A circuit saved without the Gate attribute loads
as Resistor (the old model), and saves without it.

Circuits: MT1 (rPin) grounded; the gate from VG through RG; MT2 (lPin) from VM through RL.
1. VG 5 V, RG 470: Ig = (5 - 0.70)/471 = 9.1 mA, the gate pin at 0.70 + 0.009 = 0.705 V
   (Resistor gate, 100 ohm: 5 x 100/570 = 0.877 V). VG -5 V: -0.705 V.
2. VG 12 V, RG 2: Ig = (12 - 1.0)/3 = 3.7 A (diode at 3.7 A: 2 x 25.9 mV x ln(3.7/13 nA) = 1.01 V).
   Resistor gate: 12/102 = 0.118 A.
3. Firing: VM 12 V, RL 100; RG 330: Ig 13 mA > TrigCurr 10 mA, the triac conducts (main current
   above 0.1 A); RG 1 k: 4.3 mA, it does not.
4. Ratings (BT136-600 defaults: IT(RMS) 4 A, ITSM 25 A, IGM 2 A, VDRM 600 V [DOC p. 1]):
   RL 0.4 ohm: about 27 A, SURGE. RL 2 ohm: about 5.4 A d.c., the rms through a 100 ms low-pass
   passes 4 A at 0.1 ln(1/(1 - 16/5.4^2)) = 76 ms: ON at 40 ms, OVER at 200 ms. Gate 3.7 A
   (case 2) with no main supply: GATE OVER. VM 700 V, RL 1 k, gate open: OVERVOLT.
   Ratings off: no rating state.
5. Saving: an old circuit's triac (no Gate attribute) reopens as Resistor and saves its line
   unchanged; Ratings off and the default ratings are not written.
"""

import os
import re
import tempfile
from harness import run_test


def build(sim, vg, rg, vm=0.0, rl=100.0, extra=(), gate_open=False):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Triac", "--label", "TR1", "--at", "0,0", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,80")
    c("comp", "add", "Fixed Voltage", "--label", "VM", "--at", "-200,-80", "Voltage=%g" % vm, "Out=true")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "-120,-80", "Resistance=%g" % rl)
    c("wire", "add", "VM.outnod", "RL.lPin")
    c("wire", "add", "RL.rPin", "TR1.lPin")
    c("wire", "add", "TR1.rPin", "G.Gnd")
    if not gate_open:
        c("comp", "add", "Fixed Voltage", "--label", "VG", "--at", "-200,80", "Voltage=%g" % vg, "Out=true")
        c("comp", "add", "Resistor", "--label", "RG", "--at", "-120,80", "Resistance=%g" % rg)
        c("wire", "add", "VG.outnod", "RG.lPin")
        c("wire", "add", "RG.rPin", "TR1.gPin")


def run(sim, t="5ms"):
    sim.cli("sim", "run", "--for", t)


def v(sim, pin):
    return sim.cli("probe", pin)[0]["voltage"]


def props(sim):
    return {q["name"]: q["value"] for q in sim.cli("comp", "get", "TR1")["properties"]}


def same(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def state(sim):
    return sim.cli("read", "TR1").get("state")


def main_current(sim, vm, rl):
    return (vm - v(sim, "TR1.lPin")) / rl


def test(sim):
    build(sim, 5, 470)
    p = props(sim)
    same(sim, "new triac Gate", p.get("Gate"), "Junction")
    sim.check("new triac GateRes (%s)" % p.get("GateRes"), 1 if str(p.get("GateRes", "")).startswith("1 ") else 0, 1,
              absolute=0)

    # 1. Forward drop, both polarities
    run(sim)
    sim.check("gate pin at 9 mA (V)", v(sim, "TR1.gPin"), 0.705, absolute=0.03)
    sim.cli("sim", "stop")
    build(sim, -5, 470)
    run(sim)
    sim.check("gate pin at -9 mA (V)", v(sim, "TR1.gPin"), -0.705, absolute=0.03)
    sim.cli("sim", "stop")
    build(sim, 5, 470, extra=("Gate=Resistor", "GateRes=100"))
    run(sim)
    sim.check("Resistor gate, 100 ohm (V)", v(sim, "TR1.gPin"), 0.877, absolute=0.01)
    sim.cli("sim", "stop")

    # 2. Amperes through the gate
    build(sim, 12, 2)
    run(sim)
    sim.check("junction gate at 12 V / 2 ohm (A)", (12 - v(sim, "TR1.gPin")) / 2, 3.66, tol=0.05)
    sim.cli("sim", "stop")
    build(sim, 12, 2, extra=("Gate=Resistor", "GateRes=100"))
    run(sim)
    sim.check("Resistor gate at 12 V / 2 ohm (A)", (12 - v(sim, "TR1.gPin")) / 2, 0.118, tol=0.05)
    sim.cli("sim", "stop")

    # 3. Firing
    build(sim, 5, 330, vm=12, rl=100)
    run(sim)
    sim.check("fires at 13 mA: main current (A)", main_current(sim, 12, 100), 0.11, tol=0.1)
    sim.cli("sim", "stop")
    build(sim, 5, 1000, vm=12, rl=100)
    run(sim)
    sim.check("stays off at 4.3 mA: main current (A)", main_current(sim, 12, 100), 0, absolute=0.002)
    sim.cli("sim", "stop")

    # 4. Ratings
    build(sim, 5, 330, vm=12, rl=0.4, extra=("Ratings=true",))
    run(sim)
    same(sim, "27 A", state(sim), "SURGE")
    sim.cli("sim", "stop")
    build(sim, 5, 330, vm=12, rl=0.4)
    run(sim)
    same(sim, "27 A, Ratings off", state(sim), "ON")
    sim.cli("sim", "stop")
    build(sim, 5, 330, vm=12, rl=2, extra=("Ratings=true",))
    run(sim, "40ms")
    same(sim, "5.4 A, 40 ms", state(sim), "ON")
    run(sim, "160ms")
    same(sim, "5.4 A, 200 ms", state(sim), "OVER")
    r = sim.cli("read", "TR1")
    i = main_current(sim, 12, 2)
    sim.check("it_rms at 200 ms (A)", r.get("it_rms", 0), i * (1 - 2.718281828 ** -2) ** 0.5, tol=0.03)
    sim.cli("sim", "stop")
    build(sim, 12, 2, extra=("Ratings=true",))
    run(sim)
    same(sim, "gate 3.7 A", state(sim), "GATE OVER")
    sim.cli("sim", "stop")
    build(sim, 0, 0, vm=700, rl=1000, extra=("Ratings=true",), gate_open=True)
    run(sim)
    same(sim, "700 V across", state(sim), "OVERVOLT")
    sim.cli("sim", "stop")

    # 5. Saving
    d = tempfile.mkdtemp(prefix="triac-gate-")
    build(sim, 5, 470)
    f = os.path.join(d, "new.sim1")
    sim.cli("circuit", "save", f)
    text = open(f).read()
    line = [l for l in text.split("<item ") if 'itemtype="Triac"' in l][0]
    sim.check("new triac saves Gate=Junction", 1 if 'Gate="Junction"' in line else 0, 1, absolute=0)
    for a in ("Ratings=", "ITrms=", "ITSM=", "IGM=", "VDRM="):
        sim.check("off: %s not saved" % a, 1 if a not in line else 0, 1, absolute=0)
    old = os.path.join(d, "old.sim1")
    open(old, "w").write(re.sub(r' Gate="Junction"', "", text))
    sim.cli("circuit", "open", old, "--discard")
    same(sim, "old circuit's triac", props(sim).get("Gate"), "Resistor")
    again = os.path.join(d, "old_again.sim1")
    sim.cli("circuit", "save", again)
    a = [l for l in open(old).read().split("<item ") if 'itemtype="Triac"' in l]
    b = [l for l in open(again).read().split("<item ") if 'itemtype="Triac"' in l]
    sim.check("old circuit's triac saves unchanged", 1 if a == b else 0, 1, absolute=0, note=str(b)[:200])


run_test(test)
