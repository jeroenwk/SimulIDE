# Live inspection (⌥ over a part or a wire)

Status: phase 1, the mini scope, trigger level, single-trace cycling and speed keys implemented
(2026-12-03), merged into main (2ec0d13). Wires with a voltage reference (ground or a rail) and
reference rails implemented on `feature/wire-inspect` (2026-12-03).

## Behaviour

- Only while the simulation runs (or is paused: the values are then frozen but valid).
- Hold **⌥ Option** (Alt) with the pointer over the canvas: the pointer becomes an **eye** (20 px,
  black and white: white almond with a black outline and a black iris).
- Over a part that allows live inspection (and has *Live inspection* on): the pointer is hidden
  and a **popup** stands in its place (its corner at the pointer, flipped near the edges) with the
  part's values, refreshed every frame (20 Hz). Over other parts or empty canvas: the eye.
- Releasing ⌥, pressing a mouse button, leaving the canvas, a modal dialog or stopping the
  simulation ends it.

## Popup content (phase 1)

- 2 terminals: `V` across the part (pin 1 − pin 2, or `V A→K`, `V +→−` with the usual pin names)
  and `I` through it (into pin 1).
- 3 terminals: the usual voltage pairs (BJT `B→E`, `C→E`; FETs `G→S`, `D→S`; SCR / PUT `A→K`, `G→K`;
  triac `MT2→MT1`, `G→MT1`; UJT `E→B1`, `B2→B1`; otherwise all three pairs) and the current into
  each pin.
- Values from `Pin::getVoltage()` / `Pin::getCurrent()` (the model's true terminal current when it
  publishes one, otherwise rebuilt from the stamps), so they match `probe` and `read`.
- Later: temperature, state, power, ratings — added to `Inspector::rows()`.

## Wires

- Over a wire (any segment, not a bus) the popup is titled *Wire* and shows two rows:
  - `V →GND` (or `V →VCC`): the wire's voltage relative to the **voltage reference**, ground or a rail,
    named by its label (its uid when it has none). **⌥Tab / ⌥⇧Tab** steps the reference through
    ground, then each rail of the circuit sorted by label, and back to ground. The reference is kept
    for the session, for every wire (not per wire); a deleted rail falls back to ground.
  - `I →` or `I ↓`: the current through the wire, positive to the right on a horizontal segment and
    down on a vertical one (the segment under the pointer). It is the current the current-flow dots
    show (`CurrentFlow::weights`: the same split of each net into wires, as a weighted sum of the
    net's pin currents, so the mini scope samples it every step). A wire that closes a loop of wires
    shows 0, as the dots do.
- No Inspect tab: the mini scope (both traces) with **⌥⇧**, as for parts. Moving to a segment with
  another direction or to another wire starts the scope over.
- Parts are not affected: their voltages are already between their own pins.

## Reference rails

A rail can be a **reference** (property *Reference only (drives nothing)*, `Reference=true`): it
drives nothing and only names the voltage of the wire it is hooked to, so wires can be read
relative to any node (⌥Tab), not only to the fixed supplies. Its pin is a high-impedance input
(1 GΩ to ground, as other inputs), its arrow is hollow and its value label reads `ref`.

Hooking a normal rail to a wire is **not** the same: a rail is a voltage source, it would force
the wire to its voltage (a 0 V rail ties the wire to ground) and fight whatever drives it.

## Mini scope

- **⌥⇧** (Shift added): the mini scope is shown even where the Inspect tab leaves it off, with a
  trace for each value the tab shows (*Show voltage*, *Show current*). Shift can be pressed or
  released while hovering; the popup follows at the next frame.
- Turned on per value in the Inspect tab (*Mini scope* column next to *Show*): a 200 × 64 px screen
  under the rows with the part's **main** voltage (yellow) and current (cyan), each scaled to its
  own range, with a legend line per trace (min … max, or the value when flat) and the span in the
  screen's top right corner, drawn over the traces (user, 2026-12-03).
- Frequency, under the timebase: from the trigger's rising edges (the first scoped trace through
  the trigger level, 10 % hysteresis, the crossing interpolated between samples), the mean period
  over the samples kept (2 × span when triggered, the window in auto); "— Hz" with fewer than two
  edges. The scoped rows' names take the trace colours.
- Trigger level: automatic (the trace's middle) until set with ⌥↑ / ⌥↓ (below); then shown as
  `T 1.20 V` under the frequency (`T≈` when automatic), kept per part and value for the session
  (`uid:channel`). It stays within the screen's vertical scale (the trace's min … max plus the
  screen's inner margin): a level outside the signal simply gives no trigger and "— Hz" (user,
  2026-12-03). A dashed line marks it on the screen only while it is being changed, gone 1 s
  after the last change.
- Main channel: 2 terminals: V across, I through. 3 terminals: BJT / phototransistor `C→E`, `I C`;
  FETs `D→S`, `I D`; SCR / PUT `A→K`, `I A`; triac `MT2→MT1`, `I MT2`; UJT `E→B1`, `I E`; others the
  first two pins.
- Span (`inspectSpan`): empty / auto = a rolling view of the last 40 frames (2 s of wall time, so
  the simulated time it covers follows the speed); a time (`20ms`) = a window of that length
  triggered on a rising edge through the middle of the first scoped trace (⌁ after the span when
  locked, free-running otherwise).
- Sampling: `InspectSampler`, an `eElement` outside the circuit (no keyframe state), set as the
  simulator's `inspectWatch` only while a part with a mini scope is hovered: after each solved
  step (`Simulator::runSettled`) it keeps at most one sample per span/400 in a 4096-sample ring;
  `Inspector::updateStep()` also samples once in a frame without a sample (a quiet circuit has no
  steps; not otherwise: the frame's end time is later than the last solve, which gave jitter) and copies
  the ring for the popup while the worker is idle. Time going back (restart, going back) clears it.
- Without a hovered scoped part the simulator pays one null-pointer test per step.

## Keys while a popup is up

An application event filter (`InspectKeyFilter`) takes every ⌥ key (without ⌘ / Ctrl) and Space
first while a popup is shown, so none of them reaches the canvas, a focused field or the
simulation's play / pause (`Inspector::keyPress`):

| Key | Action |
|---|---|
| Space | freeze / resume the mini scope (❚❚ paused in its corner); the rows keep updating, the simulation keeps running. A new part or the popup closing resumes |
| ⌥↑ / ⌥↓ | trigger level ±2 % of the trace's range (⌥⇧: 10 %) |
| ⌥⌫ / ⌥⌦ | trigger level back to automatic |
| ⌥Tab / ⌥⇧Tab | over a part: one shown value at a time in the scope (all rows the Inspect tab shows, `n/N` in the top left corner); after the last, back to the configured traces. Over a wire: the next / previous voltage reference (ground, then the rails) |
| ⌥→ / ⌥← | simulation speed, the next preset up / down (as → / ← while running, specs/sim-control.md §3.2) |

## Look

- The popup is painted (`InspectPopup`): a panel colour derived from the theme's canvas (lighter
  and bluish on dark canvases, darker on light ones), a border in the theme's line colour, a small
  shadow, the scope screen in the theme's screen colour.
- Background opacity: setting `Circuit/inspectOpacity`, 10..100 %, default **90 %**; Settings ›
  Circuit colours (*Inspect popup opacity*), CLI `settings set inspectOpacity N`. Text and traces
  stay opaque.

## Configuration: the Inspect tab

Parts in `Inspector::supports()` (basic parts with 2 or 3 pins: resistors and variable
resistors, varistor, capacitors, inductor, crystal, diodes, zener, LED, diac, photodiode, lamp,
fuse, BJT, MOSFET, JFET, phototransistor, SCR, triac, UJT, PUT) get an **Inspect** property group
(a hidden property group shown as its own tab, `InspectTab`, before BOM; `comp get` lists it): *Live inspection*, then a
grid Voltage / Current × *Show* / *Mini scope*, and *Scope span*. Show defaults on, Mini scope off;
each is saved only when it differs from its default (`inspectOn="false"`, `inspectVScope="true"`,
`inspectSpan="20ms"` …), so existing circuits don't change. Each change in the tab is one undo step.

## Performance

- Without ⌥: one keyboard-modifier query per frame (`Inspector::updateStep`). No work in the
  simulation thread at all.
- Hovering: 2–3 pin reads per frame on the GUI thread while the worker is idle (in
  `updateStep`, never by holding the worker); the label is repainted only when its text changes.
  Mouse moves only hit-test and move the popup.

## Code

`src/gui/circuitwidget/inspector.{h,cpp}` (Updatable singleton: cursor through an application
override cursor, popup = painted `QWidget` child of the view's viewport, transparent to the
mouse; `InspectKeyFilter` on the application);
`Component::addInspectProps()`; hooks in `CircuitView::mouseMoveEvent` / `leaveEvent`,
`Circuit::keyPress/ReleaseEvent` (Alt), `CircuitWidget::powerCircOn/Off`, `Simulator::setInspectWatch`.
CLI `inspect <comp|wire> [--ref gnd|<rail>] [--show [--scope]]`, `inspect --hide` (the popup on a part
or a wire without ⌥, for captures and shared sessions), `inspect --ref gnd|<rail>` (the reference of
wires), setting `inspectOpacity`. Wires: `Inspector::wireChannels` (`InspectChannel::w`, the pin
weights from `CurrentFlow::weights`); reference rails: `Rail::setReference`.
