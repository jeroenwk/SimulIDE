#!/usr/bin/env python3
"""Resistor power rating and overheating (specs/resistor-heat.md), against its own headless
SimulIDE (tests/regress/harness.py). Expected values from the closed form of the heat model,
tau dθ/dt = P/Prated - θ. Results are [SIMULATED].

    python3 tests/resistor/test_resistor_heat.py              # every section
    python3 tests/resistor/test_resistor_heat.py hot burn     # some sections
"""
import math
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "regress"))
from harness import run_test  # noqa: E402

SECTIONS = sys.argv[1:]
TAU = 10.0


def want(name):
    return not SECTIONS or name in SECTIONS


def flag(sim, name, cond):
    sim.check(name, 1 if cond else 0, 1, absolute=0)


def build(sim, volts=10.0, ohms=100.0, sine=False, **res):
    """Battery (or a 50 Hz sine of the same rms) across R1."""
    c = sim.cli
    c("circuit", "new", "--discard")
    c("sim", "speed", "1000000")
    if sine:
        c("comp", "add", "WaveGen", "--label", "B1", "--at", "0,0", "Always_On=true", "Wave_Type=Sine",
          "Freq=50Hz", "Semi_Ampli=%g" % (volts * math.sqrt(2)))
        top = "B1.outnod"
    else:
        c("comp", "add", "Battery", "--label", "B1", "--at", "0,0", "Voltage=%g" % volts)
        top = "B1.rPin"
    c("comp", "add", "Resistor", "--label", "R1", "--at", "96,0", "--rot", "90", "Resistance=%g" % ohms,
      *["%s=%s" % kv for kv in res.items()])
    c("comp", "add", "Ground", "--label", "G", "--at", "0,96")
    c("wire", "add", top, "R1.lPin")
    c("wire", "add", "R1.rPin", "G.Gnd")
    if not sine:
        c("wire", "add", "B1.lPin", "G.Gnd")


def u_of(sim):
    """P / rating at the start (the battery has an internal resistance)."""
    st = sim.read("R1")
    return abs(st["power"]) / st["power_rating"]


def t_cross(u, level, th0=0.0):
    return TAU * math.log((th0 - u) / (level - u))


def default(sim):
    build(sim)
    sim.run("10ms")
    st = sim.read("R1")
    flag(sim, "unrated by default: power_rating 0.25 W, no heat", st.get("power_rating") == 0.25 and "heat" not in st)
    sim.check("R1 power 1 W", st["power"], 1.0, tol=0.002)


def hot(sim):
    build(sim, Power="0.25", Overheat="true", Tau="10", BurnAt="0")
    sim.run("1ms")
    u = u_of(sim)
    th = t_cross(u, 1)
    sim.run("%.6fs" % (th - 0.01 - 0.001))
    flag(sim, "OK just before %.4f s" % th, sim.read("R1")["state"] == "OK")
    sim.run("20ms")
    flag(sim, "HOT just after %.4f s" % th, sim.read("R1")["state"] == "HOT")
    sim.run("%.6fs" % (30 - th - 0.01))
    sim.check("heat at 30 s (x rating)", sim.read("R1")["heat"], u * (1 - math.exp(-30 / TAU)), tol=0.001)
    sim.cli("comp", "set", "B1", "Voltage=0")          # Cooling, a quiet circuit
    h30 = sim.read("R1")["heat"]
    sim.run("10s")
    st = sim.read("R1")
    sim.check("heat 10 s after switching off", st["heat"], h30 * math.exp(-1), tol=0.002)
    flag(sim, "still HOT above 0.9", st["state"] == "HOT")
    t_ok = TAU * math.log(st["heat"] / 0.9)              # Back to OK below 0.9, exactly, in a quiet circuit
    sim.run("%.6fs" % (t_ok - 0.01))
    flag(sim, "HOT just before cooling to 0.9", sim.read("R1")["state"] == "HOT")
    sim.run("20ms")
    flag(sim, "OK just after cooling to 0.9", sim.read("R1")["state"] == "OK")


def burn(sim):
    build(sim, Power="0.25", Overheat="true", Tau="10", BurnAt="3")
    sim.run("1ms")
    u = u_of(sim)
    tb = t_cross(u, 3)
    sim.run("%.6fs" % (tb + 0.5))
    st = sim.read("R1")
    flag(sim, "burnt", st["burnt"] and st["state"] == "BURNT")
    sim.check("burnt at (s)", st.get("burnt_at"), tb, tol=0.0005)
    sim.check("no current once burnt", abs(st.get("current", 0)), 0, absolute=1e-9)
    got = {p["name"]: p["value"] for p in sim.cli("comp", "get", "R1")["properties"]}
    flag(sim, "Resistance still reads 100 Ω while burnt (%s)" % got.get("Resistance"), got.get("Resistance") == "100 Ω")
    sim.cli("comp", "set", "R1", "Burnt=false")          # Replaced while running
    sim.run("10ms")
    st = sim.read("R1")
    sim.check("current after replacing", abs(st["current"]), 0.1, tol=0.002)
    flag(sim, "OK after replacing", st["state"] == "OK" and not st["burnt"])
    sim.run("%.6fs" % (tb + 0.5))
    flag(sim, "burns again", sim.read("R1")["burnt"])
    sim.cli("sim", "stop")                               # Restart: a new resistor
    sim.run("10ms")
    st = sim.read("R1")
    flag(sim, "restart gives a new resistor", not st["burnt"] and abs(st["current"]) > 0.09)


def ac(sim):
    build(sim, sine=True, Power="0.25", Overheat="true", Tau="10", BurnAt="0")
    sim.run("30s")
    sim.check("50 Hz sine, 1 W rms: heat at 30 s", sim.read("R1")["heat"], 4 * (1 - math.exp(-3)), tol=0.005)


def below(sim):
    build(sim, Power="2", Overheat="true", Tau="10")       # 1 W in a 2 W resistor
    sim.run("100s")
    st = sim.read("R1")
    flag(sim, "1 W in a 2 W resistor stays OK", st["state"] == "OK")
    sim.check("its heat settles at 0.5", st["heat"], 0.5, tol=0.002)


def off(sim):
    build(sim, ohms=1, Power="0.25", BurnAt="2")            # 100 W, check off
    sim.run("60s")
    st = sim.read("R1")
    flag(sim, "Overheat off: never burns, no state", "heat" not in st and abs(st["current"]) > 5)
    sim.cli("comp", "set", "R1", "Overheat=true")          # Switched on during a run
    sim.run("60s")
    flag(sim, "switched on while running: burns", sim.read("R1")["burnt"])


def unrated_file(sim):
    """An unrated resistor saves as before: none of the heat properties in the file."""
    build(sim)
    path = os.path.join(tempfile.mkdtemp(), "res_plain.sim1")
    sim.cli("circuit", "save", path)
    xml = open(path).read()
    line = [l for l in xml.splitlines() if 'itemtype="Resistor"' in l][0]
    flag(sim, "unrated resistor: no heat attributes in the file",
         not any(k + "=" in line for k in ("Power", "Overheat", "Tau", "BurnAt", "Burnt", "Show_State")))


def saveload(sim):
    props = {"Power": "3 W", "Overheat": "true", "Tau": "40 s", "BurnAt": "5"}
    build(sim)
    sim.cli("comp", "set", "R1", *["%s=%s" % (k, v.replace(" ", "")) for k, v in props.items()])
    path = os.path.join(tempfile.mkdtemp(), "res_roundtrip.sim1")
    sim.cli("circuit", "save", path)
    sim.cli("circuit", "open", path, "--discard")
    got = {p["name"]: p["value"] for p in sim.cli("comp", "get", "R1")["properties"]}
    for k, v in props.items():
        flag(sim, "round trip %s = %s (got %s)" % (k, v, got.get(k)), got.get(k) == v)


def test(sim):
    for name, fn in (("default", default), ("hot", hot), ("burn", burn), ("ac", ac), ("below", below),
                     ("off", off), ("unrated_file", unrated_file), ("saveload", saveload)):
        if want(name):
            sim.log("== %s" % name)
            fn(sim)


if __name__ == "__main__":
    run_test(test)
