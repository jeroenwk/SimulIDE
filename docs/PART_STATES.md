# Part states for active components: implementation note

Status (2026-11-04): all five steps done. These are the shared mechanism; the thyristors (SCR, triac, diac); the op amp and voltage regulator; the diode, zener and LED; and the 555, relay and analog mux. The BJT and MOSFET are moved onto the mechanism. Since 2026-11-30 a Resistor with its Overheat check on reports OK / HOT / BURNT ([specs/resistor-heat.md](../specs/resistor-heat.md)); its state log exists only while the check is on.

## What a part state is

With **Show Part States** on (toolbar, or `settings set partStatus true`), a part that reports its state shows it two ways:
- a badge above the part;
- its outline in the state's colour.

Messages logs every change with its simulated time when Log part states is on. `simulide cli status <comp>` lists them, and `read <comp>` gives the current one as `state`.

Scripted datasheet parts report through `component.setStatus()` in their AngelScript cores. Built-in parts report their **operating state**, worked out from their own voltages and currents.

Colours follow one rule across parts:

| Level | Colour | Used for |
|---|---|---|
| off | grey | not conducting: cut-off, pinched off, blocking |
| on | green | the normal working state of an amplifying or regulating part: linear, active, regulating |
| wait | amber, filled | fully on, like a closed switch: saturated BJT, ohmic FET, conducting thyristor; and a part at a limit (op amp at a rail, regulator in dropout) |
| fault | red, filled | outside its ratings: diode in reverse breakdown, LED over its maximum current |

## How it works (step 1, done)

The pieces, in the order a state passes through them:

- **`StateLog`** (`src/gui/circuitwidget/statelog.{h,cpp}`) holds one source of states:
  - the current state, plus every change with its simulated time (up to 1000);
  - a global sequence number, so changes from different parts sort in order;
  - a mutex, since states are written in the simulation thread and read in the GUI thread.

  `shown()` gives the state to draw this frame. A more severe state that came and went within one frame is held on screen for 3 frames. Scripted cores (`ScriptCpu`) use the same event type and sequence counter, so EventLog, StatusView and the CLI treat both kinds alike.

- **`Component`** gives a part the log. A part that reports states:
  1. calls `enableStates( show )` in its constructor;
  2. lists `showStateProp()` among its properties. This is the **Show State** property; with it off, the part has no badge, no Messages lines and no `status`;
  3. calls `clearStates()` in `initialize()`;
  4. calls `reportState( text, level )` from the simulation thread. Only changes are recorded.

- **Settled steps** (`Simulator::addToSettled`, `eElement::stepSettled`). Inside a time step a non-linear part's `voltChanged()` runs once per iteration, and the values in between are not final. Taking a state there would log states the step never had. Taking it once per frame instead, as the first version did, misses anything faster than a frame, so states only made sense with the simulation slowed down. Now:
  - a part calls `Simulator::self()->addToSettled( this )` from `voltChanged()`; this is cheap, and only the first call in a step counts;
  - once the step has converged, the simulator calls `stepSettled()` on each part that asked, with that step's settled voltages;
  - only parts whose voltages moved pay anything;
  - a generation counter forgets the requests on stop and reset without touching elements that may already be deleted.

  The times are therefore exact, at full speed. Messages marks these lines as exact (`approx` false in `log`).

- **Hysteresis**: each part keeps its last state and only changes it once a boundary is passed by a margin, so the state does not flicker on a boundary.

Example (Duncan Fig. 49.5, 100 mV in, full speed) [SIMULATED]:

| Time | State |
|---|---|
| 40 µs | SAT |
| 320 µs | ACTIVE |
| 730 µs | OFF |
| 920 µs | ACTIVE |
| … | every 1 ms |

## Parts

| Part | States | Basis | Status |
|---|---|---|---|
| BJT | OFF / ACTIVE / SAT / BREAKDOWN (+ PEAK / OVER / OVERVOLT) | OFF: VBE < 0.45 V (on above 0.5 V). SAT: VCE < 0.2 V (back to active above 0.3 V). BREAKDOWN (fault): C-E avalanche current past `BVceo`, or E-B reverse current past `BVebo`, above 10 µA, back below 1 µA (only with one of them set). PNP reversed. With the Ratings check on also PEAK, OVER, OVERVOLT (fault; `docs/BJT_MODELS.md` § Ratings) | done |
| MOSFET (incl. depletion) | OFF / ACTIVE / OHMIC (+ PEAK / OVER / AVALANCHE / OVERVOLT) | Vov = VGS − Vth of the model. OFF: Vov < 0. OHMIC: VDS < Vov (0.05 V hysteresis). P channel reversed. With the Ratings check on (`specs/saturation-and-fet-ratings.md` § 4): PEAK (\|ID\| > IDM, held 100 ms), OVER (100 ms average of \|ID\| > ID or power > Ptot, 5 % hysteresis), AVALANCHE (body diode reverse current > 10 µA, off below 1 µA), OVERVOLT (VDS > VDSS or \|VGS\| > VGS) | done |
| JFET | OFF / ACTIVE / OHMIC (+ OVER / BREAKDOWN / OVERVOLT) | Vov = VGS − Vto (pinch-off). OFF: Vov < 0. OHMIC: \|VDS\| < Vov (0.05 V hysteresis). P channel reversed. With the Ratings check on (§ 5 of the same spec): OVER (100 ms average of the forward gate current > IG or power > Ptot), BREAKDOWN (reverse gate current > 10 µA), OVERVOLT (\|VDS\| > VDS, reverse gate voltage on either junction > VGS) | done |
| Current Source IC | OFF / REG / LOW V / OVER V, REVERSE V, OVER I, OVER P, R PIN V | REG: V_R within 1 % of Vsense (out at 2 %); LOW V: short of it (compliance); OFF: no current, no headroom or R open; faults from the model's absolute maximum ratings (docs/CURRENT_SOURCE_IC.md) | done |
| SCR | OFF / ON | triggered (`m_state`) **and** anode current > 10 % of the holding current. With gate current present, `m_state` stays set while the series diode blocks the reverse half; that is not conduction | done (step 2) |
| Triac | OFF / ON (+ SURGE / GATE OVER / OVER / OVERVOLT) | same, with \|current\|: OFF at each zero crossing. With the Ratings check on also SURGE, GATE OVER, OVER, OVERVOLT (fault; `specs/part-ratings.md` § 5.2) | done (step 2) |
| Diac | OFF / ON | `m_state`: on above the breakover voltage (within the iterations), off below the holding current (on the step's converged solution, since 2026-12-03) | done (step 2) |
| Op amp | LINEAR / SAT+ / SAT− / I LIMIT | the output the gain asks for, gain × (V+ − V−), against the rails (supply pins or V+ / V−), 10 mV hysteresis; I LIMIT (amber): the output at its `I_Max` current limit. Open loop (comparator): always SAT+ or SAT−. IN RANGE? (red, `Range_Check` on): an input outside `Vcm_Low` … `Vcm_High` from the supply pins; it stands until the inputs are 20 mV back inside ([OPAMP_ERRORS.md](OPAMP_ERRORS.md)) | done (step 3) |
| Voltage regulator | REGULATING / DROPOUT / MIN LOAD / OFF | the model's own test: headroom input − (ref + set voltage) < 0.7 V = dropout, input < 0.7 V = off; with `Min_Load` > 0, MIN LOAD while the load takes less than the operating current (the pass is off, the output above its setting); 50 mV hysteresis | done (step 3) |
| Diode | OFF / ON (amber) / BREAKDOWN (red) / OVER (red) / SURGE (red) | junction current at the solved voltage (the linear companion; without the junction capacitance's current): conducting above 10 µA + 10 Is, back below 1 µA + 2 Is (a factor 10: currents near a zero crossing ring; the Is terms: a reverse-biased junction leaks its saturation current, 3 µA on the ES1J fitted to led_driver's D3A, which read BREAKDOWN); its sign gives forward or reverse. Ratings as in a datasheet (2026-11-20, `tests/regress/test_diode_ratings.py`): OVER when \|I\| through a 100 ms first-order low-pass is above Max Current, IF(AV), back below 0.95×; SURGE when a solved step is above Surge Current, IFSM (default 30 A for a diode, none for a zener; the 1N4007 and ES1J models carry 1 A / 30 A), held 100 ms after the last one. The yellow / orange flash follows the same: yellow above IF(AV), orange on SURGE or above 2× IF(AV). Before, the current at each frame was compared with Max Current: led_driver board_mains' bridge flashed on its 1.9 A peaks while it averaged 27 mA. Flags only: the diode is not damaged. A voltage threshold was tried first, but the forward voltage at small currents depends on the model (Is, n): a zener at 1.4 mA never reached 0.8 × its forward voltage | done (step 4), Show State **off** by default |
| Zener | OFF / FORWARD (amber) / REGULATING (green) / OVER | as the diode; for a zener, reverse conduction is the working state | done (step 4), Show State on |
| LED (Led, LedSmd, LedStrip: `LedBase`) | OFF / ON (green, lit) / OVER (red) / PEAK (red) | current above 10 µA (back below 5 µA). Ratings as in a datasheet (2026-11-20, `tests/regress/test_led_ratings.py`), as the diode's: OVER when the current through a 100 ms first-order low-pass is above Max Current, IF (the continuous rating, a heating limit), back below 0.95×; PEAK when a solved step is above Peak Current, IFP (the pulse rating; 0 = none, the default), held 100 ms after the last one. A LED strip has both per LED (`LedImax`, `LedIpeak`), multiplied by its strings. The red symbol lines follow OVER and PEAK, the crash drawing an average above 2× IF. Before, OVER compared the current at that moment with Max Current: led_driver board_mains' LED strip (5 strings of 12, 312 mA average, 550 mA peaks at 100 Hz from the PFC driver) read OVER on every mains crest while each LED averaged 62 mA. Flags only: the LED is not damaged | done (step 4), Show State **off** by default |
| 555 | HIGH (green) / LOW (grey, discharging) / RESET (amber, reset pin < 0.7 V) | its flip-flop, reported in `runEvent()` when the output changes (10 ns after the comparators): an exact event time, no settled hook needed | done (step 5) |
| Relay | ENERGISED (green) / RELEASED (grey) | the coil: above IOn until below IOff. Whether that closes or opens the contacts depends on Normally Closed | done (step 5) |
| Analog mux | CH n (green) / DISABLED (grey) | address and enable, reported in `runEvent()` at the switch-over | done (step 5); only CH 0 checked, because its pins are outside the component's pin list, so the CLI can't wire them (an old limitation) |
| Varistor | IDLE (grey) / CLAMPING (amber) / OVER (red) | its current: CLAMPING from 1 mA (the varistor voltage) until below 0.5 mA; OVER above `MaxCurrent` (8/20 µs peak rating, 1200 A default) until below 90 % of it. Reported in `stepSettled()`, requested on every `voltChanged()` so a slow ramp is seen too | done (2026-11-19), Show State on; `tests/regress/test_varistor_powerlaw.py` |
| Inductor | LINEAR (green) / SATURATED (amber) | only with `Isat` set: SATURATED above Isat, LINEAR below 0.95 × Isat (`specs/saturation-and-fet-ratings.md` § 2) | done |
| Phototransistor | OFF / ACTIVE / SAT / BREAKDOWN (+ PEAK / OVER / OVERVOLT) | only with its Ratings check on (it needs callbacks on its nodes then): as the BJT, from the inner base; ratings VCEO, ICmax, Ptot (§ 6) | done |
| UJT, PUT | OFF / ON (+ PEAK / OVER / OVERVOLT) | only with the Ratings check on: ON above 1 mA into the emitter / anode (off below 0.5 mA); PEAK above IPK, OVER (average current > IAV or power > Ptot), OVERVOLT (UJT VB2B1, PUT \|VAK\| > VMAX) (§ 7) | done |

Checked on 2026-11-04 [SIMULATED], 50 Hz AC through a resistor, gate driven from 5 V through 100 Ω:
- **SCR:** ON 0.2–10 ms and 20.2–30 ms, OFF in the negative half-cycles.
- **Triac:** ON in both halves, OFF at each zero crossing.
- **Diac** on 40 V peak through 1 kΩ: ON at 30 V (2.8 ms), OFF when its current falls below 10 mA (8.8 ms).
- **Op amp** follower (rails 0 / 5 V), 2.5 ± 3 V sine at 50 Hz: SAT+ 3.2–7 ms and SAT− from 13.2 ms. The calculated crossings are 3.13, 6.87 and 13.13 ms; the WaveGen steps in 0.2 ms. LINEAR at 2.5 ± 1.5 V.
- **Zener** 5.6 V through 1 kΩ, triangle −2..12 V: REGULATING above 5.4 ms (input 5.5 V), OFF from 14.8 ms, FORWARD from 18.8 ms (input −0.6 V), every 20 ms.
- **LED**: 5 V through 150 Ω (20 mA) gives ON; through 47 Ω (≈ 60 mA, Max Current 30 mA) gives OVER.
- **Bridge diodes** (led_driver `stage_0b_bridge.sim1`, cold lamp): each conducts in its own half-cycle. Until 2026-11-20: OVER from 0.63 to 7.9 ms during the inrush, about 5 A against the 1N4007 model's 1 A Max Current. That is the average rating; the real part takes a 30 A surge. Since Max Current is compared with the 100 ms average and the peak with Surge Current (30 A), the inrush no longer reads OVER: over the first 100 ms (2026-11-20, the circuit with F1) the bridge peaks at 2.5 A and averages 0.13–0.15 A, no OVER, no SURGE. One 10 µs ON blip at a zero crossing is real: that circuit's winding and probe capacitances make the current ring there.
- **555** (`samples/555_astable_led_fader.sim1`, 100 µF via 33 kΩ): HIGH from 10 ns, LOW at 6.92 s, HIGH 8.95 s, LOW 14.23 s.
- **Relay** (100 Ω coil, 10 Hz 0/5 V square): ENERGISED 0.5 ms after each rising edge (coil current through 20 mA), RELEASED 1.6 ms after each falling edge (below 10 mA).
- **5 V regulator** on a 0–10 V triangle into 1 kΩ: OFF to 0.8 ms (input 0.75 V), DROPOUT to 5.8 ms (5.75 V), REGULATING until the input falls below 5.7 V (14.4 ms), OFF below 0.7 V (19.4 ms).

## Things to keep in mind

- **Clutter.** A circuit with many diodes would get a badge on every one. That is why Show State is per part, with the default chosen per type: on for transistors, thyristors, op amps and regulators; off for diodes and LEDs.
- **A state is only as good as the solved values.** Before adding a state, check how the model decides it has converged:
  - **MOSFET**: a fixed 5 µA. This was 1 % of the 0.43 mA in Duncan's FET amplifier and put steps into the output. It is now relative, 1e-4 of the current, never looser than 5 µA.
  - **Voltage regulator**: stops at a 1 mA change of its "current". This looks loose but is not: the model drives the output through 1 µΩ (1e6 S), so its current is the voltage error × 1e6, and 1 mA means 1 nV. No change needed. Read what a tolerance is applied to before changing it.
  - **Op amp**: uses 5e-6 V on its input and output. Fine for the states.
- **Thyristor models report "triggered", not "conducting".** See the SCR row. The badge shows conduction.
- **Subcircuits**: only top-level parts get badges. A transistor inside a subcircuit (a datasheet part's internals) shows nothing; the part's scripted cores report for it.
- **Saved circuits**: Show State is saved with each part (`Show_State`). Circuits from before this change load with the type's default.
