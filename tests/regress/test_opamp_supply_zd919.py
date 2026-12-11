"""The case the op amp's supply current and range flag were made for (specs/opamp-supply-current.md).

solder_station SPEC §6.4.2: the ZD-919-2 soldering-station controller on a bench supply, the
transformer unplugged (T and WG not fitted), 9 V from PSU1 on VCC. Its LM358 (IC1A, IC1B) has VEE
on its V- pins; without the transformer nothing drives VEE, so the test plan links VEE to COM.
Frozen copy: opamp_supply/zd919_controller.sim1 (solder_station, 2026-12-11).

Before: the op amp drew no supply current, so VEE stayed at 0 V and the link changed nothing.
Now, with Iq 0.35 mA per half (the LM358's 0.7 mA per package, typical) and its input range
(Vcm_Low -0.3 V: where its input protection starts to conduct, a few mV below COM being normal for
the shunt input; Vcm_High -1.5 V):
- link not fitted: the 0.7 mA leaves through the zener ZW, forward-biased: VEE sits one diode drop
  above COM (0.4 to 0.8 V for a silicon junction at 0.7 mA); the op amps' inputs at COM are then
  below V- by more than 0.3 V: IC1A flags IN RANGE?.
- link fitted: VEE = COM (0 V within 1 mV), no flag, at rest (check 1) and with 0.5 V on the
  shunt (check 4: PSU2 through S_PSU2; its - side pulls IC1A's inputs a few mV below COM).
- Iq 0 and no link: VEE 0 V, as before the change (nothing to show the missing link).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from harness import run_test

CIRCUIT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "opamp_supply", "zd919_controller.sim1")


def bench(sim, link, iq=0.35):
    c = sim.cli
    c("sim", "stop")
    c("circuit", "open", CIRCUIT, "--discard")
    c("disable", "T,WG")                         # CZ1 unplugged
    c("enable", "PSU1,PSU2,S_PSU2,G20")
    if link:
        c("enable", "LINK")
    for u in ("IC1A", "IC1B"):
        c("comp", "set", u, "Iq=%gmA" % iq, "Range_Check=true", "Vcm_Low=-0.3", "Vcm_High=-1.5")


def reading(sim):
    sim.cli("sim", "run", "--for", "2s")
    vee = sim.cli("probe", "IC1A.powerNeg")[0]["voltage"]
    return vee, str(sim.cli("read", "IC1A").get("state"))


def test(sim):
    bench(sim, link=False)
    vee, st = reading(sim)
    sim.check("no link: VEE one diode drop above COM (V)", vee, 0.6, absolute=0.2)
    sim.check("no link: IC1A flags IN RANGE?", 1 if "IN RANGE" in st else 0, 1, absolute=0, note=st)

    bench(sim, link=True)
    vee, st = reading(sim)
    sim.check("link, check 1: VEE (V)", vee, 0.0, absolute=1e-3)
    sim.check("link, check 1: IC1A not flagged", 0 if "IN RANGE" in st else 1, 1, absolute=0, note=st)
    sim.cli("ui", "set", "S_PSU2", "on")
    vee, st = reading(sim)
    out = sim.cli("probe", "IC1A.output")[0]["voltage"]
    sim.check("link, check 4: IC1A not flagged", 0 if "IN RANGE" in st else 1, 1, absolute=0, note=st)
    sim.check("link, check 4: IC1A output about +7 V (V)", out, 7.1, absolute=0.3)

    bench(sim, link=False, iq=0)
    vee, st = reading(sim)
    sim.check("Iq 0, no link: VEE stays at COM, as before (V)", vee, 0.0, absolute=1e-3)
    sim.cli("sim", "stop")


run_test(test)
