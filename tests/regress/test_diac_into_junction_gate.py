"""A diac firing into a triac's junction gate: the solver did not converge
(specs/part-ratings.md § 5.1; same class as create-circuit #497, the SCR).

Circuit: test_diac_into_junction_gate.sim1, a copy of Duncan fig. 43.4 (books/duncan): a 50 Hz
phase-control light dimmer, R1 + C1 charging to the diac D1 (BrkVolt 4 V, ResOn 500 ohm, HoldCurr
10 mA), which fires into the triac TR1's gate. With the triac's new junction gate (Gate = Junction)
it ran 13 times slower, with about 270 solver faults ("Not converging after 1001 iterations") at
every firing: the diac turned off inside the Newton iterations. Just after it turned on, the gate
diode was still linearized near 0.25 V (almost no conduction), the diac current of that iteration
was below its 10 mA holding current, so it turned off, its voltage rose past 4 V, it turned on...

Right result: the diac turns on within the iterations but off only on the step's converged
solution (as the SCR since #497): no solver fault in 100 ms with either gate, the triac fires each
half-cycle, the run about as fast as with the resistor gate.
"""

import os
import time
from harness import run_test

HERE = os.path.dirname(os.path.abspath(__file__))
CIRCUIT = os.path.join(HERE, "test_diac_into_junction_gate.sim1")


def run(sim, sets):
    sim.cli("circuit", "open", CIRCUIT, "--discard")
    for lab, kv in sets:
        sim.cli("comp", "set", lab, kv)
    sim.cli("sim", "speed", "1000000")
    peak = 0.0
    t0 = time.time()
    for _ in range(40):                       # 100 ms in 2.5 ms slices: the largest main current
        sim.cli("sim", "run", "--for", "2.5ms", timeout=120)
        peak = max(peak, abs(sim.cli("read", "TR1").get("i_main", 0)))
    wall = time.time() - t0
    faults = len(sim.cli("log", "--kind", "solver").get("events", []))
    sim.cli("sim", "stop")
    return wall, faults, peak


def test(sim):
    w_r, f_r, p_r = run(sim, [])
    sim.check("resistor gate: solver faults", f_r, 0, absolute=0)
    w_j, f_j, p_j = run(sim, [("TR1", "Gate=Junction")])
    sim.check("junction gate: solver faults", f_j, 0, absolute=0)
    sim.check("junction gate fires: peak main current (A; resistor gate %.2f A)" % p_r, p_j, p_r, tol=0.25)
    sim.check("junction gate: wall time (s; resistor gate %.2f s)" % w_r, w_j, 0, absolute=max(1.0, 3 * w_r))


run_test(test)
