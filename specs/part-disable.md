# Disabled parts ("not fitted")

Asked for on 2026-12-03 while simulating the led_driver repair (plan stage R d): the bench refits a board block by block, so each stage runs with some parts out (IC1 at R c and R d; C7 and R16 at R c), while the board simulation keeps every part connected. Deleting a part and its wires to simulate a stage, then drawing them again, is slow and error-prone.

## Behaviour

- A part can be **disabled**: it stays drawn and wired, like a footprint on a PCB with the part removed.
- **Look:** the part, its pins and labels are drawn grey (colorize effect, 55 % opacity) with a **DISABLED** pill in the style of the state badges, shown whether the simulation runs or not. Wires keep their normal look.
- **Simulation:** from the next start, the part's pins are **cut from their wires**: each pin joins no node, so the part's own pins float and the rest of the circuit sees an empty footprint (nothing between the wires that met at its pins). This is what an unwired part already does in SimulIDE, so every part type handles it. A subcircuit is cut at its package pins; its inside runs as a floating island and shows no state pills.
- **Edits:** the part's context menu ("Disable (not fitted)" / "Enable (fitted)", on the selection when the part is selected), CLI `disable` / `enable`. One undo step; a running or paused simulation is switched off, since the wiring changes.
- **File:** saved as `Disabled="true"` on the part (absent when fitted). `comp get` / `comp list` show `disabled: true`.

## Not in this step

- A Parts pane column or filter for disabled parts.
- A key shortcut.
- Leaving a disabled part out of the matrix and the event queue entirely (now its elements still run, on unconnected pins: a disabled subcircuit's scripts keep running on their island).

## Test

`tests/regress/test_part_disable.py`: a divider with a disabled parallel resistor (3.333 V → 5 V and back, undo, save / reopen) and a disabled 74HC04 whose output no longer drives its load.
