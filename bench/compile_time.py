#!/usr/bin/env python3
"""Build times of the benchmarks: edaxc against g++ with the C++ standard library and with Boost.

    python3 bench/compile_time.py [--edaxc build/compiler/edaxc] [--runs 3] [filter...]

For every bench/edax/<name>.ed this builds the program cold (edaxc's caches in an empty folder, so
nothing is reused) in debug and release mode, and in debug mode warm too (a rebuild with the caches
of an earlier build), and every bench/cpp/<name>[.<impl>].cpp with
`c++ -O0` and `-O2` (the flags of run.py). The table shows the best time of the runs.
"""
import argparse, os, pathlib, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
from run import cxx_flags   # the same C++ flags and libraries as the speed benchmarks


def best(command: list[str], runs: int, warm: bool = False) -> float | None:
    """The best time of `runs` builds with empty caches; `warm`: each timed build follows an
    untimed one in the same caches (an edit-and-rebuild of an unchanged file)."""
    times = []
    for _ in range(runs):
        with tempfile.TemporaryDirectory(prefix="edax-cache-") as cache:
            e = dict(os.environ)
            e["EDAX_CACHE_DIR"] = cache          # no object reused between runs
            e["XDG_CACHE_HOME"] = cache          # nor a cached generated module
            if warm:
                subprocess.run(command, capture_output=True, text=True, env=e)
            start = time.perf_counter()
            p = subprocess.run(command, capture_output=True, text=True, env=e)
            elapsed = time.perf_counter() - start
        if p.returncode != 0:
            print(f"failed: {' '.join(command)}\n{p.stderr[-1500:]}", file=sys.stderr)
            return None
        times.append(elapsed)
    return min(times)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--edaxc", default=str(ROOT / "build/compiler/edaxc"))
    ap.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("filters", nargs="*")
    args = ap.parse_args()
    names = sorted(p.stem for p in (HERE / "edax").glob("*.ed"))
    if args.filters:
        names = [n for n in names if any(f in n for f in args.filters)]
    print(f"{'benchmark':<16} {'edax debug':>10} {'(warm)':>7} {'release':>8}   c++ -O0 / -O2 per implementation")
    totals = {"edax_debug": 0.0, "edax_debug_warm": 0.0, "edax_release": 0.0}
    with tempfile.TemporaryDirectory(prefix="edax-ct-") as tmp:
        for name in names:
            src = str(HERE / "edax" / f"{name}.ed")
            d = best([args.edaxc, "build", "--mode=debug", src, "-o", f"{tmp}/{name}.d"], args.runs)
            dw = best([args.edaxc, "build", "--mode=debug", src, "-o", f"{tmp}/{name}.d"], args.runs, warm=True)
            r = best([args.edaxc, "build", "--mode=release", src, "-o", f"{tmp}/{name}.r"], args.runs)
            if d is None or dw is None or r is None:
                continue
            totals["edax_debug"] += d
            totals["edax_debug_warm"] += dw
            totals["edax_release"] += r
            cells = []
            for cpp in sorted((HERE / "cpp").glob(f"{name}*.cpp")):
                if not (cpp.stem == name or cpp.stem.startswith(name + ".")):
                    continue
                impl = cpp.stem.split(".", 1)[1] if "." in cpp.stem else "std"
                flags = cxx_flags(cpp)
                if flags is None:
                    continue
                flags = [f for f in flags if f != "-O2"]
                o0 = best([args.cxx, str(cpp), "-o", f"{tmp}/{cpp.stem}.0", "-O0", *flags], args.runs)
                o2 = best([args.cxx, str(cpp), "-o", f"{tmp}/{cpp.stem}.2", "-O2", *flags], args.runs)
                if o0 is None or o2 is None:
                    continue
                totals[f"{impl}_O0"] = totals.get(f"{impl}_O0", 0.0) + o0
                totals[f"{impl}_O2"] = totals.get(f"{impl}_O2", 0.0) + o2
                cells.append(f"{impl} {o0:5.2f}/{o2:5.2f}")
            print(f"{name:<16} {d:10.2f} {dw:7.2f} {r:8.2f}   {'  '.join(cells)}")
    print("sums: " + ", ".join(f"{k} {v:.1f} s" for k, v in totals.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
