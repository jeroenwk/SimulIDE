"""MOSFET model list (specs/saturation-and-fet-ratings.md § 4.1): resources/data/mosfets.model, a Model
property as the BJT's and the JFET's, and saving that keeps older circuits byte-identical.

1. A new MOSFET is Custom (RDSon 1, Threshold 3, as before); a saved one has no Model attribute.
2. Model=IRF540N sets RDSon 0.044, Threshold 3, Cgs 1710 pF, Cgd 250 pF and the ratings VDS 100 V,
   ID 33 A, IDM 110 A, Ptot 130 W; it saves Model="IRF540N" without the ratings (the model's) and
   reopens as IRF540N. Model=IRF9540N is P channel.
3. The channel works with the model: VD 12 V, RL 1 ohm, VG 10 V: ID = 12/(1 + 0.044) = 11.49 A.
4. Editing RDSon makes it Custom; the ratings stay the IRF540N's, are saved, and come back on reopening.
5. JFET: J201 edited (IDSS) becomes Custom with the J201's ratings (VDS 40 V): saved and reopened, not
   the default 2N3819's 25 V.
"""

import os
import tempfile
from harness import run_test


def props(sim, lab):
    return {q["name"]: q["value"] for q in sim.cli("comp", "get", lab)["properties"]}


def starts(sim, name, got, want):
    sim.check("%s: %s" % (name, want), 1 if str(got).replace(" ", "").startswith(want.replace(" ", "")) else 0, 1,
              absolute=0, note=str(got))


def item(path, kind):
    return [l for l in open(path).read().split("<item ") if 'itemtype="%s"' % kind in l][0]


def test(sim):
    c = sim.cli
    d = tempfile.mkdtemp(prefix="mos-models-")

    c("circuit", "new", "--discard")
    c("comp", "add", "Mosfet", "--label", "M1", "--at", "0,0")
    p = props(sim, "M1")
    starts(sim, "new part Model", p.get("Model"), "Custom")
    starts(sim, "new part RDSon", p.get("RDSon"), "1 Ω")
    f = os.path.join(d, "new.sim1")
    c("circuit", "save", f)
    sim.check("Custom: no Model attribute saved", 1 if " Model=" not in item(f, "Mosfet") else 0, 1, absolute=0)

    try:
        c("comp", "set", "M1", "Model=IRF540N")
    except Exception as e:
        sim.check("Mosfet accepts Model=IRF540N (%s)" % str(e)[-120:], 0, 1, absolute=0)
        return
    p = props(sim, "M1")
    for k, v in (("Model", "IRF540N"), ("RDSon", "0.044 Ω"), ("Threshold", "3 V"), ("Cgs", "1710 pF"),
                 ("Cgd", "250 pF"), ("VDS", "100 V"), ("ID", "33 A"), ("IDM", "110 A"), ("Ptot", "130 W")):
        starts(sim, "IRF540N %s" % k, p.get(k), v)
    f = os.path.join(d, "irf540n.sim1")
    c("circuit", "save", f)
    line = item(f, "Mosfet")
    sim.check("saves Model=IRF540N", 1 if 'Model="IRF540N"' in line else 0, 1, absolute=0)
    sim.check("model's ratings not saved", 1 if " VDS=" not in line and " ID=" not in line else 0, 1, absolute=0)
    c("circuit", "open", f, "--discard")
    starts(sim, "reopened Model", props(sim, "M1").get("Model"), "IRF540N")

    c("comp", "set", "M1", "Model=IRF9540N")
    starts(sim, "IRF9540N P channel", props(sim, "M1").get("P_Channel"), "true")

    c("circuit", "new", "--discard")
    c("comp", "add", "Mosfet", "--label", "M1", "--at", "0,0", "Model=IRF540N")
    c("comp", "add", "Ground", "--label", "G", "--at", "80,80")
    c("comp", "add", "Fixed Voltage", "--label", "VD", "--at", "-200,-80", "Voltage=12", "Out=true")
    c("comp", "add", "Resistor", "--label", "RL", "--at", "-120,-80", "Resistance=1")
    c("comp", "add", "Fixed Voltage", "--label", "VG", "--at", "-200,40", "Voltage=10", "Out=true")
    c("wire", "add", "VD.outnod", "RL.lPin")
    c("wire", "add", "RL.rPin", "M1.Dren")
    c("wire", "add", "M1.Sour", "G.Gnd")
    c("wire", "add", "VG.outnod", "M1.Gate")
    c("sim", "run", "--for", "5ms")
    sim.check("IRF540N at VGS 10 V, 1 ohm load: ID (A)", c("read", "M1")["i_drain"], 12 / 1.044, tol=0.01)
    c("sim", "stop")

    c("comp", "set", "M1", "RDSon=0.05")
    p = props(sim, "M1")
    starts(sim, "edited: Model", p.get("Model"), "Custom")
    starts(sim, "edited: VDS kept", p.get("VDS"), "100 V")
    f = os.path.join(d, "edited.sim1")
    c("circuit", "save", f)
    c("circuit", "open", f, "--discard")
    p = props(sim, "M1")
    starts(sim, "edited, reopened: VDS", p.get("VDS"), "100 V")
    starts(sim, "edited, reopened: ID", p.get("ID"), "33 A")

    c("circuit", "new", "--discard")
    c("comp", "add", "Jfet", "--label", "J1", "--at", "0,0", "Model=J201")
    c("comp", "set", "J1", "IDSS=1 mA")
    starts(sim, "JFET edited: Model", props(sim, "J1").get("Model"), "Custom")
    f = os.path.join(d, "jfet.sim1")
    c("circuit", "save", f)
    c("circuit", "open", f, "--discard")
    starts(sim, "JFET from J201, reopened: VDS", props(sim, "J1").get("VDS"), "40 V")


run_test(test)
