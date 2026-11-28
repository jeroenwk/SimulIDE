"""Terminal part (create-circuit: a sub-circuit's inputs and outputs drawn as in a book).

A Terminal is one pin and a small open circle with its name (Text) beside it; it is only a
drawing. The name stays upright and on the side away from the pin at every rotation, and
survives save and load. A signal source (generator, clock) wired to a Terminal, even through a
junction, is test gear: InstrumentView hides it and its wire with the instruments, while a
part between two terminals (the circuit itself) and a supply on a supply terminal stay.
"""

import os
import tempfile

from harness import run_test


def label_rect(sim, lab):
    g = sim.cli("comp", "get", lab)
    return [l["rect"] for l in g["labels"] if l["kind"] == "value"][0], g


def test(sim):
    sim.cli("circuit", "new", "--discard")
    for lab, at, rot, text in (("T1", "0,0", "0", "+Vout"), ("T2", "96,0", "180", "INPUT"),
                               ("T3", "0,96", "90", "COM"), ("T4", "96,96", "270", "-Vout")):
        sim.cli("comp", "add", "Terminal", "--label", lab, "--at", at, "--rot", rot, "Text=" + text)
    for lab, cx, cy, below in (("T1", 0, 0, False), ("T2", 96, 0, False), ("T3", 0, 96, False), ("T4", 96, 96, True)):
        (x, y, w, h), g = label_rect(sim, lab)
        sim.check("%s name upright: wider than tall (1)" % lab, 1 if w > h else 0, 1, absolute=0.5,
                  note=str([x, y, w, h]))
        sim.check("%s name centred over the circle (px)" % lab, x + w / 2, cx, absolute=3)
        side = (y >= cy + 3) if below else (y + h <= cy - 3)
        sim.check("%s name %s the circle (1)" % (lab, "below" if below else "above"), 1 if side else 0, 1,
                  absolute=0.5, note=str([x, y, w, h]))
    pin = sim.cli("comp", "get", "T2")["pins"][0]
    sim.check("T2 (rot 180) pin to the left of the circle (px)", pin["pos"][0], 88, absolute=0.5)

    # A circuit between IN and OUT, a generator on IN through a junction, the return to ground
    sim.cli("circuit", "new", "--discard")
    sim.cli("comp", "add", "Terminal", "--label", "TIN", "--at", "0,0", "Text=IN")
    sim.cli("comp", "add", "Resistor", "--label", "R1", "--at", "48,0")
    sim.cli("comp", "add", "Terminal", "--label", "TOUT", "--at", "112,0", "--rot", "180", "Text=OUT")
    sim.cli("comp", "add", "Capacitor", "--label", "C1", "--at", "112,48", "--rot", "90")
    sim.cli("comp", "add", "Ground", "--label", "G1", "--at", "112,96")
    sim.cli("comp", "add", "WaveGen", "--label", "SIG", "--at", "-64,48")
    sim.cli("wire", "add", "TIN.Pin0", "R1.lPin")
    sim.cli("wire", "add", "R1.rPin", "TOUT.Pin0")
    sim.cli("wire", "add", "C1.rPin", "G1.Gnd")
    sim.cli("wire", "add", "C1.lPin", "TOUT.Pin0")
    sim.cli("wire", "add", "SIG.outnod", "TIN.Pin0")
    sim.cli("comp", "add", "Terminal", "--label", "TV", "--at", "48,-64", "--rot", "270", "Text=+15V")
    sim.cli("comp", "add", "Rail", "--label", "VCC", "--at", "48,-112", "Voltage=15")
    sim.cli("wire", "add", "VCC.outnod", "TV.Pin0")
    hidden = lambda lab: 1 if sim.cli("comp", "get", lab).get("hidden") else 0
    sim.cli("settings", "set", "instruments", "false")
    try:
        sim.check("instruments hidden: generator on a terminal hidden (1)", hidden("SIG"), 1, absolute=0.5)
        for lab in ("R1", "C1", "G1", "TIN", "TOUT", "VCC", "TV"):
            sim.check("instruments hidden: %s (the circuit, a supply) stays (0)" % lab, hidden(lab), 0, absolute=0.5)
    finally:
        sim.cli("settings", "set", "instruments", "true")
    sim.check("instruments shown: generator shown (0)", hidden("SIG"), 0, absolute=0.5)

    # Save and load keep the name and its place
    path = os.path.join(tempfile.mkdtemp(), "terminal.sim1")
    sim.cli("circuit", "save", path)
    before, _ = label_rect(sim, "TOUT")
    sim.cli("circuit", "open", path, "--discard")
    after, g = label_rect(sim, "TOUT")
    text = [p["value"] for p in g["properties"] if p["name"] == "Text"][0]
    sim.check("loaded: Text kept (1)", 1 if text == "OUT" else 0, 1, absolute=0.5, note=text)
    sim.check("loaded: name at the same place (px)", abs(after[0] - before[0]) + abs(after[1] - before[1]), 0,
              absolute=1)


if __name__ == "__main__":
    run_test(test)
