#!/usr/bin/env python3
"""Edax standard library benchmarks against C++ (STL, Abseil, Boost).

    python3 bench/run.py [--edaxc build/compiler/edaxc] [--runs 3] [filter...]

Each benchmark is bench/edax/<name>.ed (built with `edaxc build --mode=release`, or in
release_with_debug_info when the file says `needs: release_with_debug_info`) and
bench/cpp/<name>[.<impl>].cpp (built with `c++ -O2`). Both must print the same result; the table
shows the best wall-clock time of the runs and Edax's time relative to the fastest C++ version.
"""
import argparse, json, math, os, pathlib, shutil, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent


INSTALL_HINT = {"libflac": "libflac-dev", "mpg123": "libmpg123-dev", "libvorbis": "libvorbis-dev", "libpng": "libpng-dev", "libjpeg": "libjpeg-dev", "zlib": "zlib1g-dev", "stb": "libstb-dev", "libsamplerate": "libsamplerate0-dev", "absl": "libabsl-dev", "boost": "libboost-dev libboost-context-dev libboost-serialization-dev", "entt": "libentt-dev (or set EDAX_BENCH_INCLUDE to a folder with entt/entt.hpp)",
                "glm": "libglm-dev (or set EDAX_BENCH_INCLUDE to a folder with glm/glm.hpp)"}


# C++ versions that do less than the Edax program (`unchecked`: no overflow checks; `switch`: a state
# machine compiled to code instead of one read from data): shown, but never the fastest C++.
LESS_WORK = {"unchecked", "switch"}


def cxx_flags(source: pathlib.Path) -> list[str] | None:
    """The compiler flags for one C++ benchmark; None when a library it needs isn't installed."""
    first_line = source.read_text().split("\n", 1)[0]
    flags = ["-O2", "-std=c++23" if "C++23" in first_line else "-std=c++20", "-DNDEBUG"]   # a first-line mention of C++23 asks for it
    for folder in filter(None, os.environ.get("EDAX_BENCH_INCLUDE", "").split(os.pathsep)):   # e.g. where entt/entt.hpp is
        flags.append(f"-I{folder}")
    text = source.read_text()
    flags.append("-pthread")
    # Boost libraries that are not header-only.
    if "boost/context/" in text or "boost/coroutine2/" in text:
        flags.append("-lboost_context")
    if "boost/archive/" in text:
        flags.append("-lboost_serialization")
    if "FLAC/" in text:
        flags.append("-lFLAC")
    if "mpg123.h" in text:
        flags.append("-lmpg123")
    if "vorbis/" in text:
        flags += ["-lvorbisfile", "-lvorbis", "-logg"]
    if "boost/log/" in text:
        flags += ["-DBOOST_LOG_DYN_LINK", "-lboost_log_setup", "-lboost_log", "-lboost_thread"]
    if "<jpeglib.h>" in text:
        flags.append("-ljpeg")
    if "<zlib.h>" in text:
        flags.append("-lz")
    if "<png.h>" in text:
        flags.append("-lpng")
    if "<yaml.h>" in text:
        flags.append("-lyaml")
    if "quadmath.h" in text:
        flags.append("-lquadmath")
    if "samplerate.h" in text:
        flags.append("-lsamplerate")
    if "boost/thread/" in text:
        flags.append("-lboost_thread")
    if "<omp.h>" in text or "<parallel/" in text:   # OpenMP, also behind libstdc++'s parallel mode
        flags.append("-fopenmp")
    if "boost/program_options" in text:
        flags.append("-lboost_program_options")
    if "absl/" in text:
        mods = []
        if "flat_hash_map" in text: mods.append("absl_flat_hash_map")
        if "flat_hash_set" in text: mods.append("absl_flat_hash_set")
        if "inlined_vector" in text: mods.append("absl_inlined_vector")
        if "btree" in text: mods.append("absl_btree")
        try:
            out = subprocess.run(["pkg-config", "--cflags", "--libs", *mods], capture_output=True, text=True)
        except FileNotFoundError:
            return None
        if out.returncode != 0:
            return None
        flags += out.stdout.split()
    return flags


DATA = HERE / "data"
DATA_FILES = ["music.flac", "music.mp3", "music.ogg", "picture.png", "picture.jpg", "text.z"]
DATA_TOOLS = {"ffmpeg": "ffmpeg", "flac": "flac", "lame": "lame", "oggenc": "vorbis-tools"}


def needs_data(name: str) -> bool:
    """Whether the benchmark reads files from bench/data (made by bench/data/make_data.sh)."""
    source = HERE / "edax" / f"{name}.ed"
    return source.exists() and "bench/data/" in source.read_text()


def ensure_data() -> str | None:
    """Makes bench/data's files when they are missing; the reason when that isn't possible."""
    if all((DATA / f).exists() for f in DATA_FILES):
        return None
    absent = [tool for tool in DATA_TOOLS if shutil.which(tool) is None]
    if absent:
        packages = " ".join(sorted({DATA_TOOLS[t] for t in absent}))
        return f"missing {', '.join(absent)}; sudo apt install {packages}"
    print("making the benchmark data (bench/data/make_data.sh)...", file=sys.stderr)
    p = subprocess.run(["bash", str(DATA / "make_data.sh")], capture_output=True, text=True)
    if p.returncode != 0:
        return f"make_data.sh failed: {p.stderr[-500:]}"
    return None


GREEN, RED, RESET = "\033[32m", "\033[31m", "\033[0m"
DEFAULT_BASELINE = HERE / "baseline.json"
NOISE = 0.05   # changes within 5 % count as noise


def sections() -> dict[str, str]:
    """Benchmark name -> section, from the table in BACKLOG.md (`| # | Area | `name` | ...`)."""
    area_of: dict[str, str] = {}
    backlog = HERE / "BACKLOG.md"
    if not backlog.exists():
        return area_of
    for line in backlog.read_text().splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) >= 3 and cells[0].isdigit() and cells[2].startswith("`"):
            area_of[cells[2].strip("`")] = cells[1]
    return area_of


def geomean(values: list[float]) -> float:
    return math.exp(sum(math.log(v) for v in values) / len(values)) if values else 1.0


def strip_color(text: str) -> str:
    for code in (GREEN, RED, RESET):
        text = text.replace(code, "")
    return text


def change_cell(factor: float, color: bool) -> str:
    """A time against the baseline: -12 % (faster, green) or +8 % (slower, red); within the noise
    uncoloured."""
    text = f"{(factor - 1) * 100:+.0f} %"
    if not color or abs(factor - 1) <= NOISE:
        return text
    return f"{GREEN if factor < 1 else RED}{text}{RESET}"


def load_baseline(path: str) -> dict:
    try:
        return json.loads(pathlib.Path(path).read_text())
    except FileNotFoundError:
        print(f"(no baseline at {path} yet: run with --save first)", file=sys.stderr)
        return {}


def save_baseline(path: str, rows: list) -> None:
    file = pathlib.Path(path)
    data = json.loads(file.read_text()) if file.exists() else {}
    for name, rt, others in rows:
        data[name] = {"edax": rt, "cpp": {impl: t for impl, t in others}}
    file.write_text(json.dumps(data, indent=1, sort_keys=True) + "\n")


def speed_bar(ratio: float | None, color: bool, width: int = 20) -> str:
    """Edax against the fastest C++ like a git diff: one green `+` per 15 % Edax is faster, one red
    `-` per 15 % slower (on a log scale, so 2x is 5 marks either way), `=` when within 5 %."""
    if ratio is None:
        return ""
    if abs(ratio - 1.0) < 0.05:
        return "="
    marks = max(1, min(width, round(abs(math.log(ratio)) / math.log(1.15))))
    faster = ratio < 1.0
    text = ("+" if faster else "-") * marks + ("" if marks < width else ">")
    if not color:
        return text
    return f"{GREEN if faster else RED}{text}{RESET}"


def timed(exe: str, runs: int) -> tuple[float, str]:
    best, output = float("inf"), ""
    for _ in range(runs):
        start = time.perf_counter()
        p = subprocess.run([exe], capture_output=True, text=True, cwd=ROOT)
        elapsed = time.perf_counter() - start
        if p.returncode != 0:
            raise RuntimeError(f"{exe} failed ({p.returncode}): {p.stderr[-500:]}")
        best, output = min(best, elapsed), p.stdout.strip()
    return best, output


# The benchmarks of the compiler itself (bench/compile/): build times, an incremental rebuild,
# the size of a program and the time to start one. Their "time" is seconds, binary_size's MB.
COMPILER_BENCHMARKS = ["compile_hello", "compile_template_heavy", "compile_time_eval", "compile_std_only", "compile_second_program", "incremental_rebuild", "binary_size", "startup_time"]


def cold_env(cache: str) -> dict:
    """The environment of an edaxc run that reuses nothing: its caches in `cache`."""
    e = dict(os.environ)
    e["EDAX_CACHE_DIR"] = cache
    e["XDG_CACHE_HOME"] = cache
    return e


def best_build(command: list[str], runs: int, tmp: str) -> float:
    """The best time of `runs` runs of `command`, each with empty edaxc caches."""
    best = float("inf")
    for _ in range(runs):
        cache = tempfile.mkdtemp(dir=tmp, prefix="cache-")
        start = time.perf_counter()
        p = subprocess.run(command, capture_output=True, text=True, env=cold_env(cache), cwd=ROOT)
        elapsed = time.perf_counter() - start
        shutil.rmtree(cache, ignore_errors=True)
        if p.returncode != 0:
            raise RuntimeError(f"{' '.join(command)} failed: {p.stderr[-1500:]}")
        best = min(best, elapsed)
    return best


def write_project(folder: pathlib.Path, edax: bool, constant: int) -> None:
    """A program of 100 modules (Edax) or 100 translation units (C++) and a main using them all;
    `constant` is what module 50 adds, changed to make an edit."""
    folder.mkdir(parents=True, exist_ok=True)
    for i in range(100):
        add = constant if i == 50 else i
        if edax:
            (folder / "mods").mkdir(exist_ok=True)
            (folder / f"mods/m{i}.edh").write_text(f"namespace mods::m{i} {{\n    struct item {{ u64 a = 0; u64 b = 0; }}\n    u64 value(u64 x);\n}}\n")
            (folder / f"mods/m{i}.ed").write_text(
                f"import std;\n\nnamespace mods::m{i} {{\n    u64 value(u64 x) {{\n        mut std::darray<item> items = default;\n"
                f"        for (u64 k : 0..x % 7 + 3) {{ items.push(item{{ .a = k, .b = k * {i + 1} }}); }}\n"
                f"        mut u64 sum = {add};\n        for (item it : items) {{ sum += it.a * it.b; }}\n        return sum;\n    }}\n}}\n")
        else:
            (folder / f"m{i}.hpp").write_text(f"#pragma once\n#include <cstdint>\nnamespace mods::m{i} {{ struct item {{ uint64_t a = 0, b = 0; }}; uint64_t value(uint64_t x); }}\n")
            (folder / f"m{i}.cpp").write_text(
                f"#include \"m{i}.hpp\"\n#include <vector>\nnamespace mods::m{i} {{\nuint64_t value(uint64_t x) {{\n    std::vector<item> items;\n"
                f"    for (uint64_t k = 0; k < x % 7 + 3; ++k) items.push_back(item{{k, k * {i + 1}}});\n"
                f"    uint64_t sum = {add};\n    for (const item& it : items) sum += it.a * it.b;\n    return sum;\n}}\n}}\n")
    if edax:
        imports = "".join(f"import mods::m{i};\n" for i in range(100))
        calls = "".join(f"    sum += mods::m{i}::value({i});\n" for i in range(100))
        (folder / "main.ed").write_text(f"import std;\n{imports}\ni32 main() {{\n    mut u64 sum = 0;\n{calls}    std::println(f\"{{sum}}\");\n    return 0;\n}}\n")
    else:
        includes = "".join(f"#include \"m{i}.hpp\"\n" for i in range(100))
        calls = "".join(f"    sum += mods::m{i}::value({i});\n" for i in range(100))
        (folder / "main.cpp").write_text(f"#include <cstdio>\n{includes}int main() {{\n    uint64_t sum = 0;\n{calls}    std::printf(\"%llu\\n\", (unsigned long long)sum);\n}}\n")


def incremental(args, tmp: str) -> tuple[float, float, str, str]:
    """A rebuild after one of 100 modules changed: Edax with the caches of the first build, C++ as
    make would do it (that one file compiled again, then everything linked). The times and outputs."""
    best_edax, best_cxx, out_edax, out_cxx = float("inf"), float("inf"), "", ""
    for run in range(args.runs):
        project = pathlib.Path(tempfile.mkdtemp(dir=tmp, prefix="project-"))
        cache = tempfile.mkdtemp(dir=tmp, prefix="cache-")
        exe = str(project / "main.edax")
        write_project(project, True, 50)
        build = [args.edaxc, "build", "--mode=debug", f"--root={project}", str(project / "main.ed"), "-o", exe]
        p = subprocess.run(build, capture_output=True, text=True, env=cold_env(cache))
        if p.returncode != 0:
            raise RuntimeError(f"incremental_rebuild: edaxc failed: {p.stderr[-1500:]}")
        write_project(project, True, 1000 + run)
        start = time.perf_counter()
        p = subprocess.run(build, capture_output=True, text=True, env=cold_env(cache))
        best_edax = min(best_edax, time.perf_counter() - start)
        if p.returncode != 0:
            raise RuntimeError(f"incremental_rebuild: edaxc failed: {p.stderr[-1500:]}")
        out_edax = subprocess.run([exe], capture_output=True, text=True).stdout.strip()

        cproject = pathlib.Path(tempfile.mkdtemp(dir=tmp, prefix="cproject-"))
        write_project(cproject, False, 50)
        units = ["main"] + [f"m{i}" for i in range(100)]
        for u in units:
            subprocess.run([args.cxx, "-O0", "-std=c++20", "-c", str(cproject / f"{u}.cpp"), "-o", str(cproject / f"{u}.o")], check=True)
        write_project(cproject, False, 1000 + run)
        start = time.perf_counter()
        subprocess.run([args.cxx, "-O0", "-std=c++20", "-c", str(cproject / "m50.cpp"), "-o", str(cproject / "m50.o")], check=True)
        subprocess.run([args.cxx, *[str(cproject / f"{u}.o") for u in units], "-o", str(cproject / "main")], check=True)
        best_cxx = min(best_cxx, time.perf_counter() - start)
        out_cxx = subprocess.run([str(cproject / "main")], capture_output=True, text=True).stdout.strip()
    return best_edax, best_cxx, out_edax, out_cxx


def compiler_rows(args, names: list[str], tmp: str) -> tuple[list, bool]:
    """The rows of the compiler benchmarks among `names`: (name, edax, [(impl, value)])."""
    rows, ok = [], True
    here = HERE / "compile"
    for name in names:
        try:
            if name in ("compile_hello", "compile_template_heavy", "compile_time_eval"):
                stem = name.removeprefix("compile_")
                exe = f"{tmp}/{stem}.debug"
                edax = best_build([args.edaxc, "build", "--mode=debug", str(here / f"{stem}.ed"), "-o", exe], args.runs, tmp)
                cxx = best_build([args.cxx, "-O0", "-std=c++20", str(here / f"{stem}.cpp"), "-o", f"{exe}.cpp"], args.runs, tmp)
                a = subprocess.run([exe], capture_output=True, text=True).stdout.strip()
                b = subprocess.run([f"{exe}.cpp"], capture_output=True, text=True).stdout.strip()
                if a != b:
                    print(f"{name}: output differs: edax {a!r}, c++ {b!r}", file=sys.stderr)
                    ok = False
                rows.append((name, edax, [("g++ -O0" if "g++" in args.cxx or args.cxx == "c++" else args.cxx, cxx)]))
            elif name == "compile_std_only":
                rows.append((name, best_build([args.edaxc, "check", str(here / "std_only.ed")], args.runs, tmp), []))
            elif name == "compile_second_program":   # another program's first build: std's objects are in the cache already
                exe, best, first, second = f"{tmp}/second", float("inf"), str(here / "hello.ed"), str(here / "time_eval.ed")
                for _ in range(args.runs):
                    cache = tempfile.mkdtemp(dir=tmp, prefix="cache-")
                    subprocess.run([args.edaxc, "build", "--mode=debug", first, "-o", exe], capture_output=True, env=cold_env(cache), cwd=ROOT, check=True)
                    start = time.perf_counter()
                    subprocess.run([args.edaxc, "build", "--mode=debug", second, "-o", exe], capture_output=True, env=cold_env(cache), cwd=ROOT, check=True)
                    best = min(best, time.perf_counter() - start)
                    shutil.rmtree(cache, ignore_errors=True)
                cxx = best_build([args.cxx, "-O0", "-std=c++20", str(here / "time_eval.cpp"), "-o", f"{exe}.cpp"], args.runs, tmp)
                rows.append((name, best, [("g++ -O0" if "g++" in args.cxx or args.cxx == "c++" else args.cxx, cxx)]))
            elif name == "incremental_rebuild":
                edax, cxx, a, b = incremental(args, tmp)
                if a != b:
                    print(f"{name}: output differs: edax {a!r}, c++ {b!r}", file=sys.stderr)
                    ok = False
                rows.append((name, edax, [("make", cxx)]))
            elif name == "binary_size":
                exe = f"{tmp}/hello.release"
                best_build([args.edaxc, "build", "--mode=release", str(here / "hello.ed"), "-o", exe], 1, tmp)
                subprocess.run([args.cxx, "-O2", str(here / "hello.cpp"), "-o", f"{exe}.cpp"], check=True)
                rows.append((name, os.path.getsize(exe) / 1e6, [("std", os.path.getsize(f"{exe}.cpp") / 1e6)]))
            elif name == "startup_time":
                exe = f"{tmp}/empty.release"
                best_build([args.edaxc, "build", "--mode=release", str(here / "empty.ed"), "-o", exe], 1, tmp)
                subprocess.run([args.cxx, "-O2", str(here / "empty.cpp"), "-o", f"{exe}.cpp"], check=True)
                times = []
                for program in (exe, f"{exe}.cpp"):
                    best = float("inf")
                    for _ in range(args.runs):
                        start = time.perf_counter()
                        for _ in range(200):
                            subprocess.run([program], check=True)
                        best = min(best, time.perf_counter() - start)
                    times.append(best)
                rows.append((name, times[0], [("std", times[1])]))
        except (RuntimeError, subprocess.CalledProcessError) as e:
            print(f"{name}: {e}", file=sys.stderr)
            ok = False
    return rows, ok


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--edaxc", default=str(ROOT / "build/compiler/edaxc"))
    ap.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--mode", default="release")
    ap.add_argument("--color", choices=["auto", "always", "never"], default="auto",
                    help="colour the speed bars (auto: when printing to a terminal)")
    ap.add_argument("--section", action="append", default=[],
                    help="only the benchmarks of sections whose name contains this (from BACKLOG.md); may repeat")
    ap.add_argument("--save", nargs="?", const=str(DEFAULT_BASELINE), metavar="FILE",
                    help=f"store the times as a baseline (default {DEFAULT_BASELINE.name}; merged into an existing one)")
    ap.add_argument("--compare", nargs="?", const=str(DEFAULT_BASELINE), metavar="FILE",
                    help="show each Edax time against a saved baseline, and what got slower")
    ap.add_argument("filters", nargs="*")
    args = ap.parse_args()
    names = sorted(p.stem for p in (HERE / "edax").glob("*.ed")) + COMPILER_BENCHMARKS
    if args.filters:
        names = [n for n in names if any(f in n for f in args.filters)]
    if args.section:
        area_of = sections()
        names = [n for n in names if any(sec.lower() in area_of.get(n, "Other").lower() for sec in args.section)]
    rows, ok, missing = [], True, set()
    no_data = ensure_data() if any(needs_data(n) for n in names) else None
    skipped_for_data = []
    with tempfile.TemporaryDirectory(prefix="edax-bench-") as tmp:
        compiled, compiled_ok = compiler_rows(args, [n for n in names if n in COMPILER_BENCHMARKS], tmp)
        rows += compiled
        ok = ok and compiled_ok
        for name in [n for n in names if n not in COMPILER_BENCHMARKS]:
            if no_data and needs_data(name):
                skipped_for_data.append(name)
                continue
            exe = f"{tmp}/{name}.edax"
            source = HERE / "edax" / f"{name}.ed"
            mode = "release_with_debug_info" if args.mode == "release" and "needs: release_with_debug_info" in source.read_text() else args.mode
            b = subprocess.run([args.edaxc, "build", f"--mode={mode}", str(source), "-o", exe],
                               capture_output=True, text=True)
            if b.returncode != 0:
                print(f"{name}: edaxc failed\n{b.stderr[-2000:]}", file=sys.stderr)
                ok = False
                continue
            try:
                edax_time, edax_out = timed(exe, args.runs)
            except RuntimeError as e:   # one failing benchmark shouldn't end the run
                print(f"{name}: {e}", file=sys.stderr)
                ok = False
                continue
            others = []
            sources = [p for p in sorted((HERE / "cpp").glob(f"{name}*.cpp")) if p.stem == name or p.stem.startswith(name + ".")]
            for src in sources:
                impl = src.stem.split(".", 1)[1] if "." in src.stem else "std"
                cexe = f"{tmp}/{src.stem}.cpp.exe"
                flags = cxx_flags(src)
                if flags is None:
                    missing.add(impl)
                    continue
                c = subprocess.run([args.cxx, str(src), "-o", cexe, *flags], capture_output=True, text=True)
                if c.returncode != 0:
                    if impl != "std" and "No such file or directory" in c.stderr:   # the library isn't installed
                        missing.add(impl)
                        continue
                    print(f"{src.name}: c++ failed\n{c.stderr[-2000:]}", file=sys.stderr)
                    continue
                try:
                    t, out = timed(cexe, args.runs)
                except RuntimeError as e:
                    print(f"{src.name}: {e}", file=sys.stderr)
                    ok = False
                    continue
                if out != edax_out and "output: not compared" not in src.read_text().split("\n", 1)[0]:
                    print(f"{name}: output differs: edax {edax_out!r}, {impl} {out!r}", file=sys.stderr)
                    ok = False
                others.append((impl, t))
            rows.append((name, edax_time, others))
    color = args.color == "always" or (args.color == "auto" and sys.stdout.isatty() and os.environ.get("NO_COLOR") is None)
    baseline = load_baseline(args.compare) if args.compare else {}
    area_of = sections()
    order = list(dict.fromkeys(area_of.values())) + ["Other"]
    by_area: dict[str, list] = {}
    for row in rows:
        by_area.setdefault(area_of.get(row[0], "Other"), []).append(row)
    header = f"{'benchmark':<28} {'edax':>8}   {'c++ (time per implementation)':<52} {'edax/fastest':>12} {'edax/boost':>11}  {'speed':<22}"
    if baseline:
        header += "  vs baseline"
    slower: list[tuple[str, float]] = []
    for area in order:
        group = by_area.get(area)
        if not group:
            continue
        print(f"\n== {area} ==")
        print(header)
        ratios, changes = [], []
        for name, rt, others in group:
            cells = "  ".join(f"{impl} {t:6.3f}" for impl, t in others)
            best = min((t for impl, t in others if impl not in LESS_WORK), default=None)
            ratio = f"{rt / best:5.2f}x" if best else "-"
            if best:
                ratios.append(rt / best)
            boost = next((t for impl, t in others if impl == "boost"), None)
            vs_boost = f"{rt / boost:5.2f}x" if boost else "-"
            bar = speed_bar(rt / best if best else None, color)
            pad = 22 + (len(bar) - len(strip_color(bar)))
            line = f"{name:<28} {rt:8.3f}   {cells:<52} {ratio:>12} {vs_boost:>11}  {bar:<{pad}}"
            if baseline:
                before = baseline.get(name, {}).get("edax")
                if before:
                    changes.append(rt / before)
                    line += "  " + change_cell(rt / before, color)
                    if rt / before > 1 + NOISE:
                        slower.append((name, rt / before))
                else:
                    line += "  new"
            print(line)
        summary = f"{'(section)':<28} {'':>8}   {'geometric mean of edax/fastest':<52} {geomean(ratios):>11.2f}x {'':>11}  {speed_bar(geomean(ratios), color) if ratios else ''}"
        if ratios:
            print(summary)
        if changes:
            print(f"{'':<28} {'':>8}   {'geometric mean against the baseline':<52} {change_cell(geomean(changes), color):>12}")
    if rows:
        plus, minus = (f"{GREEN}+{RESET}", f"{RED}-{RESET}") if color else ("+", "-")
        print(f"\n(speed: each {plus} is 15 % faster than the fastest C++, each {minus} 15 % slower; = within 5 %; > beyond the bar)")
        if any(name in COMPILER_BENCHMARKS for name, _, _ in rows):
            print("(Compiler-side: build and start times in seconds, binary_size in MB; startup_time is 200 starts)")
    if baseline:
        if slower:
            listed = ", ".join(f"{n} ({(c - 1) * 100:+.0f} %)" for n, c in sorted(slower, key=lambda x: -x[1]))
            print(f"(slower than the baseline by more than {NOISE * 100:.0f} %: {listed})")
        else:
            print(f"(nothing slower than the baseline by more than {NOISE * 100:.0f} %)")
    if args.save:
        save_baseline(args.save, rows)
        print(f"(saved {len(rows)} results to {args.save})")
    if skipped_for_data:
        print(f"(skipped {', '.join(skipped_for_data)}: no data files in bench/data, {no_data})")
    for impl in sorted(missing):
        print(f"(skipped {impl}: not installed; sudo apt install {INSTALL_HINT.get(impl, impl)})")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
