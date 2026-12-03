"""Inductor saturation (specs/saturation-and-fet-ratings.md § 2; led_driver: a saturating coil is one
explanation for CS reaching the OCP level).

New properties: Isat (A, 0 = none), SatDrop (% fall of the inductance at Isat, default 20),
SatFloor (% of L left deep in saturation, default 10). Incremental inductance
    L(i) = L0 * ( f + (1 - f) / (1 + (|i|/I1)^4) ),  I1 = Isat / ((1-f)/(1-d-f) - 1)^(1/4)

Circuit: Fixed Voltage 10 V -> L1 (1 mH) -> R1 (1 ohm) -> ground; the current rises as
di/dt = (10 - i*R)/L(i), towards 10 A. The reference is that ODE integrated here in 1 ns steps.
1. Isat 0 (as before): i(t) = 10 (1 - e^(-t/1ms)): 1.813 A at 0.2 ms, 6.321 A at 1 ms.
2. Isat 2 A (d 20 %, f 10 %): the current runs away above 2 A: at 0.2 ms L is still near 1 mH
   (1.85 A from the ODE), at 0.5 ms and 1 ms the ODE values (well above the linear 3.93 / 6.32 A).
3. SatDrop 30, SatFloor 5: the ODE with those numbers.
4. State: LINEAR below Isat, SATURATED above (only with Isat set); read gives l_now (H).
5. Saving: Isat 0 and the default SatDrop / SatFloor are not written; set values survive reopening.
"""

import math
import os
import tempfile
from harness import run_test

V, R, L0 = 10.0, 1.0, 1e-3


def lsat(i, isat, d, f):
    if isat <= 0:
        return L0
    i1 = isat / ((1 - f) / (1 - d - f) - 1) ** 0.25
    return L0 * (f + (1 - f) / (1 + (abs(i) / i1) ** 4))


def ode(t_end, isat, d=0.2, f=0.1, dt=1e-9):
    i, t = 0.0, 0.0
    while t < t_end - dt / 2:
        i += (V - i * R) / lsat(i, isat, d, f) * dt
        t += dt
    return i


def build(sim, extra=()):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Fixed Voltage", "--label", "VS", "--at", "-120,0", "Voltage=10", "Out=true")
    c("comp", "add", "Inductor", "--label", "L1", "--at", "-40,0", "Inductance=1 mH", *extra)
    c("comp", "add", "Resistor", "--label", "R1", "--at", "40,0", "Resistance=1")
    c("comp", "add", "Ground", "--label", "G", "--at", "120,40")
    c("wire", "add", "VS.outnod", "L1.lPin")
    c("wire", "add", "L1.rPin", "R1.lPin")
    c("wire", "add", "R1.rPin", "G.Gnd")


def current_at(sim, times):
    out, now = [], 0.0
    for t in times:
        sim.cli("sim", "run", "--for", "%gus" % ((t - now) * 1e6))
        now = t
        out.append(sim.cli("read", "L1")["current"])
    return out


def props(sim):
    return {q["name"]: q["value"] for q in sim.cli("comp", "get", "L1")["properties"]}


def test(sim):
    ts = (0.2e-3, 0.5e-3, 1e-3)

    build(sim)
    for t, i in zip(ts, current_at(sim, ts)):
        sim.check("Isat 0: i at %g ms (A)" % (t * 1e3), i, V / R * (1 - math.exp(-t * R / L0)), tol=0.01)
    sim.cli("sim", "stop")

    try:
        build(sim, ("Isat=2",))
    except Exception as e:
        sim.check("Inductor accepts Isat (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    got = current_at(sim, ts)
    for t, i in zip(ts, got):
        sim.check("Isat 2 A: i at %g ms (A)" % (t * 1e3), i, ode(t, 2.0), tol=0.02)
    r = sim.cli("read", "L1")
    sim.check("state at %.2f A: SATURATED" % got[-1], 1 if r.get("state") == "SATURATED" else 0, 1, absolute=0,
              note=str(r.get("state")))
    sim.check("l_now at %.2f A (H)" % got[-1], r.get("l_now", 0), lsat(got[-1], 2.0, 0.2, 0.1), tol=0.03)
    sim.cli("sim", "stop")

    build(sim, ("Isat=2", "SatDrop=30", "SatFloor=5"))
    for t, i in zip(ts, current_at(sim, ts)):
        sim.check("Isat 2 A, d 30 %%, f 5 %%: i at %g ms (A)" % (t * 1e3), i, ode(t, 2.0, 0.3, 0.05), tol=0.02)
    sim.cli("sim", "stop")

    build(sim, ("Isat=5",))
    current_at(sim, (0.2e-3,))
    sim.check("1.8 A, Isat 5 A: LINEAR", 1 if sim.cli("read", "L1").get("state") == "LINEAR" else 0, 1, absolute=0)
    sim.cli("sim", "stop")
    build(sim)
    current_at(sim, (1e-3,))
    sim.check("Isat 0: no state", 1 if not sim.cli("read", "L1").get("state") else 0, 1, absolute=0)
    sim.cli("sim", "stop")

    d = tempfile.mkdtemp(prefix="ind-sat-")
    build(sim)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="Inductor"' in l][0]
    for a in ("Isat=", "SatDrop=", "SatFloor="):
        sim.check("none: %s not saved" % a, 1 if a not in line else 0, 1, absolute=0)
    build(sim, ("Isat=1.5", "SatDrop=10"))
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = props(sim)
    sim.check("reopened Isat (%s)" % p.get("Isat"), 1 if str(p.get("Isat", "")).startswith("1.5") else 0, 1,
              absolute=0)
    sim.check("reopened SatDrop (%s)" % p.get("SatDrop"), 1 if str(p.get("SatDrop", "")).startswith("10") else 0, 1,
              absolute=0)


run_test(test)
