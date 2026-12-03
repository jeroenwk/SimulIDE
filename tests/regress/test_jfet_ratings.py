"""JFET Ratings check (specs/saturation-and-fet-ratings.md § 5): VDS, reverse VGS, forward IG, Ptot from
the model (2N3819: 25 V, 25 V, 10 mA, 0.35 W, recalled), and with the check on the gate junctions
break down at 1.2 x VGS = 30 V when BV is left at 0.

Circuits: J1 2N3819, source grounded; drain from VD through RL; gate from VG through RG.
1. Drain and source grounded (VD 0), VG -40 V, RG 10 k: both gate junctions break down near 30 V:
   the gate near -30 V, about (40 - 30)/10k = 1 mA: BREAKDOWN. Ratings off (BV 0): gate at -40 V.
2. VG -27 V: over the 25 V rating, under the 30 V breakdown: OVERVOLT, no gate current.
3. VD 26 V, RL 1 k, VG -3.2 V (beyond pinch-off -3 V, the channel off): VDS 26 > 25: OVERVOLT.
4. Gate forward: VD 10 V, RL 1 k, VG 5 V, RG 220: IG about (5 - 0.7)/220 = 19.5 mA > 10 mA. The
   100 ms average passes 10 mA at 0.1 ln(1/(1 - 10/19.5)) = 72 ms: not OVER at 40 ms, OVER at
   300 ms. Ratings off: no rating state.
5. Ptot 0.1 W: VD 20 V, RL 100, VG 0: about IDSS 11.7 mA at 18.8 V = 0.22 W: OVER at 300 ms.
6. Saving: Ratings off and the model's ratings are not written; set values survive reopening.
"""

import os
import tempfile
from harness import run_test


def build(sim, vd, rl, vg, rg, extra=()):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Jfet", "--label", "J1", "--at", "0,0", "Model=2N3819", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,80")
    c("comp", "add", "Fixed Voltage", "--label", "VD", "--at", "-200,-80", "Voltage=%g" % vd, "Out=true")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "-120,-80", "Resistance=%g" % rl)
    c("comp", "add", "Fixed Voltage", "--label", "VG", "--at", "-200,40", "Voltage=%g" % vg, "Out=true")
    c("comp", "add", "Resistor", "--label", "RG", "--at", "-120,40", "Resistance=%g" % rg)
    c("wire", "add", "VD.outnod", "RL.lPin")
    c("wire", "add", "RL.rPin", "J1.Dren")
    c("wire", "add", "J1.Sour", "G.Gnd")
    c("wire", "add", "VG.outnod", "RG.lPin")
    c("wire", "add", "RG.rPin", "J1.Gate")


def run(sim, t="5ms"):
    sim.cli("sim", "run", "--for", t)


def rd(sim):
    return sim.cli("read", "J1")


def gate(sim):
    return sim.cli("probe", "J1.Gate")[0]["voltage"]


def same(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def test(sim):
    try:
        build(sim, 0, 1000, -40, 10000, ("Ratings=true",))
    except Exception as e:
        sim.check("Jfet accepts Ratings (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    run(sim)
    sim.check("gate breakdown: gate voltage (V)", gate(sim), -30, absolute=1.5)
    same(sim, "-40 V on the gate", rd(sim).get("state"), "BREAKDOWN")
    sim.cli("sim", "stop")
    build(sim, 0, 1000, -40, 10000)
    run(sim)
    sim.check("Ratings off: gate voltage (V)", gate(sim), -40, absolute=0.01)
    sim.cli("sim", "stop")

    build(sim, 0, 1000, -27, 10000, ("Ratings=true",))
    run(sim)
    same(sim, "-27 V on the gate", rd(sim).get("state"), "OVERVOLT")
    sim.check("no breakdown at 27 V: gate (V)", gate(sim), -27, absolute=0.01)
    sim.cli("sim", "stop")

    build(sim, 26, 1000, -3.2, 1000, ("Ratings=true",))
    run(sim)
    same(sim, "VDS 26 V", rd(sim).get("state"), "OVERVOLT")
    sim.cli("sim", "stop")

    build(sim, 10, 1000, 5, 220, ("Ratings=true",))
    run(sim, "40ms")
    r = rd(sim)
    sim.check("forward gate current (A)", r.get("i_gate", 0), 0.0195, tol=0.08)
    sim.check("40 ms: not OVER", 1 if r.get("state") != "OVER" else 0, 1, absolute=0, note=str(r.get("state")))
    run(sim, "260ms")
    same(sim, "19.5 mA into the gate, 300 ms", rd(sim).get("state"), "OVER")
    sim.cli("sim", "stop")
    build(sim, 10, 1000, 5, 220)
    run(sim, "300ms")
    sim.check("Ratings off: no rating state", 1 if rd(sim).get("state") not in ("OVER", "OVERVOLT", "BREAKDOWN")
              else 0, 1, absolute=0)
    sim.cli("sim", "stop")

    build(sim, 20, 100, 0, 1000, ("Ratings=true", "Ptot=0.1"))
    run(sim, "300ms")
    r = rd(sim)
    same(sim, "0.22 W, Ptot 0.1 W", r.get("state"), "OVER")
    sim.cli("sim", "stop")

    d = tempfile.mkdtemp(prefix="jfet-rat-")
    build(sim, 10, 1000, 0, 1000)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="Jfet"' in l][0]
    for a in ("Ratings=", "VDS=", "VGS=", "IG=", "Ptot="):
        sim.check("off: %s not saved" % a, 1 if (" " + a) not in line else 0, 1, absolute=0)
    build(sim, 10, 1000, 0, 1000, ("Ratings=true", "VGS=20"))
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = {q["name"]: q["value"] for q in sim.cli("comp", "get", "J1")["properties"]}
    for k, v in (("Ratings", "true"), ("VGS", "20"), ("VDS", "25")):
        sim.check("reopened %s (%s)" % (k, p.get(k)), 1 if str(p.get(k, "")).startswith(v) else 0, 1, absolute=0)


run_test(test)
