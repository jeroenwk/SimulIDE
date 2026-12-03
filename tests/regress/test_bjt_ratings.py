"""BJT Ratings check (specs/part-ratings.md § 3): breakdown voltages and rating states from the
model's absolute maximum ratings, only with the checkbox on.

Part: S9013H (Fairchild SS9013: VCEO 20 V, VEBO 5 V, IC 500 mA, PC 625 mW [DOC p. 1]; gain 170).
With Ratings on, BVebo = 1.4 x VEBO = 7 V and BVceo = 1.2 x VCEO = 24 V [INFERRED, the spec's rule],
with the breakdown knee of e-bjt.cpp (5 mA at BV, e-fold per Vt). Averages: first-order, 100 ms
(as the diode's IF(AV)).

1. E-B: base from -12 V through 10 k, emitter grounded. Ratings off: no breakdown, VBE = -12 V.
   On: IEB = (12 - 7)/10 k = 0.5 mA, VBE = -(7 + Vt ln(0.5/5)) = -6.94 V, state BREAKDOWN.
   On with BVebo typed as 5 V: the typed value wins, -4.94 V.
2. OVER (current): collector to 5 V through 7 R, base from 5 V through 100 R (saturated).
   IC = (5 - VCEsat)/7 = 0.70 A; the 100 ms average passes 0.5 A at 0.1 ln(1/(1-0.5/0.7)) = 125 ms.
   SAT at 80 ms, OVER at 250 ms.
3. PEAK: the same with 4 R: IC = 1.22 A, above 2 x ICmax (no ICM on the sheet: 2 x IC [INFERRED]).
4. OVER (power): collector to 12 V through 20 R, base from 5 V through 7.3 k: IB = 0.59 mA,
   IC = 0.11 A (gain 170 at VCE 1 V, x (1 + 9 V / VA 90.7 V) with the Early effect = 187), VCE = 9.8 V,
   P = VCE x IC + VBE x IB = 1.07 W, computed from the readings; the average passes 625 mW at about
   0.1 ln(1/(1-0.625/1.07)) = 88 ms. ACTIVE at 50 ms, OVER at 250 ms, p_avg = P (1 - e^-2.5).
5. OVERVOLT: collector to 22 V through 1 k, base to ground through 10 k: VCE = 22 V, above VCEO
   (20 V) and below BVceo (24 V), no current.
6. Saving: with Ratings off and the model's ratings, no Ratings / VCEO / VEBO / ICmax / Ptot
   attribute is written (old circuits save byte-identical); Ratings on and a typed VCEO survive
   save and reopen.
"""

import os
import tempfile
from harness import run_test


def new(sim, extra, rc, vcc, rb, vb):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "BJT", "--label", "Q1", "--at", "0,0", "Model=S9013H", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "8,120")
    c("comp", "add", "Fixed Voltage", "--label", "VCC", "--at", "-40,-160", "Voltage=%g" % vcc, "Out=true")
    c("comp", "add", "Resistor", "--label", "RC", "--at", "8,-80", "--rot", "90", "Resistance=%g" % rc)
    c("comp", "add", "Fixed Voltage", "--label", "VB", "--at", "-160,0", "Voltage=%g" % vb, "Out=true")
    c("comp", "add", "Resistor", "--label", "RB", "--at", "-80,0", "Resistance=%g" % rb)
    c("wire", "add", "VCC.outnod", "RC.lPin")
    c("wire", "add", "RC.rPin", "Q1.collector")
    c("wire", "add", "Q1.emiter", "G.Gnd")
    c("wire", "add", "VB.outnod", "RB.lPin")
    c("wire", "add", "RB.rPin", "Q1.base")


def state(sim):
    return sim.cli("read", "Q1").get("state")


def is_(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def props(sim):
    return {q["name"]: q["value"] for q in sim.cli("comp", "get", "Q1")["properties"]}


def test(sim):
    try:
        new(sim, ["Ratings=true"], 1000, 5, 10000, -12)
    except Exception as e:                                  # no Ratings property yet
        sim.check("BJT accepts Ratings (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    p = props(sim)
    sim.check("S9013H VCEO (%s)" % p.get("VCEO"), 1 if str(p.get("VCEO", "")).startswith("20") else 0, 1, absolute=0)

    # 1. E-B breakdown
    sim.cli("sim", "run", "--for", "5ms")
    sim.check("Ratings on: VBE at -BVebo = -1.4 x 5 V (V)", sim.cli("probe", "Q1.base")[0]["voltage"], -6.94,
              absolute=0.05)
    is_(sim, "Ratings on, E-B", state(sim), "BREAKDOWN")
    sim.cli("sim", "stop")
    new(sim, [], 1000, 5, 10000, -12)
    sim.cli("sim", "run", "--for", "5ms")
    sim.check("Ratings off: no breakdown (V)", sim.cli("probe", "Q1.base")[0]["voltage"], -12, absolute=0.05)
    is_(sim, "Ratings off, E-B", state(sim), "OFF")
    sim.cli("sim", "stop")
    new(sim, ["Ratings=true", "BVebo=5 V"], 1000, 5, 10000, -12)
    sim.cli("sim", "run", "--for", "5ms")
    sim.check("typed BVebo 5 V wins (V)", sim.cli("probe", "Q1.base")[0]["voltage"], -4.94, absolute=0.05)
    sim.cli("sim", "stop")

    # 2. OVER on the collector current
    new(sim, ["Ratings=true"], 7, 5, 100, 5)
    sim.cli("sim", "run", "--for", "80ms")
    is_(sim, "0.7 A, 80 ms", state(sim), "SAT")
    sim.cli("sim", "run", "--for", "170ms")
    is_(sim, "0.7 A, 250 ms", state(sim), "OVER")
    r = sim.cli("read", "Q1")
    sim.check("ic_avg at 250 ms (A)", r.get("ic_avg", 0), 0.70 * (1 - 2.718281828 ** -2.5), tol=0.05)
    sim.cli("sim", "stop")

    # 3. PEAK
    new(sim, ["Ratings=true"], 4, 5, 100, 5)
    sim.cli("sim", "run", "--for", "10ms")
    is_(sim, "1.22 A", state(sim), "PEAK")
    sim.cli("sim", "stop")

    # 4. OVER on the power
    new(sim, ["Ratings=true"], 20, 12, 7300, 5)
    sim.cli("sim", "run", "--for", "50ms")
    is_(sim, "1 W, 50 ms", state(sim), "ACTIVE")
    sim.cli("sim", "run", "--for", "200ms")
    is_(sim, "1 W, 250 ms", state(sim), "OVER")
    r = sim.cli("read", "Q1")
    vc = sim.cli("probe", "Q1.collector")[0]["voltage"]
    vb = sim.cli("probe", "Q1.base")[0]["voltage"]
    p = vc * r["i_collector"] + vb * r["i_base"]
    sim.check("power from the readings (W)", p, 1.07, tol=0.03)
    sim.check("p_avg at 250 ms (W)", r.get("p_avg", 0), p * (1 - 2.718281828 ** -2.5), tol=0.01)
    sim.cli("sim", "stop")

    # 5. OVERVOLT
    new(sim, ["Ratings=true"], 1000, 22, 10000, 0)
    sim.cli("sim", "run", "--for", "5ms")
    is_(sim, "VCE 22 V", state(sim), "OVERVOLT")
    sim.check("vce_max (V)", sim.cli("read", "Q1").get("vce_max", 0), 22, absolute=0.1)
    sim.check("no breakdown current below BVceo (V across RC)",
              22 - sim.cli("probe", "Q1.collector")[0]["voltage"], 0, absolute=0.01)
    sim.cli("sim", "stop")

    # 6. Saving
    d = tempfile.mkdtemp(prefix="bjt-ratings-")
    new(sim, [], 1000, 5, 10000, 0)
    f = os.path.join(d, "off.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="BJT"' in l][0]
    for a in ("Ratings=", "VCEO=", "VEBO=", "ICmax=", "Ptot="):
        sim.check("off: %s not saved" % a, 1 if a not in line else 0, 1, absolute=0)
    new(sim, ["Ratings=true", "VCEO=25 V"], 1000, 5, 10000, 0)
    f = os.path.join(d, "on.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = props(sim)
    sim.check("reopened Ratings (%s)" % p.get("Ratings"), 1 if str(p.get("Ratings")) == "true" else 0, 1, absolute=0)
    sim.check("reopened VCEO (%s)" % p.get("VCEO"), 1 if str(p.get("VCEO", "")).startswith("25") else 0, 1,
              absolute=0)
    sim.check("reopened Model (%s)" % p.get("Model"), 1 if p.get("Model") == "S9013H" else 0, 1, absolute=0)


run_test(test)
