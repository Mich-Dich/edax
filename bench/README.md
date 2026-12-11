# Standard library benchmarks

Edax's standard library is meant to be the fast option out of the box: no "use Boost/Abseil
when it matters". These benchmarks keep it honest by running the same workload in Edax and in
C++ (libstdc++, and Abseil / Boost where they have a competing container).

```
python3 bench/run.py [--edaxc build/compiler/edaxc] [--runs 3] [filter...]
```

- `edax/<name>.ed` is built with `edaxc build --mode=release`.
- `cpp/<name>.cpp` or `cpp/<name>.<impl>.cpp` (`impl` = `std`, `absl`, `boost`) is built with
  `c++ -O2 -std=c++20 -DNDEBUG` (Abseil via `pkg-config`). Missing libraries skip that row.
- Every program prints a checksum; the runner fails if Edax and C++ disagree.
- The table shows the best wall-clock time over `--runs` and Edax relative to the fastest C++.

Requirements: a C++20 compiler; optionally `libabsl-dev`, `libboost-dev`, EnTT (`libentt-dev`) and GLM
(`libglm-dev`); for the last two, `EDAX_BENCH_INCLUDE` can name folders that have `entt/entt.hpp` and
`glm/glm.hpp` instead.

| Benchmark | Workload |
|---|---|
| `hash_int` | `hash_map<u64, u64>`: 2M inserts, 4M lookups (half hits), 1M removes |
| `hash_words` | `hash_map<string, u32>`: count 2M words drawn from 50k distinct ones |
| `sort` | sort 2M pseudo-random `u32` |
| `sort_by_key` | stable sort of 500k records by a key |
| `string_build` | 5M appends, plus many short strings |
| `text_parse` | split a 1M-line CSV text and parse numbers |
| `tree_map` | `tree_map<u32, u32>`: 1M random inserts, 2M lookups, ordered walk |
| `vec_push_sum` | `darray`: push 20M integers, sum by index and by `for` |
| `particles` | 200k particles in SoA columns, 1000 steps of gravity, drag and a bounce (spec 34) |
| `plot_decimate` | `std::ui::plot::decimate_indexed`: 1M `f32` reduced to 1000 pixel columns, 200 times (C++: the same algorithm, a plain loop) |
| `ecs` | 1M entities with `vec3` position and velocity columns, three systems as lambdas that a generic `each` calls per entity, 200 frames (C++: `std::vector` columns, the shape of EnTT's `view.each`) |
| `ecs_soa` | The same with one column per component field, made by field-generating templates (C++: the columns written by hand) |
| `ecs_world` | `std::ecs`: spawn 1M entities, add components, 100 frames of two queries, 1M lookups, add/remove churn, destroy (C++: EnTT 3.13, `cpp/ecs_world.entt.cpp`; needs `entt/entt.hpp`: `libentt-dev`, or `EDAX_BENCH_INCLUDE=<folder>`). `EDAX_BENCH_PHASES=1` prints each phase's time |
| `fibers` | `std::fiber`: 2M suspends and resumes, 4M stack switches (C++: Boost.Context `fiber`; without Boost, POSIX `swapcontext`) |
| `generators` | a `generator<u64>` handing out 50M xorshift values to a `for` loop (C++: a C++20 coroutine generator; Boost.Coroutine2 `pull_type`) |
| `virtual_calls` | 1M shapes of 3 kinds behind an interface in random order, 100 passes of `area()` (C++: virtual functions through `unique_ptr`; Boost.Variant2 `visit` by value) |
| `callbacks` | 1000 stored `std::function`s with a captured value, 20M calls (C++: `std::function`, `boost::function`) |
| `format` | 2M f-strings with an integer, a float with 2 decimals and hex into `std::string` (C++: `std::format`, `boost::format`) |
| `shared_pointers` | 1000 `std::shared_ptr<u64>`, each cloned and released 10000 times (C++: `std::shared_ptr`, `boost::shared_ptr`; both with a second thread started, so the counts are atomic) |
| `events` | `std::event::bus` with 100 handlers, 1M events (C++: a vector of `std::function`; Boost.Signals2) |
| `archive` | `std::archive`: 200k records with a string saved and loaded 5 times (C++: fields copied by hand; Boost.Serialization binary archive). Edax's archive is self-describing (field name hashes, so changed structs still load); the other two are not |
| `checked_math` | 10M `i32`, 10 passes of multiply, add, subtract with overflow checks (C++: `__builtin_*_overflow`; Boost.SafeNumerics `safe<int64_t>`; `unchecked`: plain C++ without checks, shown but not counted as the fastest) |
| `thread_pool` | `std::thread_pool::reduce_chunks` over 50M `f64`, 10 times (C++: one `std::thread` per CPU; Boost.Asio `thread_pool`) |
| `random` | 50M `f32` in [0, 1) from `std::math::random` (PCG32); C++ uses Mersenne Twister (`std::mt19937`, Boost.Random), so only the mean is compared |
| `geometry_bounds` | `std::geometry::bounds` of 10M points, 5 times (C++: a min/max loop; Boost.Geometry `envelope`) |
| `reflection` | every numeric field of 1M records summed by generic code, 100 times: `for compile_time` over `std::meta::fields<T>()` (C++: Boost.Describe with `mp_for_each`; without Boost, the fields written by hand) |
| `decode_flac`, `decode_mp3`, `decode_vorbis` | `std::audio::decode`: 60 s of stereo 44.1 kHz music-like sound to f32, 10 times (C: libFLAC, libmpg123 with float output, libvorbisfile). The files come from `data/make_data.sh` (ffmpeg, flac, lame, oggenc) |
| `decode_png` | `std::image::decode_png`: a 1920x1080 noisy RGB picture to RGBA8, 10 times (C: libpng's simplified API, stb_image) |
| `resample` | `std::audio::resampler` at `best` (32-tap sinc, below -100 dB): 60 s stereo from 44.1 to 48 kHz (C: libsamplerate at `SRC_SINC_MEDIUM_QUALITY`, about the same quality) |
| `logging` | `std::log`: 1M records with two values to a file sink on `/dev/null`, plus 1M debug records below the sink's level (C++: Boost.Log, synchronous file sink; without a library, `std::format` and `fwrite`). Release builds remove those calls at compile time; the benchmark keeps them with a file `level_override` |
| `arguments` | `std::args::parse`: 12 arguments into a struct, 200k times (C++: Boost.ProgramOptions, whose options description is built for each parse as in a program's `main`) |
| `channels` | `std::channel`: 2 producer threads, 4M numbers through a bounded channel of 1024 (C++: a queue on `std::mutex` and condition variables; Boost.Lockfree `queue`, spinning) |
| `spsc_ring` | `std::audio::ring`, wait-free single producer, single consumer: 20M numbers through 4096 places, both sides spinning (C++: Boost.Lockfree `spsc_queue`) |
| `mutex_contention` | `std::mutex`: 2 threads lock a shared counter 5M times each (C++: `std::mutex`, `boost::mutex`) |
| `frame_alloc` | 2000 frames of 10000 small objects from a `std::arena` reset every frame (C++: `std::pmr::monotonic_buffer_resource`; a Boost.Pool per frame) |
| `errors` | `std::result` and `?` through three calls, 20M calls with 1% errors (C++: exceptions; Boost.Outcome with `BOOST_OUTCOME_TRY`) |
| `math_scene` | `std::math`: 20k nodes in a tree, 300 frames of building local matrices from position, interpolated rotation and scale, multiplying them down the tree, moving every node's box to world space and culling it (C++: GLM 1.0.1, `cpp/math_scene.glm.cpp`; needs `glm/glm.hpp`: `libglm-dev`, or `EDAX_BENCH_INCLUDE=<folder>`). Measured: Edax 0.195 s, GLM 0.350 s (GCC 13), 0.377 s (Clang 18) |

The `ecs` row's gap to g++ (loops over `vec3` columns) depends on the size of the data: with 4096
entities, where the arrays stay in the cache, the same three loops take 3.8 s in LLVM's code (Edax,
clang++) and 11.4 s in g++'s for 100 000 frames; only with a million entities, when memory is the
limit, g++ is ahead (1.2 s against 1.65 s for 400 frames).

## More areas (2026-12-10): media, logging, arguments, concurrency, memory, errors

Same machine and flags as below, best of 5. Run `data/make_data.sh` first; the C++ side needs
`libflac-dev libmpg123-dev libvorbis-dev libpng-dev libstb-dev libsamplerate0-dev
libboost-log-dev libboost-program-options-dev libboost-thread-dev`.

| Benchmark | Edax (s) | Boost (s) | Other C/C++ (s) | Edax / fastest |
|---|---|---|---|---|
| arguments | 0.383 | 2.930 (ProgramOptions) | | 0.13x |
| mutex_contention | 0.171 | 0.391 | 0.408 (`std::mutex`) | 0.44x |
| logging | 0.488 | 0.649 (Boost.Log) | 0.106 (format + fwrite, no queue) | 0.75x of Boost |
| resample | 0.705 | | 0.728 (libsamplerate) | 0.97x |
| errors | 0.020 | 0.018 (Outcome) | 0.214 (exceptions) | 1.10x |
| frame_alloc | 0.055 | 0.051 (Pool) | 0.041 (`std::pmr`) | 1.36x |
| decode_mp3 | 1.006 | | 0.593 (mpg123) | 1.70x |
| decode_vorbis | 1.963 | | 1.030 (libvorbis) | 1.91x |
| decode_flac | 1.477 | | 0.392 (libFLAC) | 3.76x |
| decode_png | 1.761 | | 0.338 (libpng), 0.438 (stb) | 5.21x |
| spsc_ring | 0.767 | 0.148 (Lockfree `spsc_queue`) | | 5.20x |
| channels | 1.333 | 0.215 (Lockfree `queue`) | 0.872 (mutex + condvar) | 6.22x (1.53x of the mutex queue) |

The decoders, PNG, the SPSC ring and the channel are where Edax's library is clearly behind.
`logging` without a library is fastest because it writes on the calling thread, with no queue.

## Build times (`compile_time.py`)

`python3 bench/compile_time.py [--runs 3] [filter...]` builds every benchmark with empty caches:
Edax in debug (cold, and warm: a rebuild with the caches of a first build) and release, C++ with
`-O0` and `-O2`. Sums over the 27 benchmarks of the speed table (each C++ column only over the
benchmarks that have that version):

| | Edax debug cold | Edax debug warm | Edax release | C++ std -O0 / -O2 | C++ Boost -O0 / -O2 |
|---|---|---|---|---|---|
| Sum | 13.6 s | 6.0 s | 10.3 s | 8.3 / 10.3 s (25 programs) | 19.6 / 22.8 s (21 programs) |
| Per program | 0.50 s | 0.22 s | 0.38 s | 0.33 / 0.41 s | 0.93 / 1.09 s |

- Against C++ with Boost, an Edax release build takes about a third of the time; a warm debug
  rebuild a fifth. `geometry_bounds` with Boost.Geometry takes 4.3 s in g++, 0.34 s in edaxc.
- Against plain C++ the times are about even. Programs that use big parts of std are the slow
  ones: the audio decoders take 3-4.5 s in edaxc (debug and release), because their whole
  decoder is compiled with the program, while C++ links a library built before (0.5 s).
  `ecs_world` 1.5-1.9 s, `logging` 1.5 s, `arguments` 0.8-1.1 s.

## Results against Boost (2026-12-10, after optimizing; Boost 1.83, GCC 13.3 `-O2` for C++)

Every workload Boost has a library for has a `cpp/<name>.boost.cpp`. Boost's compiled libraries
come from `libboost-context-dev` and `libboost-serialization-dev`; `run.py` links them. Measured
in a shared 2-core cloud container (Xeon at 2.1 GHz), best of 7. Times there vary by 10-30% from
run to run, so differences under about 1.3x are noise. Below 1 means Edax is faster.

| Benchmark | Edax (s) | Boost (s) | C++ without Boost (s) | Edax / Boost | Before optimizing |
|---|---|---|---|---|---|
| sort | 0.027 | 0.076 | 0.125 | 0.35x | |
| sort_by_key | 0.008 | 0.041 | 0.040 | 0.19x | |
| tree_map | 0.554 | 2.114 | 2.131 | 0.26x | (Abseil B-tree 0.523) |
| vec_push_sum | 0.110 | 0.314 | 0.252 | 0.35x | |
| string_build | 0.017 | 0.050 | 0.023 | 0.33x | |
| text_parse | 0.180 | 0.202 | 0.201 | 0.89x | |
| hash_words | 0.085 | 0.111 | 0.188 | 0.77x | |
| hash_int | 0.302 | 0.240 | 1.197 | 1.26x | 1.43x |
| generators | 0.095 | 1.038 | 0.096 | 0.09x | |
| format | 0.188 | 1.525 | 0.364 | 0.12x | 0.554 s, 1.55x `std::format` |
| events | 0.268 | 1.343 | 0.223 | 0.20x | |
| random | 0.071 | 0.167 | 0.124 | 0.42x | |
| checked_math | 0.256 | 0.577 | 0.313 (unchecked 0.271) | 0.44x | |
| thread_pool | 0.499 | 0.890 | 0.906 | 0.56x | |
| geometry_bounds | 0.311 | 0.463 | 0.445 | 0.67x | |
| callbacks | 0.021 | 0.028 | 0.040 | 0.77x | |
| shared_pointers | 0.089-0.113 | 0.115 | 0.156 | 0.8-1.0x | 0.112 s |
| fibers | 0.021 | 0.021 (Context) | 0.655 (swapcontext) | 1.04x | 0.069 s, 3.5x |
| archive | 0.145 | 0.112 | 0.071 | 1.30x | 0.409 s, 3.2x |
| reflection | 0.338 | 0.246 (Describe) | 0.215 | 1.38x | |
| virtual_calls | 0.850 | 0.537 (Variant2) | 0.888 | 1.58x | |

Without a Boost library, in the same run: ecs 0.639 s (C++ 0.453), ecs_soa 0.379 (0.537),
particles 0.339 (0.319), plot_decimate 0.221 (0.726), math_scene 0.161 (GLM 0.302).

What changed:
- `fibers`: the x86-64 switch ends with an indirect jump instead of `ret` (after a stack switch
  `ret` missed the CPU's return predictor every time), and thread_locals in functions that may
  switch pass through an empty inline-assembly barrier instead of a call.
- `format`: floats with a precision (`{x:.2}`) are formatted exactly in integer arithmetic
  (`edax_fixed` in the runtime, rounded like printf; 3000 random values checked against printf)
  instead of glibc's `snprintf`.
- `archive`: numbers and texts are copied as blocks (`darray::append`, new), not pushed byte by
  byte; section sizes are patched with one copy.
- `shared_pointers`: `make` puts the counts and the value in one allocation.
- `hash_int`: `hash_map` compares 16 control bytes at once with `u8x16` and `mask.bits()` (new)
  instead of 8 with integer tricks.

What is left, and why:
- `reflection`: Edax's loop is the same instructions clang makes for the C++ version, and
  clang++ takes as long (0.355 s against GCC's 0.219 s for the same source). The difference is
  LLVM's against GCC's code for this loop on this CPU, not reflection.
- `virtual_calls`: Edax ties C++'s virtual functions. Boost.Variant2 stores the shapes by value and
  needs no pointer per shape; the Edax way to get that is an enum with payloads and `match`.
- `archive`: `std::archive` writes and checks a name hash per field, so changed structs still
  load; the other two write only values.
- `ecs`, `particles`: GCC vectorizes the 12-byte `vec3` columns better at the SSE2 baseline (see
  above; with `--cpu=x86_64_v3` Edax is ahead).
- `hash_int`: within noise of Boost's `unordered_flat_map` now; random lookups wait on memory.

## Results (spec 34, x86-64 baseline, GCC 13 `-O2` for C++)

Measured in a shared container (best of 5; the times vary by about 10%). Abseil and Boost were not
installed there, so the comparison is against libstdc++ only; the earlier table has them.

| Benchmark | Edax (s) | C++ std (s) | Edax / C++ | What changed |
|---|---|---|---|---|
| hash_int | 0.260 | 0.795 | 0.33x | |
| ecs | 0.565 | 0.386 | 1.46x | `vec3` columns: strided 12-byte elements, which LLVM vectorizes worse than GCC at the SSE2 baseline (clang++ -O2 takes 0.55 s; with `-march=x86-64-v3` 0.41 s). No overlap checks (span alias scopes) |
| ecs_soa | 0.302 | 0.451 | 0.67x | one column per component field (field-generating templates): every loop unit-stride, no overlap checks |
| ecs_world | 0.533 | EnTT 1.182 | 0.45x | `std::ecs` against EnTT 3.13 (views): queries 2-6x faster (archetype tables, the query is the lambda's parameter list), adding/removing components ~3.5x slower (a row moves to another table). Per phase: [ECS](../docs/design/stdlib/ecs/ecs.md) |
| hash_words | 0.077 | 0.154 | 0.50x | |
| particles | 0.135 | 0.247 | 0.55x | alias scopes for owned memory, conditional stores as selects: vectorized (was 1.37x) |
| plot_decimate | 0.278 | 0.879 | 0.32x | a column of an index-x series is a slice (1.4 ms per million points) |
| sort | 0.024 | 0.125 | 0.19x | radix sort for integers (was 1.12x) |
| sort_by_key | 0.006 | 0.038 | 0.16x | radix sort for integer keys (was 1.20x) |
| string_build | 0.014 | 0.017 | 0.82x | |
| text_parse | 0.116 | 0.163 | 0.72x | |
| tree_map | 0.594 | 1.647 | 0.36x | |
| vec_push_sum | 0.123 | 0.226 | 0.55x | |

With `--cpu=x86_64_v3` (AVX2), `particles` takes 0.11 s; g++ `-march=x86-64-v3` takes 0.32 s (it
doesn't vectorize the loop).
With `--cpu=x86_64_v3`, `ecs` takes 0.39 s; g++ `-march=x86-64-v3` takes 0.45 s.

## Results (v0.1 + std optimization, x86-64, GCC 14 for C++)

| Benchmark | Edax (s) | C++ (s) | Edax / fastest |
|---|---|---|---|
| hash_int | 0.235 | absl 0.226, boost 0.187, std 0.766 | 1.26x |
| hash_words | 0.058 | absl 0.056, boost 0.068, std 0.122 | 1.03x |
| sort | 0.183 | std 0.162 | 1.13x |
| sort_by_key | 0.035 | std 0.036 | 0.95x |
| string_build | 0.016 | std 0.020 | 0.83x |
| text_parse | 0.143 | std 0.195 | 0.73x |
| tree_map | 0.521 | absl 0.440, std 1.534 | 1.19x |
| vec_push_sum | 0.124 | std 0.268 | 0.46x |

Before the optimization pass: `hash_int` 1.90x, `string_build` 2.22x, `tree_map` 141x (a sorted
array), and `sort` was an O(n²) insertion sort.

Edax's maps are always seeded per process (hash-flooding resistance) and every access is
checked; the C++ versions do neither, so a small gap remains on `hash_int` and `tree_map`.
