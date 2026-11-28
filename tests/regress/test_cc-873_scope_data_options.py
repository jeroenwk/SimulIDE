"""create-circuit #873: `scope data` options.

`scope data SC --help` printed a whole channel of samples instead of the usage, and an
option the command does not know was dropped without a word: `--from 0 --last 2.5ms`
returned the end of the run (only --last counted), `--from 0ms --to 2.5ms` the whole run.

Right result: --help on any command gives its usage; scope data keeps the window given by
--from and --to (simulation times, either alone), refuses --last with them, and refuses an
option it does not know.
"""

from harness import run_test


def fails(sim, *args):
    try:
        sim.cli(*args)
    except Exception as e:          # the CLI's error reply
        return 1, str(e)[:120]
    return 0, "accepted"


def test(sim):
    sim.cli("circuit", "new", "--discard")
    sim.cli("comp", "add", "WaveGen", "--label", "GEN", "--at", "0,0",
            "Wave_Type=Sine", "Freq=1 kHz", "Semi_Ampli=1 V", "Always_On=true")
    sim.cli("comp", "add", "Oscope", "--label", "SC", "--at", "200,0")
    sim.cli("comp", "add", "Ground", "--label", "G", "--at", "40,80")
    sim.cli("wire", "add", "GEN.outnod", "SC.Pin0")
    sim.cli("wire", "add", "SC.PinG", "G.Gnd")
    sim.cli("scope", "set", "SC", "--timediv", "1ms", "--trigger", "none")
    sim.run("10ms")

    h = sim.cli("scope", "data", "SC", "--help")
    sim.check("--help gives the usage, not samples (1)", 1 if "usage" in h and "channels" not in h else 0, 1,
              absolute=0.5, note=str(h)[:100])

    def span(*opts):
        s = sim.cli("scope", "data", "SC", "--ch", "0", "--max", "0", *opts)["channels"][0]["samples"]
        return (s[0][0], s[-1][0]) if s else (None, None)

    t0, t1 = span("--from", "0", "--to", "2.5ms")
    sim.check("--from 0 --to 2.5ms: ends by 2.5 ms (ms)", t1 * 1e3, 2.5, absolute=0.05)
    sim.check("--from 0 --to 2.5ms: starts near 0 (ms)", t0 * 1e3, 0, absolute=0.1)
    t0, t1 = span("--from", "6ms")
    sim.check("--from 6ms: starts at 6 ms (ms)", t0 * 1e3, 6, absolute=0.05)
    sim.check("--from 6ms: runs to the end (ms)", t1 * 1e3, 10, absolute=0.1)
    t0, t1 = span("--last", "2ms")
    sim.check("--last 2ms still the end of the run (ms)", t0 * 1e3, 8, absolute=0.05)

    for opts in (("--from", "0", "--last", "2.5ms"), ("--since", "1ms"), ("--from", "5ms", "--to", "2ms")):
        bad, msg = fails(sim, "scope", "data", "SC", *opts)
        sim.check("refused: %s (1)" % " ".join(opts), bad, 1, absolute=0.5, note=msg)


if __name__ == "__main__":
    run_test(test)
