"""Transformer winding resistance (electronics TODO `trafo-winding-res`, specs/part-ratings.md § 6,
create-circuit #905).

SimulIDE's Transformer had no copper resistance: on the soldering station's board a dead short drew
34 A rms where the real 30 VA transformer gives about 13 A. New properties PrimaryRes and
SecondaryRes (ohm): one value per coil in the layout of Primary / Secondary ("0.2,0.8"), or one
value for the side, split over its coils in proportion to their turns. Each coil already has two
1 mOhm series resistors between its pins and its inner nodes (e-coil.cpp): the winding resistance
goes into them, half each.

Circuit: WaveGen 10 V peak (7.071 V rms), 50 Hz, on the primary (P00, P01 to ground); Primary 10,
Secondary 1 (ratio 10:1, 0.7071 V rms open), CoupCoeff 0.9999, BaseInd 1 H (L1 100 H, L2 1 H); a
load RL on the secondary (S01 grounded). Referred to the secondary the source is 0.7071 V rms behind
Rs = SecondaryRes + PrimaryRes/100 + 2 mOhm (+ 20 uOhm) and the leakage reactance
X = 2 pi 50 Hz x L2 (1 - k^2) = 0.0628 ohm; V(RL) = 0.7071 x RL / |RL + Rs + jX|.

1. No resistance (as before), RL 10 ohm: 0.7071 x 10/|10.002 + j0.0628| = 0.7069 V.
2. PrimaryRes 50, SecondaryRes 0.5, RL 10: Rs = 1.002: 0.6427 V (the drop under load).
3. RL 0.01 (a short): 0.7071/|1.012 + j0.0628| = 0.697 A; without resistance
   0.7071/|0.012 + j0.0628| = 11.0 A.
4. Secondary "1,1" (two coils, S00-S01 and S01-S02), SecondaryRes "0.2,0.8", RL 1 ohm across each:
   0.7071 x 1/|1.202 + jX| = 0.588 V and 0.7071 x 1/|1.802 + jX| = 0.392 V (leakage of 1 H coils);
   SecondaryRes "1" splits by turns, 0.5 each: 0.7071/|1.502 + jX| = 0.470 V on both.
5. Saving: without resistance the attributes are not written; set, they survive save and reopen.
"""

import math
import os
import tempfile
from harness import run_test

X = 2 * math.pi * 50 * 1.0 * (1 - 0.9999 ** 2)
V2 = 10 / math.sqrt(2) / 10


def build(sim, rl, extra=(), secondary="1", second_coil=False):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "WaveGen", "--label", "GEN", "--at", "-160,0", "Wave_Type=Sine", "Freq=50 Hz",
      "Semi_Ampli=10 V", "Mid_Volt=0 V", "Steps=1000", "Always_On=true")
    c("comp", "add", "Transformer", "--label", "T1", "--at", "0,0", "CoupCoeff=0.9999", "BaseInd=1 H",
      "Primary=10", "Secondary=%s" % secondary, *extra)
    c("comp", "add", "Ground", "--label", "G1", "--at", "-80,120")
    c("comp", "add", "Ground", "--label", "G2", "--at", "80,120")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "160,0", "--rot", "90", "Resistance=%g" % rl)
    c("wire", "add", "GEN.outnod", "T1.P00Pin")
    c("wire", "add", "T1.P01Pin", "G1.Gnd")
    if not second_coil:
        c("wire", "add", "T1.S00Pin", "RL.lPin")
        c("wire", "add", "T1.S01Pin", "RL.rPin")
        c("wire", "add", "T1.S01Pin", "G2.Gnd")
    else:                                  # the second coil of "1,1": S01-S02
        c("wire", "add", "T1.S01Pin", "RL.lPin")
        c("wire", "add", "T1.S02Pin", "RL.rPin")
        c("wire", "add", "T1.S02Pin", "G2.Gnd")


def vrms(sim):
    sim.cli("sim", "run", "--for", "100ms", timeout=120)
    ch = sim.cli("sim", "average", "--for", "40ms", "RL.lPin")["channels"]
    sim.cli("sim", "stop")
    return ch[0]["voltage"]["rms"]


def expect(rl, rs):
    return V2 * rl / abs(complex(rl + rs, X))


def test(sim):
    build(sim, 10)
    sim.check("no resistance, RL 10 ohm (V rms)", vrms(sim), expect(10, 0.002), tol=0.005)
    try:
        build(sim, 10, ("PrimaryRes=50", "SecondaryRes=0.5"))
    except Exception as e:                                 # no such property yet
        sim.check("Transformer accepts PrimaryRes (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    sim.check("PrimaryRes 50, SecondaryRes 0.5, RL 10 ohm (V rms)", vrms(sim), expect(10, 1.002), tol=0.005)

    build(sim, 0.01, ("PrimaryRes=50", "SecondaryRes=0.5"))
    sim.check("short through 1 ohm of windings (A rms)", vrms(sim) / 0.01, V2 / abs(complex(1.012, X)), tol=0.01)
    build(sim, 0.01)
    sim.check("short, no resistance (A rms)", vrms(sim) / 0.01, V2 / abs(complex(0.012, X)), tol=0.03)

    build(sim, 1, ("SecondaryRes=0.2,0.8",), secondary="1,1")
    sim.check("coil 1 of 2, 0.2 ohm (V rms)", vrms(sim), expect(1, 0.202), tol=0.01)
    build(sim, 1, ("SecondaryRes=0.2,0.8",), secondary="1,1", second_coil=True)
    sim.check("coil 2 of 2, 0.8 ohm (V rms)", vrms(sim), expect(1, 0.802), tol=0.01)
    build(sim, 1, ("SecondaryRes=1",), secondary="1,1")
    sim.check("one value split by turns: coil 1, 0.5 ohm (V rms)", vrms(sim), expect(1, 0.502), tol=0.01)
    build(sim, 1, ("SecondaryRes=1",), secondary="1,1", second_coil=True)
    sim.check("one value split by turns: coil 2, 0.5 ohm (V rms)", vrms(sim), expect(1, 0.502), tol=0.01)

    d = tempfile.mkdtemp(prefix="trafo-res-")
    build(sim, 10)
    f = os.path.join(d, "none.sim1")
    sim.cli("circuit", "save", f)
    line = [l for l in open(f).read().split("<item ") if 'itemtype="Transformer"' in l][0]
    for a in ("PrimaryRes=", "SecondaryRes="):
        sim.check("none: %s not saved" % a, 1 if a not in line else 0, 1, absolute=0)
    build(sim, 10, ("PrimaryRes=66", "SecondaryRes=0.6,0.7"), secondary="11,13")
    f = os.path.join(d, "set.sim1")
    sim.cli("circuit", "save", f)
    sim.cli("circuit", "open", f, "--discard")
    p = {q["name"]: q["value"] for q in sim.cli("comp", "get", "T1")["properties"]}
    sim.check("reopened PrimaryRes (%s)" % p.get("PrimaryRes"), 1 if str(p.get("PrimaryRes")).startswith("66") else 0,
              1, absolute=0)
    sim.check("reopened SecondaryRes (%s)" % p.get("SecondaryRes"),
              1 if str(p.get("SecondaryRes")).replace(" ", "").startswith("0.6,0.7") else 0, 1, absolute=0)


run_test(test)
