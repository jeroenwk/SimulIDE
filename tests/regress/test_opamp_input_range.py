"""An op amp flags inputs outside its common-mode range (specs/opamp-supply-current.md).

Before: the model worked the same with its inputs anywhere, even beyond its supply pins, so an
input driven below V- (the ZD-919-2's IC1A on the shunt with VEE floating up) read as a working
circuit.

Model: with Range_Check on and supply pins, an input outside V(V-) + Vcm_Low ... V(V+) + Vcm_High
sets the state "IN RANGE?" (fault colour); back inside (20 mV hysteresis) the state is the region's
again. The output is not changed: a flag, not a model of what a real part does there.

Circuit: an LM358-like follower (Vcm_Low 0, Vcm_High -1.5: inputs from V- up to V+ - 1.5 V, as the
LM358's input common-mode range), V+ 5 V, V- ground, + input on a rail set per case:
- 2 V: inside, state LINEAR;
- -0.5 V: 0.5 V below V-, state IN RANGE?;
- 4 V: above 5 - 1.5 = 3.5 V, state IN RANGE?;
- back to 2 V: LINEAR again;
- the output at -0.5 V and 4 V the same as with Range_Check off (the flag changes nothing).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from harness import run_test


def build(sim, check):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("comp", "add", "Rail", "--label", "VP", "--at", "-200,-100", "Voltage=5")
    c("comp", "add", "Rail", "--label", "VIN", "--at", "-200,0", "Voltage=2")
    c("comp", "add", "Ground", "--label", "G0", "--at", "0,100")
    c("comp", "add", "opAmp", "--label", "U", "--at", "0,0", "Power_Pins=true", "Gain=100000",
      "Range_Check=%s" % ("true" if check else "false"), "Vcm_Low=0", "Vcm_High=-1.5")
    c("wire", "add", "VP.outnod", "U.powerPos")
    c("wire", "add", "U.powerNeg", "G0.Gnd")
    c("wire", "add", "VIN.outnod", "U.inputNinv")
    c("wire", "add", "U.output", "U.inputInv")


def step(sim, vin):
    c = sim.cli
    c("comp", "set", "VIN", "Voltage=%g" % vin)
    c("sim", "run", "--for", "1ms")
    return str(c("read", "U").get("state")), c("probe", "U.output")[0]["voltage"]


def test(sim):
    build(sim, True)
    seen = {}
    for vin in (2, -0.5, 4, 2):
        st, out = step(sim, vin)
        seen.setdefault(vin, []).append((st, out))
    sim.cli("sim", "stop")
    (st2a, _), (st2b, _) = seen[2]
    st_lo, out_lo = seen[-0.5][0]
    st_hi, out_hi = seen[4][0]
    sim.check("in 2 V: LINEAR", 1 if "LINEAR" in st2a else 0, 1, absolute=0, note=st2a)
    sim.check("in -0.5 V (below V-): IN RANGE?", 1 if "IN RANGE" in st_lo else 0, 1, absolute=0, note=st_lo)
    sim.check("in 4 V (above V+ - 1.5 V): IN RANGE?", 1 if "IN RANGE" in st_hi else 0, 1, absolute=0, note=st_hi)
    sim.check("back to 2 V: LINEAR", 1 if "LINEAR" in st2b else 0, 1, absolute=0, note=st2b)

    build(sim, False)
    _, ref_lo = step(sim, -0.5)
    _, ref_hi = step(sim, 4)
    sim.cli("sim", "stop")
    sim.check("in -0.5 V: output unchanged by the flag (V)", out_lo, ref_lo, absolute=1e-9)
    sim.check("in 4 V: output unchanged by the flag (V)", out_hi, ref_hi, absolute=1e-9)


run_test(test)
