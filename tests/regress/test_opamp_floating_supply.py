"""An op amp whose supply pins float on a moving node works relative to its supply (led_driver COMP buffer).

With Use Supply Pins, the output was gain x (V+in - V-in) measured from circuit ground, and the
GBW pole and the slew ramp worked on that absolute output. A real op amp's output sits between
its own supply pins: lift the whole op amp, supply and inputs together, and nothing inside it
changes. Seen when modelling led_driver's COMP buffer (an LM10 follower on a 9 V battery whose
minus is the MT7833A's switch node, which jumps 0 -> 60 V every cycle): the simulated output had
to slew 60 V at 0.13 V/us after every edge (460 us), and with a finite gain the follower's error
grew with the node's height above ground.

Circuit: a node FG driven by a Fixed Voltage, 0 V, then stepped to 60 V. The op amp's V- on FG,
V+ = FG + 9 V (battery), + input = FG + 2 V (battery), a follower (output to - input).
Expected, the output relative to FG:
- Gain 1000, no GBW / slew: the output is A x (in+ - in-) from the supply midpoint (FG + 4.5 V):
  out - FG = (1000 x 2 + 4.5)/1001 = 2.0025 V, the same at FG = 0 and at FG = 60 V (before the fix:
  from ground, 2 x 1000/1001 = 1.998 V at FG = 0 but (62 x 1000)/1001 - 60 = 1.938 V at 60 V).
- LM10C-like (Gain 4e5, GBW 25 kHz, SlewRate 0.13 V/us): 2.000 V at 20 us and 200 us after the
  step (before the fix: the output still ramping, tens of volts below FG + 2 V).
- Input current, Ib 12 nA, + input fed through 1 Mohm, FG = 60 V: 12 nA through the 1 Mohm
  (before the fix: 12 nA + 62 V / 1 GOhm = 74 nA: the inputs leaked to ground through 1 GOhm;
  with Use Supply Pins they now have 1 TOhm, 62 pA).
Tolerance 2 mV. Split ±15 V supplies (supply midpoint at ground) are unchanged: test_opamp_gbw.
"""

from harness import run_test


def case(sim, props, times, rin=None):
    c = sim.cli
    c("circuit", "new", "--discard")
    c("settings", "set", "reactStep=100ns")
    c("comp", "add", "Fixed Voltage", "--label", "VF", "--at", "-300,0", "Voltage=60", "Out=false")
    c("comp", "add", "Battery", "--label", "BS", "--at", "-100,-120", "Voltage=9")
    c("comp", "add", "Battery", "--label", "BI", "--at", "-200,-60", "Voltage=2")
    c("comp", "add", "opAmp", "--label", "U", "--at", "0,0", "Power_Pins=true", *props)
    c("comp", "add", "Resistor", "--label", "RL", "--at", "100,60", "Resistance=10 MΩ")
    c("wire", "add", "VF.outnod", "BS.rPin")
    c("wire", "add", "VF.outnod", "BI.rPin")
    c("wire", "add", "VF.outnod", "U.powerNeg")
    c("wire", "add", "BS.lPin", "U.powerPos")
    if rin:
        c("comp", "add", "Resistor", "--label", "RI", "--at", "-100,-20", "Resistance=" + rin)
        c("wire", "add", "BI.lPin", "RI.lPin")
        c("wire", "add", "RI.rPin", "U.inputNinv")
    else:
        c("wire", "add", "BI.lPin", "U.inputNinv")
    c("wire", "add", "U.output", "U.inputInv")
    c("wire", "add", "U.output", "RL.lPin")
    c("wire", "add", "RL.rPin", "VF.outnod")
    rel = []
    c("sim", "run", "--for", "100us")
    rel.append(c("probe", "U.output")[0]["voltage"] - c("probe", "U.powerNeg")[0]["voltage"])
    c("comp", "set", "VF", "Out=true")
    t0 = 0
    for t in times:
        c("sim", "run", "--for", "%gus" % (t - t0))
        t0 = t
        rel.append(c("probe", "U.output")[0]["voltage"] - c("probe", "U.powerNeg")[0]["voltage"])
    fg = c("probe", "U.powerNeg")[0]["voltage"]
    if rin:
        rel.append(c("probe", "RI.lPin")[0]["voltage"] - c("probe", "RI.rPin")[0]["voltage"])
    c("sim", "stop")
    return rel, fg


def test(sim):
    rel, fg = case(sim, ["Gain=1000"], [20])
    sim.check("static, the step reached FG (V)", fg, 60.0, absolute=0.01)
    sim.check("static, Gain 1000, FG = 0: out - FG (V)", rel[0], (2*1000 + 4.5)/1001, absolute=2e-4)
    sim.check("static, Gain 1000, FG = 60 V: out - FG (V)", rel[1], (2*1000 + 4.5)/1001, absolute=2e-4)

    rel, fg = case(sim, ["Gain=400000", "GBW=25 kHz", "SlewRate=0.13"], [20, 200])
    sim.check("LM10-like, FG = 0: out - FG (V)", rel[0], 2.0, absolute=2e-3)
    sim.check("LM10-like, 20 us after the 60 V step: out - FG (V)", rel[1], 2.0, absolute=2e-3)
    sim.check("LM10-like, 200 us after the step: out - FG (V)", rel[2], 2.0, absolute=2e-3)

    rel, fg = case(sim, ["Gain=400000", "Ib=12 nA"], [200], rin="1 MΩ")
    sim.check("Ib 12 nA through 1 Mohm, FG = 60 V: input current (nA)", rel[-1]*1e3, 12.0, absolute=0.2)


run_test(test)
