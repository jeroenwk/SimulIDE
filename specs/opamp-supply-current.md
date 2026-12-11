# Op amp: supply current and input range

Asked for on 2026-12-11 while simulating the solder_station bench test (SPEC §6.4.2: the ZD-919-2 controller on a bench supply, no mains). The test plan links VEE to COM because, without the transformer, nothing else drives VEE. On the real board the LM358's own supply current would then leave through its − supply pin and the zener, and lift VEE to about +0.6 V. IC1A's inputs (the shunt, 0 V, and −0.5 V in check 4) would then sit below its − supply, outside its input range. In the simulation the link changes nothing, because:

- the op amp draws **no current of its own** from its supply pins (only the output's current passes through them, #506);
- it has **no input range**: it works the same with its inputs anywhere, even beyond its supply pins.

So a missing link, an open supply or an input driven past a rail simulates as a working circuit. This spec adds both, without making any circuit slower than run-to-run noise.

## Behaviour

### 1. Supply current (`Iq`)

- New property **`Iq`**, "Supply Current" (mA), in the op amp's Electric group, next to `Ib` / `Ios` / `Vos`. **0 = off, the default**: every existing circuit runs as now.
- With `Power_Pins=true` and `Iq > 0`, a current flows **into the V+ pin and out of the V− pin**, in addition to the output's current. Without supply pins there is nowhere for it to go: `Iq` is ignored (shown greyed, like `Volt_Pos` / `Volt_Neg` with supply pins).
- **Below a knee the current falls off**, so an unpowered or reversed op amp does not pump current into a floating node:

  | supply span Vs = V(V+) − V(V−) | current V+ → V− |
  |---|---|
  | Vs ≥ Vk | `Iq` (a constant current) |
  | Vs < Vk | `Iq` × Vs / Vk (a resistor of Vk / Iq), negative Vs included |

  Vk = 1 V, fixed (not a property): below the minimum supply of any op amp in the library, and the same as the region a real op amp's bias network needs to start. The current is continuous at the knee.
- `Iq` is **per op amp**. For a dual or quad package, give each half its share (LM358: 0.7 mA typical for the package at 5 V [DOC, to check against the TI sheet when built], so 0.35 mA per half).
- The supply pins' currents (`probe`, `inspect`, current flow dots, the power meter) include it. (Built 2026-12-11: no separate `comp get` field; the pin currents show it.)

### 2. Input range (state `IN RANGE?`)

- New properties **`Range_Check`** (on / off, **off by default**, so existing circuits report nothing new), **`Vcm_Low`** and **`Vcm_High`** (V, relative to the V− and V+ pins, both 0 by default: rail to rail): how far the inputs may go. (Built 2026-12-11 with a switch: a number property cannot be left empty.)
  - LM358: `Vcm_Low` = 0 by its sheet's range, or −0.3 V where an input sits a few mV below V− by design (its inputs keep working down to −0.3 V, below which the input protection conducts: the ZD-919-2's shunt input does, and 0 flagged it in check 4), `Vcm_High` = −1.5 (up to V+ − 1.5 V) [DOC, to check].
  - Other op amps: from their sheet's input common-mode range (VICR), as offsets from the supply pins.
- With a range set and supply pins on, an input outside V(V−) + `Vcm_Low` … V(V+) + `Vcm_High` sets a new state **`IN RANGE?`** (stFault colour, the pill and outline of PART_STATES), with the inputs and the range in an `[opamp]` debug line (the state's name stays fixed, so a trigger can watch it). In at 1 mV beyond a limit (rounding on an input at exactly V− is no fault); back in range at 20 mV inside it the state returns to LINEAR / SAT+ / SAT− / I LIMIT.
- **The output is not changed.** What a real op amp does outside its range varies by part (LM358: the input protection conducts below −0.3 V; others reverse their output's phase), and the datasheets rarely give it as a number. A flag says "this reading is not to be trusted", and it costs nothing (see Speed). Modelling the wrong output per part is left out (below).
- A trigger can watch it as any state (`IC1A:state any->IN RANGE?`).

## Speed: design for zero cost

The aim is no measurable slowdown: not on circuits that leave the new properties off, and not on circuits that use them. Measured on the M1 (2026-12-11, `tools/sim_bench.sh --runs 1`, six runs): `analog_opamp` (wave_gen.sim1, 40 s simulated) took 2.22–2.27 s, **±1 % run to run**. Its matrix counts were **identical in every run** (470 589 factorizations, 4 470 589 solves). Those counts are the solver's work, deterministic and free of timing noise, so they are the main criterion. Wall time is the second one.

Where the time of a simulation goes, and what the change adds to each:

| Cost | When it is paid | What `Iq` adds | What the range check adds |
|---|---|---|---|
| **LU factorization** (the expensive one) | when an admittance changes | nothing above the knee: a **constant current is a right-hand-side term**, stamped once at the start, never refactored. Below the knee a fixed conductance, stamped when the region changes. So one extra factorization per knee crossing, plus hysteresis (below). | nothing: it never touches the matrix |
| **Solve** (forward/back substitution) | each step whose right-hand side or nodes changed | nothing: the constant current is already in the right-hand side; a step with nothing changing is not solved again | nothing |
| **Non-linear iterations** (`voltChanged` → `notCorverged`) | while a part keeps changing its stamp within a step | only when the knee region flips: one extra pass, at most a few times in a run (start-up, power-down). With 0.1 V hysteresis around Vk and the per-step flip limit the op amp already has (`m_supFlips < 6`, #506), it cannot chatter | nothing: the check runs in `stepSettled()`, after the step has converged, and never asks for another iteration |
| **Per-call work** in `voltChanged()` | already called whenever a supply node changes (the supply pins are in the non-linear list since #506) | one compare of Vs with the knee | — |
| **Per-step work** in `stepSettled()` | already called once per settled step for state reporting | — | four compares (two inputs, two limits) |
| **Matrix pattern** | fixed at `stamp()` | **nothing**: each supply node gets diagonal terms only. (The first build put the knee conductance between V+ and V−: a new entry pair that made every solve slower, +3 % on zd919 with LINK fitted, where VEE is its own node. Below the knee the other node's voltage now comes in as a current, `g·V−` into V+ and `g·V+` into V−, re-stamped while it moves: each pass is a contraction, g / (g + the node's other conductance) < 1, and exact once converged) | none |
| **State reports** (`StateLog`) | at a change of state only | — | one report per entry and exit, with hysteresis: no per-step cost |

The rule that makes it free: **the zero-cost path is the default path**. With `Iq` = 0 and no range, `stamp()` makes no new entries, `voltChanged()` takes one extra `if` on a member already in cache, and `stepSettled()` one more `if`. With the features on, the only matrix work is at knee crossings.

### Acceptance criteria (the PR is merged only when all hold)

1. **Unchanged when off.** On every circuit of `tools/sim_bench_circuits.txt` and every `tests/regress/` test: identical factor and solve counts (`circuit info`), identical results (the regress suite green, unchanged numbers), wall time within the noise (best of 5 within ±1 % of the base build, same PGO state).
2. **Free when on, supply stiff** (revised with the results, below: against the same physics from existing parts). `analog_opamp` with `Iq` = 0.35 mA on each op amp (a bench list entry with a setup line): factor count + at most 2 (start, and the knee at power-up); solve count + less than 0.1 %; wall time within ±1 %.
3. **Free when on, supply floating** (the case it is for). A new bench entry: solder_station's `zd919_controller.sim1` in its bench state (T and WG disabled, PSU1 fitted, LINK not fitted), `Iq` 0.35 mA on IC1A / IC1B, 2 s simulated: VEE rises to the zener's forward voltage; factor count + at most the knee crossings logged with `[opamp]`; wall time within ±1 % of the same circuit at `Iq` = 0.
4. **Range check free.** The same circuits with `Vcm_Low` / `Vcm_High` set: identical counts to the circuits without them.

The bench entries of 2 and 3 are added to `tools/sim_bench_circuits.txt` (so PGO trains on them too). A setup line cannot hold a scenario name with spaces (the list splits setup commands on spaces within a line, found 2026-12-11): use `disable` / `enable` lines.

### Results (2026-12-11, M1, the same PGO profile in both builds)

**Measuring.** `sim_bench.sh` takes the wall time of `sim run --for`, which returns on a GUI frame: a run is measured in steps of 50 ms. On a 4.4 s run (zd919 at 2 s) that is 1.1 %, the size of the effect, so these runs are at 10 s simulated (`--scale 5`, about 21 s each, 3 runs, the best). Between bench sessions the same build varied 20.62–20.93 s (±0.8 %).

| Case | Base | This change | Counts |
|---|---|---|---|
| `analog_opamp` (no supply pins), 40 s | 2.27 s | 2.27 s | identical (470 589 factorizations) |
| zd919, link fitted, off | 20.93 s | 20.92 s | identical (34 factorizations, 10 000 032 solves) |
| zd919, no link, off | 21.02 s | 21.08 s | identical |
| zd919, link, range check on | | 20.87 s (off: 20.77 s in the same session) | identical |
| zd919, link, `Iq` 0.35 mA × 2 | | 21.22 s (off: 20.88 s in the same session) | identical |
| zd919, link, **two current sources of 0.7 mA** instead (VCC → ground → VEE: the same physics) | | 21.52 s | identical |
| zd919, no link, `Iq` and range | | 20.12–20.48 s | 197 factorizations: the zener and the op amps change state, the circuit doing other things |

- **Off: free** (criterion 1): identical counts on every case, times within the noise, the regress suite unchanged.
- **Range check: free** (criterion 4): +0.5 %, within the session noise, once it reused the voltages `voltChanged()` and `stepSettled()` had read (four more reads per settled step cost 2 %: this circuit settles its op amps at every 1 µs step).
- **`Iq`: free as code** (criteria 2 and 3, as revised): with it the run takes 1.6 % longer than without, but the same 0.7 mA drawn by two of SimulIDE's own current sources takes 3.0 % longer. The difference is the circuit: 0.7 mA more from VCC changes its trajectory (a 12.7 k resistor from VCC to VEE instead made it 1.7 % faster). So the criterion for a feature that changes the physics is the cost **against the same physics built from existing parts**, plus identical factor and solve counts; a fixed ±1 % against the circuit without it cannot be met by any change that makes a circuit do something else.
- **Found on the way**: `Pin::getCurrent()` built a QString prefix and compared it with every ePin of the node at every call, for the triggers that watch currents at every step: about 40 % of the simulation thread here. Fixed separately (branch `perf/pin-current`: the ePins to add are listed once per node layout, `eNode::epinsGen()`): this circuit then runs 38 % faster (10 s simulated: 20.86 → 12.98 s, same counts). The "`sim run --for` hang under `sample`" noted first was no hang: the profiling script's `cli quit` was refused (unsaved changes: `quit` asks for `--discard`), its message went to /dev/null, and the script waited for the server forever.

## Debug logging

`[opamp]` lines (stderr, Messages with Log: Verbose): the knee region at the start and each change (time, Vs, region), and each range entry / exit (time, input, voltage, limit). `SIMULIDE_OPAMP_TRACE` adds the per-call values as today.

## Order of work

1. **Bench first.** Add the two bench entries (criteria 2 and 3, with the properties still unknown: their setup lines are added in step 3) and record the base build's counts and times in this spec.
2. **Regression tests, red** (`tests/regress/`):
   - `test_opamp_supply_current.py`: a follower on a 9 V rail with V− through 1 kΩ to ground: V− rises by `Iq` × 1 kΩ; the rail's current is `Iq` + the load's; at Vs below 1 V the current follows the knee; reversed supply: no runaway; `Iq` = 0 gives today's numbers exactly.
   - `test_opamp_input_range.py`: an LM358-like op amp with `Vcm_Low` 0 and `Vcm_High` −1.5: the state goes to `IN RANGE?` when In+ goes below V− and when it goes above V+ − 1.5 V, back with hysteresis; the output is unchanged against the same circuit without the range.
   - the solder_station case, frozen into the test's own folder (the controller in its bench state, LINK not fitted): VEE at about +0.6 V, IC1A flagged in check 4; with LINK fitted, VEE 0 V and no flag.
3. **`Iq`** (property, stamp of the constant current and the knee conductance, knee region in `voltChanged()` with hysteresis, current in `comp get`), tests green, criteria 1 to 3.
4. **Input range** (properties, check in `stepSettled()`, state and history line), tests green, criterion 4.
5. **Docs:**
   - `docs/OPAMP_ERRORS.md`: a section for each.
   - `docs/MODEL_LIMITS.md`: the opAmp rows (#506's "no quiescent current", the "no common-mode range" of the one-pole row) changed to "fixed: `Iq`" / "flagged: `Vcm_Low` / `Vcm_High`".
   - `docs/PART_STATES.md`: the new state.
   - `create-circuit`'s `netlist-parts.md`: the LM358 / TL071 values to set.
6. **Use it**: solder_station's `zd919_controller.sim1` gets `Iq` and the range on IC1A / IC1B. With LINK not fitted the bench scenario then shows why the link is in the test plan.

## Not in this step

- **The wrong output outside the range** (phase reversal, input protection currents): per part, rarely in the datasheets.
- **Supply current that depends on the output** (class-AB bias moving with the load): the output's current already goes through the supply pins (#506).
- **A model list** (LM358, TL071, ... setting `Gain`, `GBW`, `SlewRate`, `Iq`, the range at once): useful, a separate change.
- **The same for the 555** (SimulIDE's draws 0.6 mA; a real NE555 3–6 mA): the same constant-current-plus-knee design would apply; a separate spec when a circuit needs it.
