# Spec: inductor saturation, and a Ratings check on every transistor

Status: **done**, merged into main 2026-12-03 (de54253), branch `feature/sat-fet-ratings`. Asked by the user on 2026-12-03:
"build coil saturation", and "the same ratings check for all transistor types as is done for the
BJT" ([part-ratings.md](part-ratings.md) § 3). The coil part comes from the led_driver repair,
where a saturating coil (T1, 392 µH) is one explanation for CS reaching the 1.4 V OCP level
(`led_driver/specs/SPEC.md`, the CS row of the scope plan); its saturation current is not
measured yet, so the circuit does not use it before that.

The rules of part-ratings.md § 1 apply to every step: **off costs nothing** (same results,
no callbacks, events or state log entries; a circuit opened and saved again is byte-identical:
new properties at their defaults are not written); **on costs little** (checks in code the part
already runs once per converged step); ratings from datasheets, a choice tagged [INFERRED];
**tests first**; a benchmark of each step (§ 8).

## 1. Steps

| Step | What | Test |
|---|---|---|
| 1 | Inductor saturation (`Isat`, `SatDrop`, `SatFloor`), state SATURATED | `test_inductor_saturation.py` |
| 2 | A shared ratings watcher (`PartRatings`); the BJT moved onto it, no change in its results | `test_bjt_ratings.py` unchanged |
| 3 | MOSFET Ratings: VDS, VGS, ID, IDM, Ptot; body diode with avalanche while on; a model list (§ 4.1) | `test_mosfet_ratings.py`, `test_mosfet_models.py` |
| 4 | JFET Ratings: VDS, VGS, IG, Ptot; gate breakdown from VGS while on | `test_jfet_ratings.py` |
| 5 | Phototransistor Ratings (VCEO, ICmax, Ptot) and its states | `test_phototransistor_ratings.py` |
| 6 | UJT / PUT Ratings (peak and average current, voltage, Ptot) and their states | `test_unijunction_ratings.py` |
| 7 | Docs (PART_STATES, CLI, MODEL_LIMITS), create-circuit `pins.md`, benchmarks | — |

## 2. Step 1: inductor saturation

### 2.1 Model

A datasheet gives the saturation current **Isat** as the DC current at which the inductance has
fallen by a stated fraction (10 %, 20 % or 30 %, by maker). The model's incremental inductance:

    L(i) = L0 · ( f + (1 - f) / (1 + (|i| / I1)^4) )

- `f` = `SatFloor` (default 10 %, [INFERRED]: a gapped ferrite drum core keeps a few to some
  tens of % of its inductance deep in saturation), the part of L left at large currents;
- `I1` follows from `Isat` and `SatDrop` (default 20 % [INFERRED], between the makers' 10 and
  30 %): L(Isat) = L0·(1 − d), so I1 = Isat / ((1 − f)/(1 − d − f) − 1)^(1/4);
- the exponent 4 is a fixed choice [INFERRED]: at Isat/2 L is 1.6 % down, at 2·Isat 74 % down
  (d 20 %, f 10 %), the knee of a ferrite core.

`SatDrop` must stay below `1 − SatFloor`; a value outside is clamped (and logged).

### 2.2 Integration (speed)

The companion model is unchanged (backward Euler, G = Δt/L, a Norton current holding the coil's
current). At each reactive step, once the new current is known, L(i) is evaluated; the admittance
is re-stamped **only when L(i) differs from the stamped L by more than 1 %**. Below about
Isat/2 that never happens, so a coil that does not saturate costs one comparison per reactive
step; a saturating coil re-stamps a few times per cycle on the way in and out. L is lagged by
one reactive step (the current of the step just solved): with the default 50 ns step and a
switching converter's di/dt this is far below the 1 % band.

`Isat` = 0 (the default) skips all of it: no extra arithmetic in `updtCurr`.

### 2.3 Properties, state, CLI

| Group | Property | Unit | Default | Saved |
|---|---|---|---|---|
| Saturation | `Isat` | A | 0 (none) | when ≠ 0 |
| Saturation | `SatDrop` | % | 20 | when ≠ 20 |
| Saturation | `SatFloor` | % | 10 | when ≠ 10 |

State (only with `Isat` > 0): **LINEAR** (on, green) / **SATURATED** (wait, amber) above Isat,
back to LINEAR below 0.95·Isat. `read` of an inductor adds `l_now` (H) and `isat` when set.
The transformer and the relay's coil are not affected.

## 3. Step 2: `PartRatings`

`src/gui/circuitwidget/components/active/partratings.h/.cpp`: the BJT's ratings arithmetic made
shareable, unchanged:
- `sample( t, i, p )`: what was held since the last sample goes into the 100 ms first-order
  low-pass of |I| and of the power (the diode's IF(AV) filter: no `exp()` per step);
- `iAvg( t )`, `pAvg( t )`: the averages at a later time, with nothing new (quiet circuit);
- `peak( t, i, limit )`: the PEAK latch, held 100 ms after the last current above the limit;
- `over( iAvg, iMax, pAvg, pMax, wasOver )`: with 0.95 hysteresis.

The BJT keeps its states and order (PEAK > OVER > BREAKDOWN > OVERVOLT > region); its test must
give the same 25 results.

## 4. Step 3: MOSFET

| Group | Property | Unit | Default | Notes |
|---|---|---|---|---|
| Electric | `Ratings` | bool | false | the check, and the body diode with avalanche |
| Ratings | `VDS` | V | 0 (not checked) | VDSS |
| Ratings | `VGS` | V | 20 | ±VGS; 20 V is the usual rating of power MOSFETs [INFERRED] |
| Ratings | `ID` | A | 0 | continuous drain current |
| Ratings | `IDM` | A | 0 (= 4 × ID) | pulsed drain current; 4 × ID is typical of sheets [INFERRED] |
| Ratings | `Ptot` | W | 0 | |

States: **PEAK** (|ID| > IDM, held 100 ms) > **OVER** (100 ms average of |ID| > ID, or of the
power > Ptot) > **AVALANCHE** (body-diode reverse current > 10 µA, back below 1 µA) >
**OVERVOLT** (VDS > VDSS, or |VGS| > VGS) > the region (OFF / ACTIVE / OHMIC).

**Body diode, while Ratings is on**: an internal diode source → drain (N channel; drain → source
for P), IS 0.1 nA, n 1.5, 10 mΩ [INFERRED: about 0.77 V at 40 mA and 0.9 V at 1 A, a power
MOSFET's body diode], breaking down at **1.2 × VDSS** when `VDS` is set [INFERRED as the BJT's VCEO: avalanche
lies some 10–30 % above the rating]. It conducts forward too: a real MOSFET has it, SimulIDE's
model never had (`components/MT7833A/README.md`: "the MOSFET's 550 V breakdown and its body
diode" left out). With Ratings off the part is as before.

`read`: `ratings`, `id_avg`, `p_avg`, `vds_max`, `i_body` (body diode current, source → drain).

### 4.1 Model list (asked by the user, 2026-12-03)

`resources/data/mosfets.model`, loaded as the BJT's and the JFET's (`eMosfet::getModels`, from
`CircuitView`): 14 N channel (2N7000, 2N7002, BS170, BSS138, AO3400, IRF510, IRF520N, IRF530N,
IRF540N, IRFZ44N, IRLZ44N, IRF3205, IRF740, IRF840) and 3 P channel (BS250, IRF9540N, IRF4905).
Each gives `RDSon` (the sheet's RDS(on) max at VGS 10 V, which is what SimulIDE's RDSon means),
`Threshold` (VGS(th) typical), `Cgs` = Ciss − Crss and `Cgd` = Crss (constant), P channel, and
the ratings VDS, VGS, ID, IDM, Ptot. Written from memory, then checked against the makers' sheets
on 2026-12-03 (electronics TODO `bjt-ratings-verify`; each line of the model files names its sheet).
Corrected: BS250 IDM 0.6 → 3 A and Ptot 0.83 → 0.7 W, AO3400 ID 5.7 → 5.8 A (5.7 is the AO3400A),
JFETs 2N5484/5/6 and 2N5460 Ptot 0.31 → 0.35 W, MMBF5103 25 V / 10 mA / 0.225 W → 40 V / 50 mA /
0.35 W. The channel values (RDSon, threshold, capacitances) were not part of the check.

- `Model` is the first property; a new part is **Custom** (RDSon 1 Ω, Threshold 3 V, as before),
  and Custom is not saved, so circuits from before the list save byte-identical.
- Editing RDSon, Threshold, Cgs, Cgd, P_Channel or Depletion turns a named model into Custom (as
  the BJT); the ratings stay.
- Ratings are not saved when they equal the named model's, or, for Custom, a new part's
  (VGS 20 V, the rest 0). The JFET and the UJT / PUT follow the same rule (their new part's model:
  2N3819, 2N2646, 2N6027), so a part made Custom from another model keeps its ratings on reopening.

Test: `test_mosfet_models.py` (23 checks).

## 5. Step 4: JFET

| Group | Property | Unit | Default | Notes |
|---|---|---|---|---|
| Main | `Ratings` | bool | false | |
| Ratings | `VDS` | V | model's (Custom 0) | VDS or VDG |
| Ratings | `VGS` | V | model's | reverse gate-source, VGS(off) direction: the gate's breakdown rating |
| Ratings | `IG` | A | model's (10 mA typical) | forward gate current |
| Ratings | `Ptot` | W | model's | |

With Ratings on and `BV` left at 0, the gate junctions break down at **1.2 × VGS** [INFERRED,
as the BJT]; a typed `BV` applies whatever the checkbox says. States: **OVER** (100 ms average of
the forward gate current > IG, or power > Ptot) > **BREAKDOWN** (gate reverse current > 10 µA) >
**OVERVOLT** (|VDS| > VDS, reverse VGS > VGS) > region. Model ratings go into
`resources/data/jfets.model` (source per row: sheet / recalled, as `bjts.model`).

`read`: `ratings`, `ig_avg`, `p_avg`, `vds_max`.

## 6. Step 5: phototransistor

`Ratings` (bool), group Ratings: `VCEO` (V), `ICmax` (A), `Ptot` (W), defaults from the model
table (BPW85: VCEO 70 V, IC 50 mA, Ptot 100 mW [DOC: Vishay BPW85 sheet, recalled]). States
(new for this part, as the BJT's, from its inner base): OFF / ACTIVE / SAT / BREAKDOWN, plus
PEAK (> 2 × ICmax) / OVER / OVERVOLT, **only while Ratings is on**: the part has no callback on its
transistor's nodes otherwise, and "off costs nothing" keeps it so. Its `BVceo` stays as it is (the model sets it to VCEO).

## 7. Step 6: UJT and PUT

`Ratings` (bool), group Ratings: `IAV` (A, average of the emitter / anode current), `IPK` (A,
peak), `VMAX` (V: interbase VB2B1 for the UJT, anode-cathode for the PUT), `Ptot` (W). Defaults
from the model (2N2646: IE 50 mA, IE(peak) 2 A, VB2B1 35 V, 300 mW; 2N6027: IT 150 mA, ITM 2 A,
VAK 40 V, 300 mW [DOC, recalled]). States (new): OFF / ON (conducting, emitter or anode current
above 1 mA, off below 0.5 mA), plus PEAK / OVER / OVERVOLT, only while Ratings is on (callbacks on
its pins and the update list then). Power: IE·(VE − VB1) plus, for the UJT, the interbase current
× VB2B1 (exact by KCL); the PUT's gate term (µA) is left out [INFERRED].

## 8. Results (2026-12-03)

**Tests.** New: `test_inductor_saturation.py` 18, `test_mosfet_ratings.py` 26, `test_mosfet_models.py`
23, `test_jfet_ratings.py` 19, `test_phototransistor_ratings.py` 14, `test_unijunction_ratings.py` 19
checks, all passing; `test_bjt_ratings.py` unchanged at 25 after the move onto `PartRatings`. Full
suite 199/199 and `tests/cli/smoke.sh` 302/302 (build before the model list); the 41 tests that use
a BJT, MOSFET, JFET, phototransistor, UJT or PUT again on the final build: all pass.

**Saving.** 57 circuits with these parts (books, led_driver, examples) opened and saved by the old
build (before part-ratings) and this one: 55 byte-identical apart from the build's `rev` stamp. The
other 2 (AoE fig 3.23, 3.43a) hold a JFET saved as `Model="2N5484"` with values from before
create-circuit #622, so it opens as Custom; re-saved, it now keeps the 2N5484's `Ptot` 0.31 W
(otherwise it would reopen with the default 2N3819's 0.35 W).

**Speed** (`tools/sim_bench.sh --list specs/saturation-and-fet-ratings/bench.txt`, best of 3–5, wall s):

| Circuit | Old build | Off | On |
|---|---|---|---|
| LC tank (AoE 1.106), 2 s | 16.48 | 16.62 | `Isat` 1 kA (never reached): 17.23 |
| led_driver board_mains_reference, 100 ms | 2.67–2.72 | 2.78 | T1 `Isat` 3 A (not reached) 2.78; 1 A and 0.3 A (SATURATED every cycle) 2.68–2.78; M1 Ratings + VDS 500 V 2.97 |
| MOSFET power switch (AoE 3.3), 5 s | 0.17 | 0.17 | 0.18 |
| JFET Colpitts (AoE 7.38b), 20 ms | 1.97 | 2.03 | 2.08 |
| UJT oscillator (Scherz 4.108), 5 s | 6.18–7.28 | 6.83–7.83 | 6.78–7.38 |
| Phototransistor CE (Scherz 5.24b), 5 s | 0.19 | 0.18 | 0.18 |

Saturation costs nothing measurable, even saturating every switching cycle (the 1 % band keeps
re-stamps to a few per cycle). The UJT circuit scatters ±10 % from run to run in both builds. With
everything off the reference board is 2–4 % slower than the old build: the files changed here are
compiled without a matching PGO profile (`specs/pgo-build.md`). Checked 2026-12-03 after
`tools/pgo_build.sh` on the merge (two interleaved rounds of 3 runs, everything off): the new build is
now as fast or faster than the old one (board_ref 2.63–2.67 against 2.68–2.73 s, LC tank 15.2 against
16.4–16.8 s, JFET Colpitts 1.92 against 2.03 s), so the gap was the missing profile. The MOSFET Ratings check with its body diode costs about 7 % on the reference board
(one more nonlinear element on the switch node).
