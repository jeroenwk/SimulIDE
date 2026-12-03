# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

SimulIDE (v1.1.0-SR2) is a real-time electronic circuit simulator with microcontroller emulation (AVR/Arduino, PIC, 8051, 6502, Z80, scripted MCUs) and a basic code editor/debugger. It is a Qt5 C++11 desktop app. It aims for fast, simple models, not accurate circuit analysis.

## Build

Qt5 dependencies: Core, Gui, Xml, Widgets, Concurrent, Svg, Multimedia, SerialPort, plus qmake and `lrelease`.

```sh
cd build_XX
qmake        # build_XX/SimulIDE_Build.pro sets BUILD_DIR and includes ../SimulIDE.pro
make -j8
```

- Output goes to `build_XX/executables/SimulIDE_<version>/` (on macOS, `simulide.app` inside it). Objects and moc files go to `build_XX/build/`.
- Pre-build step: `lrelease` compiles `resources/translations/*.ts` to `.qm` files and moves them into `resources/qm`. Post-build step: copies `resources/data` and `resources/examples` next to the executable. The app reads component and MCU definitions from that copied `data/` folder at runtime, so you must rebuild (or recopy) after editing `resources/data`.
- **macOS (Apple Silicon)**: build with Apple clang against Homebrew `qt@5`, which is keg-only, so put it on PATH first: `export PATH=/opt/homebrew/opt/qt@5/bin:$PATH`. The binary is `build_XX/executables/SimulIDE_<ver>/simulide.app/Contents/MacOS/simulide`, and you can pass it a `.sim1` path to open a circuit.
- **AngelScript on arm64**: the bundled AngelScript (`src/angel`, v2.35.1, trimmed) has had native arm64 calling backported from 2.38:
  - `as_callfunc_arm64.cpp` and `as_callfunc_arm64_xcode.S` were added; the `.pro` adds the `.S` only on macOS arm64.
  - The Apple `__aarch64__` block in `as_config.h` was replaced.
  - The `baseOffset>>1` fix was applied in `as_callfunc.cpp`; without it, virtual methods crash.
  - The x86-only JIT (`src/angel/JIT`) is excluded on non-x86 via `SIMULIDE_NO_JIT`. Code that calls scripts must then use the plain call (`callFunction0`), not `executeJit0`, which jumps to the missing JIT code (`scriptcpu.cpp` guards both `SIMULIDE_W32` and `SIMULIDE_NO_JIT`).
  - Known limitation: upstream's ARM64 code can't take a POD struct larger than 16 bytes **by value**. Use references or ref types in script APIs.
- Source files are picked up by glob (`$$files(src/*.cpp, true)`), so new `.cpp`/`.h`/`.ui` files need no `.pro` edit, but **rerun `qmake`** so the Makefile picks them up (otherwise you get undefined-symbol link errors). Rerun it too after adding an `#include` to an existing file: the Makefile's header dependencies are computed by qmake, so a later change to that header would not rebuild the file, and a changed class layout then reads the wrong members (found 2026-11-30: `cli_measure.cpp` read a Resistor's new fields from the old layout). A **new subdirectory** must be added to `INCLUDEPATH` in `SimulIDE.pro`, because includes are written flat (`#include "resistor.h"`), without a path.
- **macOS bundle `Info.plist`** comes from `resources/macos/Info.plist` (`QMAKE_INFO_PLIST`; it declares the `.sim1` / `.simu` document types). The Makefile only writes it when the bundle has none, so after editing the template delete `simulide.app/Contents/Info.plist` and rerun `make`, then `lsregister -f` the app (`/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister`). Finder opens a document with a `QEvent::FileOpen` (handled in `main.cpp`), not through `argv`.
- Release flags include `-Ofast`, but qmake appends `-O2` after it and the last `-O` wins, so release builds are really `-O2`. Debug builds use `-O0 -D_GLIBCXX_ASSERTIONS`.
- **PGO** (`specs/pgo-build.md`): `tools/pgo_build.sh` builds an instrumented copy in `build_pgo_gen/`, trains it on `tools/sim_bench_circuits.txt`, writes `pgo/simulide.profdata` and rebuilds `build_XX` from scratch. A release build uses that profile (plus thin LTO) whenever the file exists, so later incremental `make`s keep it. Simulations get 7 to 15 % faster. Rerun the script after larger source changes. `tools/sim_bench.sh [--bin B] [--runs N]` measures simulation speed (wall time per circuit).

The repo has no linter or CI. Regression tests: `tests/regress/run.sh` runs `tests/regress/test_*.py`, one per bug, each against its own headless SimulIDE (harness and how to write one: `tests/regress/README.md`). A bug fix comes with a test that fails without it. The other automated test is `tests/cli/smoke.sh` (needs `python3`). It starts a headless instance and drives it through the CLI: it builds a circuit, measures it, and runs the Arduino serial and scripted SPI examples. Otherwise, verify a change by building and running the app, for example with circuits from `resources/examples`. The CLI is also the easiest way to check behaviour without clicking through the GUI (see below).

Circuits built while developing or checking a feature are saved in `tests/circuits/` (listed with what to expect in its README), so they can be opened in the GUI.

## Architecture

### Two layers: GUI component and simulation element
- `src/gui/circuitwidget/` holds the Qt graphics side: `Circuit` (the QGraphicsScene; it saves and loads circuits), `Component`/`CompBase` (the base for every placeable item, with properties), `Pin`, `Connector`, `Node`.
- `src/simulator/` holds the engine: `Simulator`, `eElement`, `eNode`, `ePin`, `CircMatrix` (the MNA matrix solver: one LU per group of connected nodes, no pivoting; the nodes are put in minimum-degree order and only the structurally nonzero entries, fill-in included, are factorized, which makes switching circuits several times faster than the original dense LU; `circuit info` shows the group sizes and factorization counts). The sparsity pattern comes from the node connections (`addConnection`, `addSingAdm`) made in `stamp()`, before `createMatrix()`: an element must not add a matrix entry between nodes it did not connect there. Basic electrical elements (`eResistor`, `eDiode`, etc.) live in `src/simulator/elements/`.
- A concrete component usually inherits from both layers, e.g. `class Resistor : public Comp2Pin, public eResistor`, and maps its GUI pins onto engine pins (`m_ePin[i] = m_pin[i]`).

### Simulation loop (`src/simulator/simulator.cpp`)
- This is an event-driven solver. On each GUI timer tick, `runCircuit()` runs in a worker thread (`QtConcurrent::run`) up to the next frame time (all times are in **picoseconds**, `uint64_t`).
- Elements hook in by overriding the `eElement` virtuals:
  - `initialize()`: reset state when the simulation starts.
  - `stamp()`: write admittances and currents into the matrix.
  - `runEvent()`: callback for an event scheduled with `Simulator::self()->addEvent(delay_ps, this)`.
  - `voltChanged()`: called when a connected node's voltage changes. Non-linear elements are iterated until they converge (limited by `maxNlSteps`).
- `solveCircuit()` re-solves the matrix only when nodes have changed, then processes the non-linear list and the voltage-changed list.
- Matrix conditioning: keep admittances within ~1e15 of each other. A floating `WaveGen` used 1e9 S between its pins; with only off diodes (~1e-9 S leakage) to the rest of the circuit, the pair's potential was lost in rounding and the diodes never converged (bridge rectifier on mains). It now uses 1 mΩ. Even at 1e3 S the pair can hang on ~1e-11 S near a zero crossing (all bridge diodes off): the LU then moves its common mode by ~10 mV per solve and the diodes (10 mV criterion) never settle. So `CircMatrix` flags a group whose factorization lost 8+ digits on a pivot (pivot < 1e-8 × its diagonal), and once a step has taken 50 non-linear passes (`setRefine`, from `Simulator::solveMatrix`) solves such groups with iterative refinement: the residual b − A·x computed exactly (fma + two-sum), solved with the same factors, added to x, up to 3 passes (`refine()`; `circuit info` counts them as "refined"). Normal steps pay nothing; `tests/regress/test_floating_pair_refine.py` (led_driver board_mains, frozen copy with its MT7833A in `floating_pair/data`).
- Non-linear iterations are limited per step (`maxNlSteps`, default 100000). A step that reaches the limit is taken unconverged and reported (`takeNlReports()`: time, iterations, elements still iterating; the EventLog writes it in red to Messages). The following steps get at most 1000 iterations until one converges, then the full budget again.
- GUI-rate visual updates go through `Updatable::updateStep()` (called from the main thread's `timerEvent`), not from simulation callbacks.
- Most core managers are singletons reached through `X::self()` (`Simulator`, `Circuit`, `CircuitWidget`, `ItemLibrary`, `EditorWindow`, `InfoWidget`, ...).

### Adding a native component
1. Create the class under the right `src/gui/circuitwidget/components/<category>/` folder.
2. Give it a static `construct(type, id)` and a static `libraryItem()` that returns a `LibraryItem(name, category, icon, type, construct)`.
3. Declare properties in the constructor with `addPropGroup({...})`, using the typed property templates in `properties/` (`DoubProp`, `IntProp`, `BoolProp`, `StrProp`, ...) that bind getter/setter member pointers.
4. Register it in `ItemLibrary::loadItems()` (`src/gui/circuitwidget/itemlibrary.cpp`), and add the `#include` there.
5. Wrap translatable strings with `#define tr(str) simulideTr("ClassName",str)`.

### Data-driven components (`resources/data/`)
- `ComponentSelector` loads every `resources/data/*.xml` (e.g. `avr.xml`, `pics.xml`, `ic74.xml`, `arduinos.xml`). Each `<item>` points to a `package` (pin layout/graphics) and a `data` file.
- **MCUs**: `McuCreator::createMcu()` (`src/microsim/mcucreator.cpp`) parses the MCU's data XML. The root `core` attribute selects the CPU (`AVR`, `Pic12`, `Pic14`, `Pic14e`, `8051`, `6502`, `Z80`, `Z80ULA`, `scripted`). The XML elements then instantiate generic peripheral modules (ports, timers, UART, SPI, TWI, ADC, EEPROM, interrupts...) from `src/microsim/` and their core-specific subclasses from `src/microsim/cores/<arch>/`. Register writes reach peripherals through `watchRegister` callbacks on the `McuDataSpace`.
- **Subcircuits** (`src/gui/circuitwidget/subcircuits/`): ICs, boards, shields and modules are defined as circuit files plus a package and need no C++. The subcircuit type (`Logic`, `Board`, `Shield`, `Module`) picks the subclass.
- **Scripted devices**: `src/angel/` is a vendored AngelScript engine (it is the reason for several `-Wno-*` flags; don't modify it). `src/microsim/cores/scripted/` exposes CPU, ports, peripherals and displays to scripts, which live in `resources/data/scripted/`.

### Working on circuits together with the user
When the user wants to build or try circuits together, follow **`docs/COLLABORATION.md`**. The user starts a session with `/collab`, a project skill in `.claude/skills/collab/` whose `start.sh` launches or reuses the GUI and prints the circuit state. In short:
- Launch, or reuse, the visible GUI.
- Drive it with `simulide cli`.
- Check every step with `capture circuit` plus reading the PNG.
- Leave the simulation running.
- Save to `samples/`.

### Command line interface (`src/cli/`, documented in `docs/CLI.md`)
- **Entry points:**
  - `simulide cli <cmd>` is a thin client (`cliclient.cpp`, no GUI). `main.cpp` dispatches to it when `argv[1]=="cli"`.
  - `simulide --headless [--socket N]` sets `QT_QPA_PLATFORM=offscreen` and never shows the window. It quits after 30 min without a CLI request (`--idle-exit TIME`, `--keep`; `CliServer::setIdleExit`).
  - The GUI also listens on the default `simulide-cli` socket.
- **Server** (`cliserver.cpp`):
  - A `QLocalServer` that speaks newline-delimited JSON. Requests are handled one at a time per connection, on the GUI thread.
  - In headless mode an app-wide event filter closes every `QDialog` as it is shown and returns its text as a reply `messages` note.
- **Commands:** registered with `CliApi::add(name, usage, help, handler)` in the `cli_*.cpp` files by area.
  - Handlers report errors with `throw CliError(...)`.
  - A long-running command calls `c.defer()` and later completes the returned `CliPending`, usually from `Cli::pollUntil`.
  - `CliRefs` (`clirefs.cpp`) resolves component, pin and wire references.
- **Threading:**
  - The simulation worker runs between GUI timer ticks. `CliApi::exec` calls `Simulator::holdWorker()` before every handler: the worker finishes its time step and stops (a solved step, not an iteration in progress; a step over 50 ms of wall time is still cut, `breakStep()`). The GUI timer does the same at each frame. After the handler, `resumeWorker()` runs the parts' `updateStep()` (where a released Push or a property change is applied) and lets the worker finish the frame's span.
  - Anything that touches the event queue or MCU state must run from an `Updatable::updateStep()`, which is called while the worker is idle. `cli_mcu.cpp` does this through `CliTicker::runIdle`.
  - UART bytes are injected by an `eElement` that schedules simulation events, one frame each (`UartFeeder`).
- **Lifetime:**
  - `Simulator::self()` changes on every `circuit new` or `circuit open`, so re-register Updatables with the current simulator, as `frameCounter()` and `ticker()` do.
  - Components are not QObjects. Check that they still exist through `Circuit::compList()`, not with `QPointer`.
- **Seeing the circuit:** `capture circuit` renders the scene to a PNG (it works headless and doesn't depend on the window's zoom). `capture window` grabs widgets. `select` and `view show` highlight parts in a shared GUI session. Read the resulting PNG to check visual state (LEDs, switches, scope screens).
- **Edits go through the GUI's undo bookkeeping** (`beginUndoStep`, `addCompChange`, `endUndoStep`, ...). That keeps them undoable from both the GUI and the CLI.

### Part states (`src/gui/circuitwidget/statusview.cpp`)
- A scripted core reports its state with `component.setStatus(text, ST_OFF|ST_ON|ST_WAIT|ST_FAULT)` (`ScriptCpu::setStatus`, simulation thread). It keeps the current state, the most severe one since the last frame, and a history of changes with their times, all behind a mutex.
- Once per frame, `ScriptCpu::updateStep()` copies the state to show to its component (`Component::setStatus`). A state more severe than the current one, seen during the frame, is held for 3 frames.
- `InstrumentView` (`settings set instruments`, toolbar) shows or hides instruments (`isInstrument`: scope, logic analyzer, voltmeter, frequency meter, probe) with `setVisible`, together with their leads (`Connector::leadPin()`, also used to draw leads in colour via `Pin::wireColor()` and `Theme::lead()`), lead tunnels (`Tunnel::leadPin()`), test gear (`isTestGear`: a signal source, i.e. generator, clock or noise, whose wire reaches a `Terminal`, through junctions only, with its own wires: the stimulus of a sub-circuit; supplies such as a rail on a supply terminal stay visible) and grounds/rails used only by leads or test gear. `Terminal` (`components/other/terminal.*`) is a sub-circuit's input or output as a book draws it: one pin, a small open circle and its `Text`, kept upright on the side away from the pin (`placeText`); it has no element. It re-applies after every edit (`Circuit::saveChanges`) and load, and `Node::paint` skips the dot of a junction with a hidden wire.
- `StatusView` (an Updatable, like `ChargeView`, toggled from the toolbar and with `settings set partStatus`) gives each top-level part that reports a `StatusBadge`. That is a child item of the part, with the part's transform cancelled so it draws upright in scene coordinates: the part's own state and those of the scripted cores inside a subcircuit, as pills above the part (or, when a wire runs there, above left / right of its centre line, beside it or below it: the first place no `ConnectorLine` crosses), plus the outline in the most severe colour. `comp get` / `comp list` give the pills' rect as `badge` while shown. The badges are removed when the simulation stops.
- Built-in parts (BJT, MOSFET, SCR, triac, diac, op amp, voltage regulator, diode, zener, LED, 555, relay, analog mux) report their operating state through a `StateLog` (`statelog.{h,cpp}`, the same event type and sequence as the scripted cores). The part calls `enableStates()` and lists `showStateProp()` (Show State) in its constructor. It asks for `Simulator::addToSettled(this)` in `voltChanged()` and calls `reportState()` in `stepSettled()`, which the simulator calls once the time step has converged, so the times are exact. A part that changes state in `runEvent()` (555, analog mux) reports there directly. Plan, rules (colours, hysteresis, model tolerances) and the remaining parts: `docs/PART_STATES.md`.
- CLI: `read` (`status`, or `state` for built-in parts) and `status <comp>` (history), in `cli_measure.cpp`.

### Live inspection (`src/gui/circuitwidget/inspector.*`, specs/live-inspect.md)
- ⌥ held over the canvas while the simulation runs: an eye pointer (application override cursor); over a part in `Inspector::supports()` (basic 2/3-pin parts) with its Inspect tab's Live inspection on, the pointer hides and a popup (a painted `QWidget` child of the viewport, mouse-transparent) shows `Inspector::readout()`: V across / between the usual pin pairs, I into the pins. Values are read in `updateStep()` only (worker idle, never held); mouse moves only hit-test. Inspect props (`Component::addInspectProps`, from `Circuit::createItem`; a hidden group shown as `InspectTab`, a Show / Mini scope grid) are saved only when not default. Mini scope: `InspectSampler` (an unlisted `eElement`) set as `Simulator::setInspectWatch` only while a scoped part is hovered (one null test per step otherwise), decimated to span/400 into a ring; auto span = last 40 frames, a fixed span is triggered on a rising edge. Popup painted with a theme-derived panel at `inspectOpacity` (default 90 %). ⌥⇧ forces the scope with a trace per shown value. While a popup is up, `InspectKeyFilter` (an app event filter) takes all ⌥ keys and Space before the canvas, fields and play / pause: Space freezes the scope, ⌥↑/↓ trigger level (clamped to the screen's scale, dashed line for 1 s), ⌥⌫ auto level, ⌥Tab one trace at a time (over a wire: the voltage reference), ⌥←/→ speed (`CircuitWidget::stepSpeed`). Wires: V relative to ground or a rail (`Inspector::refRail`, session-wide), I from `CurrentFlow::weights` (pin weights of the dots' split, sampled per step); `Rail` `Reference=true` = an input-mode pin that drives nothing (hollow arrow, label `ref`). CLI `inspect <comp|wire> [--ref gnd|<rail>] [--show [--scope]]`, `inspect --hide`.

### Saved key frames (`src/gui/circuitwidget/keyframes.*`, `keyframepane.*`, specs/sim-control.md §5.1)
- A saved key frame is a keyframe of the run (`SimHistory::saveBytes`) in `<circuit>.keyframes/<n>.kf1` (magic, JSON header, state bytes). `KeyFrames` opens one (`SimHistory::loadBytes`: a stopped simulation is started and paused first), plays a range (`setStopAt`), and refuses another circuit (`layoutSignature`); `KeyFramePane` is the Key frames tab or split. CLI `sim keyframe …`, `view keyframes`.
- Keyframe bytes must load in **another process**: no pointers (indices instead, e.g. `eNode` callbacks, the 6502's `m_EXEC`), no `QHash` iteration order (sorted by name), no uninitialized fields. `sim history check --fresh|--reopen` and `tests/regress/sweeps/history_fresh.py --xproc` find what breaks it.

### Circuit triggers (`src/gui/circuitwidget/triggers.*`, `src/cli/cli_trigger.cpp`, specs/triggers.html)
- `Triggers` belongs to the `Circuit` (`Circuit::triggers()`), saved as `<triggers>` at the end of the .sim1 (left out of a key frame's electrical hash). An edit is one undo step: a `compChange` with the component `__triggers__` holding the whole `<triggers>` XML (`Circuit::restoreState`).
- It is the simulator's `SimWatch`: `simStarted()` compiles the armed triggers into a flat list of checks (pin pointers, level, hysteresis, armed sides); `Simulator::runSettled()` calls `stepDone()` on the worker after each solved step (one bool test per step without triggers); a pause hit calls `trigStop()`, which ends the worker's run at that step; `updateStep()` (GUI, worker idle) takes the hits, writes Messages, pauses, disarms single triggers and recompiles after an edit. `restored()` (after a keyframe load) drops later hits and takes the armed sides from the values. `Simulator::setTrigQuiet(t)`: the replay of going back (SimSkip) tracks the signals up to t without firing.
- State triggers: `StateLog::setWatch()` (a static `StateWatch`, set only while a state trigger is armed) is told of every change by `StateLog::report` and `ScriptCpu::setStatus` (worker); the check queues it and evaluates it in `stepDone()`. A source's first report is its start state and does not fire. Blocks are a subcircuit's scripted cores (`StatusView::blockName`), as the badges.
- Key frame action: a key frame hit also ends the worker's run at that step (`trigStop`), `updateStep()` saves it (`KeyFrames::save( note, err, true )`: running or in a skip is fine) and the run goes on. "Before Δ": `SimSkip::startBack(Δ)`, save, then `SimSkip::start` forward to the trigger with `trigQuiet` = its time; the pending `stopAt` (run --for) is put back after.
- GUI: `TriggerPane` (`triggerpane.*`): the Triggers tab or split, as `KeyFramePane`; it follows the current circuit's `Triggers` (`follow()` from `CircuitWidget::clear()` and `showDescription()`). `TriggerEditor` (`triggereditor.*`) is the form (part, watch, when, action, mode, name), shown in `TriggerDialog` (opened with `open()`, not `exec()`, so CLI `view triggers --edit` returns) and, from step 4, in a part's properties.
- A part's properties get a Triggers tab before Keyboard (`TriggerTab`, `TriggerTab::wanted`: top-level parts with pins or states, not grounds or tunnels): its triggers, + / −, and a `TriggerEditor` that applies 600 ms after the last change (one undo step); + starts a draft, added once valid or by "Add this trigger". The scope gets `ScopeTriggerTab` instead (D21): its own `Trigger` / `TrigAuto` / `TrigLevel`, and a box that adds or removes its `sig="scope"` row; its setters call `Triggers::touch()`. Unlabelled pins of transistors, SCRs, triacs and diodes use their usual names (`knownName` in triggers.cpp).
- AND (step 5): a `Trigger` with `members` (each with its own id and settings, `event` on one). `compile()` makes a check per member with the AND's id (`key` = the member's id, for keyframes) and the AND's action and mode on the event; qualifiers (`qual`) are updated first in `stepDone()` (`qualNow()`: "is above L" until below L − h, a state's "is B"), then an event fires only when all its `quals` are true. `combine` / `split` / `setEvent` / `remove` of a member are one undo step each. The pane shows members as sub-rows (⚡ / ◦ column, a click makes the event), ⌘G combines, ⇧⌘G splits.
- Part edits (step 6): `Circuit::removeComp` (not during undo / redo / load) calls `Triggers::partRemoving()` before the part's wires go: its own triggers are removed and node triggers anchored on it move along `Triggers::netPins()` (wires and junction Nodes, not tunnels); the old XML goes into the same undo step (`addCompChange("__triggers__", …)`). `Circuit::copy` appends `Triggers::copyXml()`; `paste` maps uids through `m_pasteUids` (`Triggers::pasted()`), in the paste's undo step. A wire's context menu has "Trigger on this node…" (`TriggerPane::addNode`).
- Pin markers (`pinmarker.*`): the editor (shown) and the pane (hovered or selected rows) ring the watched pins on the canvas with a tag (`Triggers::pinTag`: "1", "+", "In−", "3 VDD"); an open pin list marks the entry under the pointer. A `PinMarker` is a top-level item (above wires) kept on its pin by a `PinMarkerAnchor` child of the pin; each deletes the other. Pin names of polarized and other unlabelled parts: `knownName` in triggers.cpp.
- Keyframes hold the checks' running state in a `TRIG` section after `STAT` (`SimWatch::ioState`), only when there are checks; loading reads it into `m_loaded` by trigger id and `restored()` applies it (others take their side from the value), so trigger edits never make a key frame refuse to load.

### Parts pane and locked parts (`partstable.*`, `partspane.*`, `src/cli/cli_parts.cpp`, specs/parts-pane.md)
- `PartsTable` is the model (no widgets): rows of top-level parts (type and category from the ComponentSelector tree, value from the value label's property, "other values" against a cached reference instance per type and model, built with `Circuit::createItem(…, map=false)` and deleted; never for Subcircuit / MCU), BOM sort, SI search, filters, grouped CSV / Markdown BOM, `setBom` (one undo step). `PartsPane` (the Parts tab) and CLI `parts …` share it.
- BOM fields are a `BOM` property group that `Circuit::createItem` adds after the part's own groups (`Component::addBomProps`). The lock is a hidden `Locked` StrProp ("true" or empty, so only written when locked); `Component::setLocked` makes the part and its labels accept no mouse buttons. `Circuit::lockParts` (one undo step), `selectParts` (the only way to select a locked part: the `selectionChanged` filter drops locked parts it did not select), `dropLockedSelection` / `noteLocked` for cut, delete, move, rotate, flip. `KeyboardController::readingOrder()` (Tab, Space, the Tab column) leaves locked parts out.

### Disabled parts (specs/part-disable.md)
- "Not fitted": a hidden `Disabled` StrProp in the `Lock` group ("true" or empty, written only when disabled); `Component::setDisabled` greys the part (`QGraphicsColorizeEffect` + opacity) and adds a `DisabledBadge` (a `StatusBadge` with its own type, so StatusView's per-frame badges never take it; re-placed on move / rotate / flip from `itemChange`). `StatusView::blocks` gives a disabled part no state pills.
- At each start `Simulator::createNodes` marks the pins of disabled top-level parts `Pin::setCut(true)` (all others false); a cut pin returns at once from `registerPinsW` / `registerEnode`, so it joins no node and does not pass the node on (for a subcircuit the package pins: the inside runs as a floating island). Its elements see unconnected pins, as a part with no wires.
- `Circuit::disableParts` (one undo step, switches a running simulation off), the part's context menu, CLI `disable` / `enable`. Test: `tests/regress/test_part_disable.py`.

### Scenarios (specs/scenarios.md)
- `Scenarios` (`scenarios.{h,cpp}`) belongs to the `Circuit` (`Circuit::scenarios()`), saved as `<scenarios>` after `<triggers>`; an edit is one undo step holding the whole block (`__scenarios__` compChange, restored in `Circuit::restoreState`, as the triggers). A scenario = name, description, a `<set comp prop value/>` per control property (`Scenarios::controlProps()`: Toggled State Position Out Running Value_Ohm Value_Volt Value_Amp, on top-level parts that have them) and the disabled uids.
- `apply()` collects the differences, switches a running simulation off, then sets them in one undo step (`setPropStr`, `setDisabled`); `differences()` / `matches()` give the active one. `ScenarioPane` (`scenariopane.*`, the Scenarios tab before Parts) refreshes its ● every 500 ms while visible; double-click applies, Space / Edit… opens the name + multiline description dialog (`Scenarios::edit`, one undo step), and each dialog gives the keyboard back to the pane (`refocus`); `follow()` from `CircuitWidget` on new / open. CLI `scenario …` (`cli_scenario.cpp`). Test: `tests/regress/test_scenarios.py`.

### Log levels in Messages (`src/main.cpp` message handler)
- Debug logs are `qDebug()` lines that start with a `[tag]` prefix (`[labels]`, `[ScopeTrig]`, ...). They always go to stderr, and to Messages only with Log: Verbose on (setting `logVerbose`, in the user settings).
- Other `qDebug()` lines (upstream's messages for the user) and `qInfo()` are information and always shown.
- `qWarning()` / `qCritical()` with a `[tag]` show as "Warning: ..." / "Error: ...". Untagged ones come from Qt itself and stay on stderr.
- So: tag every debug log, and use `qWarning`/`qCritical` (tagged) for what the user must see. `cli messages` reads the pane.

### Event log (`src/gui/circuitwidget/eventlog.cpp`)
- `EventLog` (an Updatable) runs once per frame:
  - It reads new part-state events (`ScriptCpu::statusHistory`, by sequence number) and joins changes within 1 µs into one line.
  - It samples capacitors whose `LogCharge` property is on, from 20 ms means with a 3 % hysteresis: charging, charged, discharging, discharged, over the rating. These times are approximate.
  - It only works while the matching toolbar display is on (`partsActive()`: Show Part States; `capsActive()`: Show Capacitor Charge). Switched on during a run, it catches up silently and logs from then on.
- Lines are written to Messages (`OutPanelText::appendPlain` with a colour and the part's uid; a click selects the part).
- A sequence of line signatures, which carry no numbers, that repeats 3 times is summarised with its period, up to 8 lines per cycle. Plateau lines ("charged", "steady") are left out of the signatures.
- Rate limit: 20 lines per part per wall-clock second.
- All events are kept for the CLI `log` command.
- Checkboxes above Messages and the settings `logParts` / `logCaps` control it.

### Fonts (`src/gui/appfonts.{h,cpp}`, `specs/inter-fonts.md`)
- The app bundles Inter (GUI, labels) and JetBrains Mono (pins, chips, editor, consoles): subsets made by `tools/fonts_subset.sh` into `resources/fonts/ttf` (Qt) and `resources/fonts/woff2` (embedded in SVG exports). Use `AppFonts::sans()` / `AppFonts::mono()`, never a family name in code.
- Pin label sizes passed to `Pin::setFontSize` are in the old Ubuntu Mono scale; `Pin` scales them by 5/6 (JetBrains Mono is wider).
- `CircuitExport` post-processes SVGs: Qt weights → CSS weights, family → fallback stack, `@font-face` for the bundled faces used. Text components keep the font saved in the `.sim1`; `Circuit::convertFontsToDefault()` (right-click menu, CLI `circuit fonts`) converts them.

### Other areas
- `src/gui/editorwidget/` contains the code editor plus compiler/debugger integrations in `debuggers/`.
- `src/gui/dataplotwidget/` contains the oscilloscope and logic-analyzer plots. `src/gui/serial/` contains the serial port and serial monitor.
- Translations live in `resources/translations/*.ts`.
