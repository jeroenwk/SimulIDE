"""UJT and PUT Ratings check and states (specs/saturation-and-fet-ratings.md § 7). 2N2646: RBB 7 k,
eta 0.65; ratings IE 50 mA average, 2 A peak, VB2B1 35 V, 300 mW. 2N6027: IT 150 mA, ITRM 1 A,
VAK 40 V, 300 mW (recalled).

UJT circuit: B2 on VB, B1 grounded, the emitter from VE through RE.
1. VE 12 V, RE 330, VB 12 V: the UJT fires, IE about (12 - 2)/330 = 30 mA: ON. Ratings off: no state.
   VE 0: OFF.
2. IAV 10 mA: OVER at 300 ms. IPK 20 mA: PEAK.
3. VB 40 V, VE 0: VB2B1 40 > 35 V: OVERVOLT.
4. VE 0, VB 30 V: interbase power 30^2/7k = 0.129 W; the 100 ms average at 300 ms 0.129 (1 - e^-3).
PUT circuit: the gate on a 10 k / 10 k divider from 12 V (6 V), the anode from VA 12 V through
RA 330, the cathode grounded: the anode is above the gate, so the PUT fires and latches.
5. Fired: about (12 - 1)/330 = 33 mA: ON; IPK 10 mA: PEAK.
6. Saving: Ratings off and the model's ratings are not written; set values survive reopening.
"""

import os
import tempfile
from harness import run_test


def ujt(sim, vb, ve, re_, extra=()):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "UJT", "--label", "Q", "--at", "0,0", "Model=2N2646", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,120")
    c("comp", "add", "Fixed Voltage", "--label", "VB", "--at", "-120,-120", "Voltage=%g" % vb, "Out=true")
    c("comp", "add", "Fixed Voltage", "--label", "VE", "--at", "-200,40", "Voltage=%g" % ve, "Out=true")
    c("comp", "add", "Resistor", "--label", "RE", "--at", "-120,40", "Resistance=%g" % re_)
    c("wire", "add", "VB.outnod", "Q.base2")
    c("wire", "add", "Q.base1", "G.Gnd")
    c("wire", "add", "VE.outnod", "RE.lPin")
    c("wire", "add", "RE.rPin", "Q.emitter")


def put(sim, extra=()):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "PUT", "--label", "Q", "--at", "0,0", "Model=2N6027", *extra)
    c("comp", "add", "Ground", "--label", "G", "--at", "80,120")
    c("comp", "add", "Fixed Voltage", "--label", "VS", "--at", "-200,-120", "Voltage=12", "Out=true")
    c("comp", "add", "Resistor", "--label", "R1", "--at", "-120,-120", "Resistance=10000")
    c("comp", "add", "Resistor", "--label", "R2", "--at", "-40,-120", "Resistance=10000")
    c("comp", "add", "Fixed Voltage", "--label", "VA", "--at", "-200,40", "Voltage=12", "Out=true")
    c("comp", "add", "Resistor", "--label", "RA", "--at", "-120,40", "Resistance=330")
    c("wire", "add", "VS.outnod", "R1.lPin")
    c("wire", "add", "R1.rPin", "Q.gate")
    c("wire", "add", "Q.gate", "R2.lPin")
    c("wire", "add", "R2.rPin", "G.Gnd")
    c("wire", "add", "VA.outnod", "RA.lPin")
    c("wire", "add", "RA.rPin", "Q.anode")
    c("wire", "add", "Q.cathode", "G.Gnd")


def run(sim, t="5ms"):
    sim.cli("sim", "run", "--for", t)


def rd(sim):
    return sim.cli("read", "Q")


def same(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if got == want else 0, 1, absolute=0, note=str(got))


def test(sim):
    try:
        ujt(sim, 12, 12, 330, ("Ratings=true",))
    except Exception as e:
        sim.check("UJT accepts Ratings (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    run(sim)
    r = rd(sim)
    sim.check("UJT fired: emitter current (A)", r.get("i_main", 0), 0.030, tol=0.2)
    same(sim, "UJT fired", r.get("state"), "ON")
    sim.cli("sim", "stop")
    ujt(sim, 12, 12, 330)
    run(sim)
    sim.check("Ratings off: no state", 1 if not rd(sim).get("state") else 0, 1, absolute=0)
    sim.cli("sim", "stop")
    ujt(sim, 12, 0, 330, ("Ratings=true",))
    run(sim)
    same(sim, "UJT emitter at 0 V", rd(sim).get("state"), "OFF")
    sim.cli("sim", "stop")

    ujt(sim, 12, 12, 330, ("Ratings=true", "IAV=0.01"))
    run(sim, "300ms")
    same(sim, "30 mA, IAV 10 mA", rd(sim).get("state"), "OVER")
    sim.cli("sim", "stop")
    ujt(sim, 12, 12, 330, ("Ratings=true", "IPK=0.02"))
    run(sim)
    same(sim, "30 mA, IPK 20 mA", rd(sim).get("state"), "PEAK")
    sim.cli("sim", "stop")

    ujt(sim, 40, 0, 330, ("Ratings=true",))
    run(sim)
    same(sim, "VB2B1 40 V", rd(sim).get("state"), "OVERVOLT")
    sim.cli("sim", "stop")

    ujt(sim, 30, 0, 330, ("Ratings=true",))
    run(sim, "300ms")
    sim.check("interbase power, 100 ms average at 300 ms (W)", rd(sim).get("p_avg", 0),
              30 ** 2 / 7000 * (1 - 2.718281828 ** -3), tol=0.03)
    sim.cli("sim", "stop")

    put(sim, ("Ratings=true",))
    run(sim)
    r = rd(sim)
    sim.check("PUT fired: anode current (A)", r.get("i_main", 0), 0.033, tol=0.2)
    same(sim, "PUT fired", r.get("state"), "ON")
    sim.cli("sim", "stop")
    put(sim, ("Ratings=true", "IPK=0.01"))
    run(sim)
    same(sim, "PUT 33 mA, IPK 10 mA", rd(sim).get("state"), "PEAK")
    sim.cli("sim", "stop")

    d = tempfile.mkdtemp(prefix="unij-rat-")
    ujt(sim, 12, 0, 330)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="UJT"' in l][0]
    for a in ("Ratings=", "IAV=", "IPK=", "VMAX=", "Ptot="):
        sim.check("off: %s not saved" % a, 1 if (" " + a) not in line else 0, 1, absolute=0)
    ujt(sim, 12, 0, 330, ("Ratings=true", "VMAX=30"))
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = {q["name"]: q["value"] for q in sim.cli("comp", "get", "Q")["properties"]}
    for k, v in (("Ratings", "true"), ("VMAX", "30"), ("Model", "2N2646")):
        sim.check("reopened %s (%s)" % (k, p.get(k)), 1 if str(p.get(k, "")).startswith(v) else 0, 1, absolute=0)


run_test(test)
