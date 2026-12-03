"""Phototransistor Ratings check and states (specs/saturation-and-fet-ratings.md § 6). BPW85B: base
photocurrent 7.3 nA/lx, gain 500, so IC = 3.65 uA/lx; ratings VCEO 70 V, IC 50 mA, Ptot 100 mW
(recalled), BVceo 70 V (the model's).

Circuit: PT1 (no base pin), emitter grounded, collector from VC through RL.
1. 1000 lx, VC 10 V, RL 1 k: IC 3.65 mA, VCE 6.35 V: ACTIVE (Ratings on). Off: no state at all.
   Dark: OFF.
2. ICmax 2 mA, RL 100: the 100 ms average passes 2 mA at 0.1 ln(1/(1 - 2/3.65)) = 80 ms: OVER at
   300 ms. ICmax 1 mA (PEAK above 2 x 1 mA): PEAK.
3. VCEO 60 V, dark, VC 65 V: OVERVOLT (BVceo still 70 V: no breakdown).
4. Saving: Ratings off and the model's ratings are not written; set values survive reopening.
"""

import os
import tempfile
from harness import run_test


def build(sim, vc, rl, lux, extra=()):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Phototransistor", "--label", "PT1", "--at", "0,0", "Model=BPW85B", "Lux=%g" % lux, *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,80")
    c("comp", "add", "Fixed Voltage", "--label", "VC", "--at", "-200,-80", "Voltage=%g" % vc, "Out=true")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "-120,-80", "Resistance=%g" % rl)
    c("wire", "add", "VC.outnod", "RL.lPin")
    c("wire", "add", "RL.rPin", "PT1.collector")
    c("wire", "add", "PT1.emitter", "G.Gnd")


def run(sim, t="5ms"):
    sim.cli("sim", "run", "--for", t)


def rd(sim):
    return sim.cli("read", "PT1")


def same(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def test(sim):
    try:
        build(sim, 10, 1000, 1000, ("Ratings=true",))
    except Exception as e:
        sim.check("Phototransistor accepts Ratings (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    run(sim)
    r = rd(sim)
    sim.check("IC at 1000 lx (A)", r.get("i_collector", 0), 3.65e-3, tol=0.05)
    same(sim, "1000 lx, 6 V", r.get("state"), "ACTIVE")
    sim.cli("sim", "stop")
    build(sim, 10, 1000, 1000)
    run(sim)
    sim.check("Ratings off: no state", 1 if not rd(sim).get("state") else 0, 1, absolute=0)
    sim.cli("sim", "stop")
    build(sim, 10, 1000, 0, ("Ratings=true",))
    run(sim)
    same(sim, "dark", rd(sim).get("state"), "OFF")
    sim.cli("sim", "stop")

    build(sim, 10, 100, 1000, ("Ratings=true", "ICmax=0.002"))
    run(sim, "300ms")
    same(sim, "3.65 mA, ICmax 2 mA, 300 ms", rd(sim).get("state"), "OVER")
    sim.cli("sim", "stop")
    build(sim, 10, 100, 1000, ("Ratings=true", "ICmax=0.001"))
    run(sim)
    same(sim, "3.65 mA, ICmax 1 mA", rd(sim).get("state"), "PEAK")
    sim.cli("sim", "stop")

    build(sim, 65, 1000, 0, ("Ratings=true", "VCEO=60"))
    run(sim)
    same(sim, "65 V on VCEO 60", rd(sim).get("state"), "OVERVOLT")
    sim.cli("sim", "stop")

    d = tempfile.mkdtemp(prefix="pt-rat-")
    build(sim, 10, 1000, 100)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="Phototransistor"' in l][0]
    for a in ("Ratings=", "VCEO=", "ICmax=", "Ptot="):
        sim.check("off: %s not saved" % a, 1 if (" " + a) not in line else 0, 1, absolute=0)
    build(sim, 10, 1000, 100, ("Ratings=true", "ICmax=0.02"))
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = {q["name"]: q["value"] for q in sim.cli("comp", "get", "PT1")["properties"]}
    for k, v in (("Ratings", "true"), ("ICmax", "0.02"), ("Model", "BPW85B")):
        sim.check("reopened %s (%s)" % (k, p.get(k)), 1 if str(p.get(k, "")).startswith(v) else 0, 1, absolute=0)


run_test(test)
