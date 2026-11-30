# Spec: resistor power rating and overheating

Status: **implemented** (2026-11-30, not committed). Asked by the user on 2026-11-30 for the
solder_station repair (a 0.33 Ω 3 W shunt that burnt): a watt rating on resistors, and state
changes when a circuit overheats one, with great care for speed since almost every circuit has
resistors. The user accepted a checkbox to switch the check on. Built on the Fuse's design
([fuse.md](fuse.md) § 6). Benchmark script: [`resistor-heat/res_bench.py`](resistor-heat/res_bench.py).
Tests: `tests/resistor/test_resistor_heat.py`.

## 1. What it does

- Every Resistor has a **Power** rating (W, default 0.25 W). On its own it changes nothing: it
  is a number on the part, shown by `read` as `power_rating`.
- **Overheat** (checkbox, off by default) switches on the heat model: the part follows its body
  heat from the power it dissipates, reports **OK / HOT / BURNT** (part states: badge, outline,
  Messages, triggers, `cli status`) and, at **BurnAt** × its rating, **burns open**.
- With Overheat off nothing of this runs: no callbacks, no events, no state log, no GUI frame
  update, no extra keyframe bytes. An unrated circuit simulates exactly as before.

## 2. Properties

| Group | Property | Unit | Default | Notes |
|---|---|---|---|---|
| Main | `Power` | W | 0.25 | the rating |
| Main | `Overheat` | bool | false | the heat model, states and burning |
| Heat | `Tau` | s | 0 = from the rating | thermal time constant; 0 = 20 s × √(P/1 W), at least 1 s [INFERRED]: 0.25 W 10 s, 3 W 35 s, 10 W 63 s |
| Heat | `BurnAt` | × rating | 4 | heat at which it burns open; 0 = never (warn only) |
| Heat | `Burnt` | bool | false | writable: `false` replaces it (also while running), `true` burns it by hand |
| Heat | `Show_State` | bool | true | the state badge |

`Resistance` keeps its value while the part is burnt open (it is what a replacement gets).

## 3. Heat model

One stage, in units of the rated temperature rise (θ = 1: the body as hot as its rating allows):

```
τ · dθ/dt = P / P_rated − θ          steady state: θ = P / P_rated
```

The power is constant between two simulator solves, so each interval is integrated exactly
from its mean power: θ ← u + (θ − u)·e^(−Δt/τ). One stage is enough here: a resistor has no
fusing element, and the question is "how many times its rating, averaged over its thermal time
constant", which this answers. A short pulse adds P·Δt / (P_rated·τ): a 1/4 W part with τ = 10 s
takes 6.25 × its rating for 2 s (the IEC 60115-1 short-time overload, which a resistor must
survive) to θ = 1.1, far from burning at 4.

## 4. States

| State | Level | When |
|---|---|---|
| `OK` | on (green) | θ < 1 (back from HOT below 0.9: no chatter) |
| `HOT` | wait (amber) | θ ≥ 1: dissipating above its rating on average over τ. Drawn amber, thicker as θ approaches BurnAt (with part states shown) |
| `BURNT` | fault (red) | θ ≥ BurnAt: it opens (admittance 0, one refactorization). Drawn red with a crack. Messages: `R3: burnt open, dissipating 15.8 W (rated 3 W)` |

A restart gives a new resistor, unless it was burnt by hand (`Burnt=true`, or saved burnt).
Right-click: **Burn resistor** / **Replace resistor**. `read` adds `heat` (θ), `state`, `burnt`
and `burnt_at` when Overheat is on.

## 5. Performance

Design (the Fuse's, § 6.2 there):
- with Overheat on, a callback on its two pins: once per converged solution that moved them,
  `voltChanged()` accumulates ∫(P/P_rated)dt (a few multiplications, no division, no `exp`);
- the exact update (one `exp`) only every τ/50, or at each change once it could be within 5 %
  of burning;
- a quiet circuit (nothing changes) costs nothing: one event per τ/50 at most after the last
  change, and the exact time of the next state change (HOT, OK, BURNT) from the closed form,
  one event;
- no resistance change while intact.

Measured: § 7.

## 6. Limits

- One thermal stage and a constant resistance (no temperature coefficient: a real resistor
  drifts as it heats, and carbon/film parts usually rise in value before they open).
- Burning is modelled as opening; real parts may also go low-ohmic, char, or drift.
- `Tau` from the rating is a rough rule [INFERRED]: enter the datasheet's thermal time constant
  when the timing matters. Ambient temperature, PCB copper and derating are ignored: θ = 1 is
  the rating at its rated ambient.

## 7. Results (2026-11-30) [SIMULATED]

### Tests (`tests/resistor/test_resistor_heat.py`, 27 checks, all pass)

| Check | Simulated | Expected (closed form) |
|---|---|---|
| 1 W in a 0.25 W part, τ 10 s: OK → HOT | between 2.867 and 2.887 s | τ·ln(4/3) = 2.877 s |
| heat after 30 s | 3.801 | 4·(1 − e⁻³) = 3.801 |
| cooling, 10 s with the source at 0 V (a quiet circuit) | 1.398, HOT → OK within ±10 ms of the closed-form time | θ₃₀·e⁻¹ |
| BurnAt 3: burnt at | 13.86 s, then no current; `Resistance` still reads 100 Ω | τ·ln(4/1) = 13.86 s |
| replace while running, burns again, restart gives a new part | as specified | |
| 50 Hz sine at 1 W rms, heat at 30 s | 3.801 | as DC |
| 1 W in a 2 W part | stays OK, heat 0.5 | |
| Overheat off at 100 W | never burns, no state; switched on during the run: burns | |
| an unrated resistor's line in a saved file | no heat attributes | |
| save / load of Power, Overheat, Tau, BurnAt | round trip | |

Also: `tests/fuse/test_fuse.py` 60/60 and `tests/cli/smoke.sh` 302/302 with this build. An existing
circuit (`books/aoe/fig1_106_lc_tank_bandpass.sim1`) opened and saved by the old and the new
binary gives byte-identical files.

### Performance (`resistor-heat/res_bench.py`, headless, speed unlimited)

Two runs, old binary (before the change) and new one, alternating; best of 3 per circuit. Change
against a wire in the same place (noise about ±3 %, more on `+big`):

| Circuit (span) | old: res | new: res (Overheat off) | new: res-heat (1 part on) | new: all-heat (every resistor on) |
|---|---|---|---|---|
| quiet, DC (100 s) | −2 / +2 % | +2 / +7 % (0.047 s, as old) | −2 / +2 % | +4 / +1 % |
| rect50, 6 nodes, 2 resistors (10 s) | +15 / +15 % | +16 / +15 % | +16 / +15 % | +31 / +31 % |
| sw100k, 7 nodes, 3 resistors (1 s) | +1 / −1 % | +1 / 0 % | +1 / 0 % | +19 / +19 % |
| rect50 + ladder, 36 nodes, 61 resistors (5 s) | −6 / −4 % | −2 / −2 % | −4 / −2 % | +68 / +63 % |
| sw100k + ladder, 37 nodes, 62 resistors (0.5 s) | 0 / −7 % | +7 / 0 % | +7 / 0 % | +30 / +21 % |

- **Overheat off costs nothing:** the new binary's absolute times match the old one's (rect50:
  0.746 / 0.748 s old, 0.748 / 0.745 s new).
- **One resistor with the check on costs nothing measurable**, in every circuit.
- **Each further resistor with the check on** costs one callback per solver step that moves its
  nodes: about 7 % in a 6-node circuit that changes at every step, about 1 % in a 36-node one.
  Taking the divisions out of the callback changed nothing measurable: the cost is the call, not
  its arithmetic. Hence the checkbox, off by default: switch it on for the parts whose power
  matters (shunts, power and gate resistors), not for every resistor of a circuit.
- A quiet circuit costs nothing in any case: no callbacks, one event per state change.

### First use

`solder_station/sim/zd919_controller.sim1`: R3 (0.33 Ω, 3 W, τ 35 s from the rating) burns open
1.2 s into a shorted heater and 50 s into a heater stuck cold (closed form 49.3 s plus the
start-up), and only turns HOT during a normal warm-up.
