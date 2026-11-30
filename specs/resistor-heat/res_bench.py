"""Cost of the resistor heat model (specs/resistor-heat.md § 5), on the fuse benchmark circuits
(specs/fuse/fuse_bench*.py). In the place where a fuse would go:
  wire      no part (reference)
  res       Resistor 0.1 Ohm, Overheat off (the default)
  res-heat  the same with Overheat on (Power 100 W: heated, never HOT)
  all-heat  res-heat, and every other resistor of the circuit with Overheat on too (worst case:
            the +big circuits have 61 resistors, all calling back)

Usage (a headless SimulIDE on socket "fusebench", or SIMULIDE_SOCKET):
  python3 res_bench.py "quiet:100s,rect50:20s,sw100k:2s,rect50+big:10s,sw100k+big:1s" wire,res,res-heat,all-heat
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "fuse"))
import fuse_bench as fb
sim = fb.sim
fb.N = 3

def series(a, b, kind):
    if kind == "wire":
        fb.w(a, b); return
    r = fb.add("Resistor", Resistance="0.1")
    fb.w(a, r + ".lPin"); fb.w(r + ".rPin", b)
fb.series = series

_build = fb.build
def build(case, kind, tick=False):
    big = case.endswith("+big")
    _build(case.replace("+big", ""), kind, tick)
    if big:   # 30 more nodes in the same solver group: a ladder on the source side
        labels = [c["label"] for c in sim.cli("comp", "list", "--type", "Diode")]
        prev = labels[0] + ".lPin"
        g = fb.add("Ground")
        for i in range(30):
            r = fb.add("Resistor", Resistance="10k"); rc = fb.add("Resistor", Resistance="100k")
            fb.w(prev, r + ".lPin"); fb.w(r + ".rPin", rc + ".lPin"); fb.w(rc + ".rPin", g + ".Gnd")
            prev = r + ".rPin"
    if kind in ("res-heat", "all-heat"):
        rs = [c["label"] for c in sim.cli("comp", "list", "--type", "Resistor")]
        for r in rs:
            if kind == "all-heat" or sim.cli("comp", "get", r)["properties"][0]["value"] == "100 mΩ":
                sim.cli("comp", "set", r, "Overheat=true", "Power=100")
fb.build = build

CASES = [(k, s) for k, s in (a.split(":") for a in sys.argv[1].split(","))]
KINDS = sys.argv[2].split(",")
for case, span in CASES:
    t = {k: [] for k in KINDS}
    for rep in range(int(os.environ.get("REPS", "2"))):
        for k in (KINDS if rep == 0 else KINDS[::-1]):
            t[k].append(fb.bench(case, k, span)[0])
    base = min(t["wire"])
    print("%-12s %-6s " % (case, span) + "  ".join("%s %.3fs (%+.0f%%)" % (k, min(v), 100*(min(v)/base-1)) for k, v in t.items()), flush=True)
