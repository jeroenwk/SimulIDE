# Scenarios

Asked for on 2026-12-03, together with disabled parts (specs/part-disable.md): one circuit file is used for several bench situations, e.g. the led_driver board on mains, on the isolation box or on DC, and the refit stages R c and R d with their own supplies. Each needs a handful of switches set, sources turned on or off and parts disabled; doing that by hand each time is slow and easy to get wrong.

## What a scenario is

- A **name**, a **description** and the circuit's **control settings** at the moment it was saved:
  - on every top-level part that has them, the properties of its on-screen controls: `Toggled` (switch), `State` (DIP switch), `Position` (rotary switch), `Out` and `Running` (a source's on / off and run buttons), `Value_Ohm`, `Value_Volt`, `Value_Amp` (the value a dial sets);
  - the list of **disabled parts** (every other part is fitted).
- Part values (resistances, a source's amplitude) are not in it: a scenario switches between uses of one circuit, it does not change the circuit.

## Behaviour

- **Save current** captures every control setting and the disabled list as a new scenario, or replaces one of that name (an update keeps its description unless a new one is given).
- **Apply** sets every captured control and makes the disabled list exactly the scenario's, in **one undo step**. A running or paused simulation is switched off first (the wiring and the sources change). A part deleted since is skipped. Messages: "Scenario R d applied: SW_Rd, Switch-256, SW_37 changed".
- **Active**: the scenario the circuit matches now (every setting equal) is marked ● and bold in the pane; its tooltip lists what applying another one would change.
- Rename, describe, reorder and delete are one undo step each.
- **File**: a `<scenarios>` block at the end of the `.sim1` (after `<triggers>`): `<scenario name desc disabled="uid,uid">` with a `<set comp prop value/>` per setting. Undo keeps the whole block (`__scenarios__` change, as the triggers).

## GUI

A **Scenarios** tab in the bottom pane, before Parts: a row per scenario (●, name, the description's first line with the whole of it as tooltip, settings count); buttons **+ Save current**, **Apply**, **Edit…**, **Update**, **Delete**.

- **Double-click** or Enter applies a scenario (user, 2026-12-03).
- **Edit…** (Space, or the context menu) opens a dialog with the name and a **multiline description** (one undo step), the row's settings count, and every setting in a table (part, setting, the scenario's value, the value now when it differs): what applying changes is bold and listed first, as the row's hover lists it. **+ Save current** opens the same dialog for the new scenario (a name already used asks before replacing it).
- Backspace deletes after a question; the context menu adds move up / down.
- After each of its dialogs the pane takes the keyboard back. Before, the focus could land on the code editor (collapsed to 0 px in the main window), whose Cmd+S then crashed with no document open (2026-12-03): the editor now ignores save / save as / reload without a document, and Cmd+N / O / S are the editor's only while it has a document open, the circuit's otherwise (`CircuitWidget::fileKey`).

## CLI

`scenario list | save <name> [--desc TEXT] | apply <name> | show <name> | rename <name> <new> | desc <name> <text> | move <name> up|down | delete <name>` (docs/CLI.md).

## Not in this step

- A toolbar menu (the user chose the pane only).
- Choosing which settings a scenario holds, or adding other properties to one.
- Starting the simulation after applying.

## Test

`tests/regress/test_scenarios.py`: three scenarios on a switch and a disabled resistor (3.333 V, 5 V, 0 V), active marking, undo, rename / describe / delete, save and reopen.
