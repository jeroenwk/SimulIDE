"""MOSFET Ratings check (specs/saturation-and-fet-ratings.md § 4): VDS, VGS, ID, IDM, Ptot, and with
the check on a body diode that breaks down (avalanche) at 1.2 x VDS.

Circuit: N channel (RDSon 1 ohm, Threshold 3 V), source grounded; drain from VD through RL; gate
from VG (or tied to the drain).
1. Avalanche: VD 100 V, RL 1 k, gate 0, VDS 60 V: the drain clamps near 1.2 x 60 = 72 V, about
   (100 - 72)/1k = 28 mA through the body diode: AVALANCHE. Ratings off: no current, VDS 100 V.
2. VDS 90 V (breakdown 108 V) at 100 V: OVERVOLT, no avalanche current.
3. Gate 25 V (VGS rating 20 V), VD 10 V, RL 1 k: OVERVOLT.
4. VD 12 V, RL 5 ohm, gate 10 V: ID = 12/6 = 2 A in the channel.
   ID 1.5 A: the 100 ms average passes 1.5 A at 0.1 ln(1/(1 - 1.5/2)) = 139 ms: OHMIC at 40 ms,
   OVER at 300 ms. IDM 1 A: PEAK at once. ID 0.4 A, IDM 0 (= 1.6 A): PEAK. Ptot 1 W (I^2 RDSon
   = 4 W): OVER at 300 ms.
5. Body diode forward: gate tied to the drain, VD -5 V, RL 100: Ratings on, about
   (5 - 0.77)/100 = 42 mA source -> drain (IS 0.1 nA, n 1.5); off: no current.
6. Ratings off: no rating state at 2 A with ID 1.5 A set.
7. Saving: Ratings off and the default ratings are not written; set values survive reopening.
"""

import os
import tempfile
from harness import run_test


def build(sim, vd, rl, vg=0.0, extra=(), gate_to_drain=False):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Mosfet", "--label", "M1", "--at", "0,0", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,80")
    c("comp", "add", "Fixed Voltage", "--label", "VD", "--at", "-200,-80", "Voltage=%g" % vd, "Out=true")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "-120,-80", "Resistance=%g" % rl)
    c("wire", "add", "VD.outnod", "RL.lPin")
    c("wire", "add", "RL.rPin", "M1.Dren")
    c("wire", "add", "M1.Sour", "G.Gnd")
    if gate_to_drain:
        c("wire", "add", "M1.Gate", "M1.Dren")
    else:
        c("comp", "add", "Fixed Voltage", "--label", "VG", "--at", "-200,40", "Voltage=%g" % vg, "Out=true")
        c("wire", "add", "VG.outnod", "M1.Gate")


def run(sim, t="5ms"):
    sim.cli("sim", "run", "--for", t)


def rd(sim):
    return sim.cli("read", "M1")


def same(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def test(sim):
    try:
        build(sim, 100, 1000, extra=("Ratings=true", "VDS=60"))
    except Exception as e:
        sim.check("Mosfet accepts Ratings (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    run(sim)
    r = rd(sim)
    sim.check("avalanche: VDS clamped (V)", r["vds"], 72, absolute=3)
    sim.check("avalanche current (A, reverse body diode)", -r.get("i_body", 0), (100 - 72) / 1000, tol=0.15)
    same(sim, "avalanche state", r.get("state"), "AVALANCHE")
    sim.cli("sim", "stop")
    build(sim, 100, 1000, extra=("VDS=60",))
    run(sim)
    sim.check("Ratings off: VDS (V)", rd(sim)["vds"], 100, absolute=0.1)
    sim.cli("sim", "stop")

    build(sim, 100, 1000, extra=("Ratings=true", "VDS=90"))
    run(sim)
    r = rd(sim)
    same(sim, "100 V on VDS 90", r.get("state"), "OVERVOLT")
    sim.check("no avalanche below 108 V (A)", abs(r.get("i_body", 1)), 0, absolute=1e-5)
    sim.cli("sim", "stop")

    build(sim, 10, 1000, vg=25, extra=("Ratings=true",))
    run(sim)
    same(sim, "VGS 25 V", rd(sim).get("state"), "OVERVOLT")
    sim.cli("sim", "stop")

    build(sim, 12, 5, vg=10, extra=("Ratings=true", "ID=1.5"))
    run(sim, "40ms")
    r = rd(sim)
    sim.check("channel current (A)", r["i_drain"], 2.0, tol=0.02)
    same(sim, "2 A, ID 1.5 A, 40 ms", r.get("state"), "OHMIC")
    run(sim, "260ms")
    same(sim, "2 A, ID 1.5 A, 300 ms", rd(sim).get("state"), "OVER")
    sim.cli("sim", "stop")
    build(sim, 12, 5, vg=10, extra=("Ratings=true", "ID=10", "IDM=1"))
    run(sim)
    same(sim, "2 A, IDM 1 A", rd(sim).get("state"), "PEAK")
    sim.cli("sim", "stop")
    build(sim, 12, 5, vg=10, extra=("Ratings=true", "ID=0.4"))
    run(sim)
    same(sim, "2 A, ID 0.4 A (IDM 1.6 A)", rd(sim).get("state"), "PEAK")
    sim.cli("sim", "stop")
    build(sim, 12, 5, vg=10, extra=("Ratings=true", "Ptot=1"))
    run(sim, "300ms")
    r = rd(sim)
    same(sim, "4 W, Ptot 1 W", r.get("state"), "OVER")
    sim.check("p_avg at 300 ms (W)", r.get("p_avg", 0), 4 * (1 - 2.718281828 ** -3), tol=0.05)
    sim.cli("sim", "stop")

    build(sim, -5, 100, extra=("Ratings=true",), gate_to_drain=True)
    run(sim)
    sim.check("body diode forward (A)", rd(sim).get("i_body", 0), (5 - 0.77) / 100, tol=0.05)
    sim.cli("sim", "stop")
    build(sim, -5, 100, gate_to_drain=True)
    run(sim)
    sim.check("Ratings off: no body diode, VDS (V)", rd(sim)["vds"], -5, absolute=0.01)
    sim.cli("sim", "stop")

    build(sim, 12, 5, vg=10, extra=("ID=1.5",))
    run(sim, "300ms")
    same(sim, "Ratings off at 2 A", rd(sim).get("state"), "OHMIC")
    sim.cli("sim", "stop")

    d = tempfile.mkdtemp(prefix="mosfet-rat-")
    build(sim, 12, 5, vg=10)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="Mosfet"' in l][0]
    for a in ("Ratings=", "VDS=", "VGS=", "ID=", "IDM=", "Ptot="):
        sim.check("off: %s not saved" % a, 1 if (" " + a) not in line else 0, 1, absolute=0)
    build(sim, 12, 5, vg=10, extra=("Ratings=true", "VDS=600", "ID=4"))
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = {q["name"]: q["value"] for q in sim.cli("comp", "get", "M1")["properties"]}
    for k, v in (("Ratings", "true"), ("VDS", "600"), ("ID", "4")):
        sim.check("reopened %s (%s)" % (k, p.get(k)), 1 if str(p.get(k, "")).startswith(v) else 0, 1, absolute=0)


run_test(test)
