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
- Every program prints a checksum; the runner fails if Edax and C++ disagree. A C++ file whose first
  line says `output: not compared` does the same kind of work by other means (the audio DSP), so
  only its time counts.
- A benchmark that says `needs: release_with_debug_info` (`trace_zones`, since plain release
  compiles tracing out) is built in that mode.
- A benchmark without a C++ file (`ui_layout`, `ui_nodes`, `render_graph`, `spirv_reflect`, `text_scan_blocks`, `graph_expressions`, `modeling_boolean`, `modeling_sdf_mesh`, `config_files`) has no ratio; it is there so `--compare` shows what a
  change elsewhere did to it.
- `compile/` holds the compiler's own benchmarks (Compiler-side): cold builds, an incremental
  rebuild, the size of a program and its start time. They run in the same table; their unit is
  seconds, binary_size's MB.
- `unchecked` and `switch` C++ versions do less than the Edax program (no overflow checks; a state
  machine written as code instead of read from data): shown, never counted as the fastest.
- The table is grouped by the sections of [BACKLOG.md](BACKLOG.md), each with its geometric mean.
  `--section <area>` runs one section; `--save` stores the times as a baseline (`baseline.json`) and
  `--compare` shows every benchmark against it and lists what got slower, so a fix aimed at one
  section shows what it did to the others.
- The table shows the best wall-clock time over `--runs`, Edax relative to the fastest C++, and a bar like a git diff: one green `+` per 15 % Edax is faster, one red `-` per 15 % slower (`--color auto|always|never`).
- [BACKLOG.md](BACKLOG.md) lists every benchmark with its status, and its Coverage section maps each
  language feature and std module to the benchmarks that time it.

Requirements: a C++20 compiler; optionally `libabsl-dev`, `libboost-dev`, `libjpeg-dev`, `zlib1g-dev`, `libyaml-dev`, EnTT (`libentt-dev`) and GLM
(`libglm-dev`); for the last two, `EDAX_BENCH_INCLUDE` can name folders that have `entt/entt.hpp` and
`glm/glm.hpp` instead.

| Benchmark | Workload |
|---|---|
| `hash_int` | `hash_map<u64, u64>`: 2M inserts, 4M lookups (half hits), 1M removes |
| `hash_words` | `hash_map<string, u32>`: count 2M words drawn from 50k distinct ones |
| `hash_text_lengths` | `std::hash` of text: 20M keys of 8 bytes, 8M of 24 and 2M of 200 (C++: `std::hash<std::string_view>`, another hash function: output not compared) |
| `small_vector` | 200k lists of 0–12 `u32` (most within 8), built and summed, 20 rounds; Edax: an inline-storage list written in the benchmark (C++: `std::vector`, `boost::container::small_vector<_, 8>`, `absl::InlinedVector<_, 8>`) |
| `small_list_growth` | 3M times a `darray` of 0–39 and one of 0–12 numbers pushed one by one from empty; 1M numbers pushed onto 50,000 lists that stay alive, 10 times (C++: `std::vector`) |
| `deque_queue` | 30M pushes at the back, 2 of 3 followed by a pop at the front; Edax: a growable ring on a `darray` (C++: `std::deque`, `boost::circular_buffer_space_optimized`) |
| `priority_queue` | Dijkstra on a 1000x1000 grid, weights 1–9, lazy deletion; Edax: a binary heap on a `darray` (C++: `std::priority_queue`, `boost::heap::d_ary_heap` with 4 children) |
| `flat_map` | a sorted-array map: 30k random inserts, 10M lookups (half hits); Edax: two `darray`s with binary search (C++: the same on `std::vector` with `std::lower_bound`; `boost::container::flat_map`) |
| `hash_set_strings` | 2M words from 100k distinct ones deduplicated (Edax: `hash_map<string, u8>`; C++: `std::unordered_set`, `absl::flat_hash_set`, `boost::unordered_flat_set`) |
| `hash_map_erase` | `hash_map<u64, u64>`: 5M inserts, each erasing the key from 100k steps before, plus a lookup per step (C++: `std::unordered_map`, Abseil, Boost) |
| `hash_map_big_values` | `hash_map<u64, 128-byte record>`: 500k inserts, 4M lookups (half hits) (C++: `std::unordered_map`, Abseil, Boost) |
| `bitset_sieve` | `std::bitset<1 << 22>`: the sieve of Eratosthenes 30 times, 10M random tests (C++: `std::bitset`, `boost::dynamic_bitset`) |
| `stable_sort_records` | `darray::sort_by_key` of 2M 32-byte records by a key with 1000 values, 3 times (C++: `std::stable_sort`, `boost::sort::spinsort`) |
| `top_k` | the 100 largest of 10M, 5 times; Edax: `darray::partial_sort_by` (C++: `std::nth_element`; `partial`: `std::partial_sort`) |
| `select_median` | the median of 2M numbers, 20 times (`darray::select_nth`), and the record with the median key among 1M, 10 times (`select_nth_by`) (C++: `std::nth_element`) |
| `binary_search` | 5M lower-bound searches in 1M sorted `u32`; Edax: branch-free search written in the benchmark (C++: `std::lower_bound`) |
| `set_operations` | union and intersection of two sorted arrays of 5M, 4 times; Edax: merges written in the benchmark (C++: `std::set_union`, `std::set_intersection`) |
| `handles` | `std::handle_pool`: 1M inserts, half removed, 500k more, 10M lookups (a third stale) (C++: a slot map written by hand) |
| `lru_cache` | an LRU cache of 100k over 300k keys, 10M accesses; Edax: `hash_map` plus a list in arrays (C++: `std::list` + `std::unordered_map`; `boost::intrusive::list` + `boost::unordered_flat_map`) |
| `gap_buffer` | 5M inserts and 1M deletes at a wandering cursor, the same gap buffer in both languages |
| `wide_integers` | 40M products of two u64 in a u128 (checked), 6M u128 divisions and remainders, 20M steps of a 64.64 fixed-point filter in i128 (C++: unsigned __int128 (no checks)) |
| `explicit_overflow` | std::checked_add/mul with `?`, std::saturating_add/sub/mul on 16-bit samples, wrapping operators in a hash; 1M values, 60 passes (C++: __builtin_*_overflow, clamping) |
| `cast_conversions` | cast::saturate, cast::checked, cast::truncate, cast::round and widening over 1M values, 60 passes (C++: std::clamp, static_cast) |
| `bit_casts` | std::bit_cast between floats, integers and an RGBA struct, 4M values, 20 passes (C++: std::bit_cast) |
| `text_chars` | str::chars of 2 MB of mixed UTF-8, each char in a class by a match over char ranges, cast::checked<char>, 40 passes (C++: UTF-8 decoded by hand) |
| `match_on_text` | a match over 40 texts, 200k names looked up 40 times (C++: std::unordered_map, an if chain) |
| `nested_patterns` | tuple, struct, range and guard patterns over 2M payload events, `is` with a guard, 25 passes (C++: std::variant, get_if) |
| `unions` | 4M unions of u32, f32 and four bytes written and read by a tag, 20 passes (C++: a C++ union) |
| `packed_structs` | 3M packed 14-byte records changed in place, copied to a 32-byte aligned struct, 20 passes (C++: __attribute__((packed)), alignas) |
| `inline_functions` | std::inline_function with 32 bytes of captures: 20M calls, 2M replaced (C++: std::function) |
| `dispatch_hints` | @std::dispatch_hint on 160M interface calls, nine tenths of one type (C++: virtual calls, a typeid compare by hand) |
| `interface_queries` | cast::dynamic from one interface to two others, 200k objects of four types, 25 passes (C++: dynamic_cast across bases) |
| `interface_templates` | an interface template with default methods, called through source<u64>& (C++: a class template with virtual functions) |
| `associated_types` | a filter over a map over a source, generic over `type element`, 200M elements (C++: templates with nested using) |
| `operator_interfaces` | bezier curves constrained on std::addable and std::multipliable over f32, a vector and a distinct type; `implement` of an interface; 40M evaluations (C++: C++20 concepts) |
| `checked_distinct_types` | 100M casts to two distinct types with a check (C++: classes whose constructors test) |
| `value_packs` | tensor<f32, 16, 24, 32> indexed by walking `usize... N`, a 3D blur, 6000 rounds (C++: a template over size_t...) |
| `call_site_parameters` | 100M calls with `compile_time` and `implicit std::call_site` parameters (C++: std::source_location) |
| `singletons` | 40M calls of free functions changing the fields of two singletons (C++: namespace-scope objects) |
| `boxed_generators` | a recursive generator over a tree of 111111 nodes, std::boxed_generator per node, 50 walks (C++: C++20 coroutines) |
| `run_time_checks` | `run_time check` with formatted messages in small accessors of a tile grid, 117M calls (C++: if and abort) |
| `annotated_functions` | 60M calls of functions with a `wrap` annotation, a `generate`d validator over 20M structs (C++: written out by hand) |
| `simd_multiversion` | @std::simd::multiversion with std::simd::blocks: a gain and an integer sum over 4096 values, 200k times (C++: target_clones) |
| `float_modes` | @std::float_mode: sum, dot product and variance of 1M f32 reordered, 300 rounds (C++: -fassociative-math per function) |
| `float_methods` | floor, ceil, trunc, min, max, clamp, abs, sqrt, copysign, is_finite over 1M f32, 40 rounds; 40M mul_add (C++: <cmath>) |
| `view_structs` | a tokenizer in a view struct handing out tokens that borrow the text, 14 MB, 8 passes (C++: std::string_view) |
| `mutable_captures` | two lambdas with `[mut state = ...]` over 100M samples, retain with a counting predicate (C++: mutable lambdas) |
| `tuple_references` | a method returning a tuple of two field references, `for (auto (a, b) : list)` over 1M tuples, 60 passes (C++: std::tuple of references, structured bindings) |
| `derive_ordered` | @std::derive::ordered on a four-field struct: 20M compares, a sort of 1M, tree_map keys (C++: a defaulted operator<=>) |
| `loop_forms` | inclusive ranges, nested loops with break and continue, while, a darray walked by reference and taken apart by `move` (C++: for, while) |
| `take_and_replace` | std::take, std::replace and std::swap on fields, 20M operations (C++: std::exchange, std::swap) |
| `prefetch_lookups` | darray::prefetch: 24M scattered reads from 128 MB (C++: __builtin_prefetch) |
| `consuming_methods` | a builder moved through five `move` methods 10M times, 20M @std::must_consume tickets (C++: rvalue-qualified methods) |
| `list_literals` | arrays, spans and SIMD vectors written as lists of run-time values, 30M times (C++: std::array, SSE) |
| `any_references` | std::any_ref and std::any_mut through a table of function pointers, 60M times (C++: void* with a type_info) |
| `enum_names` | std::meta::name_of 24M times and from_name 6M times over an enum of 24 keys (C++: a switch, a chain of compares) |
| `runtime_type_info` | std::meta::find_type, field by name, writing through the offset, 40M times (C++: a table written by hand) |
| `command_registry` | std::meta::functions_with: 20M texts matched against 12 annotated functions and the function called (C++: a table of names and function pointers) |
| `text_replace` | str::replace, replace_first, count and rfind on 100k paths and a 4 MB text, 20 rounds (C++: std::string::find in a loop) |
| `stable_hash` | std::stable_hash: 60M steps, 4M names, a 16 MB buffer (C++: FNV-1a by hand) |
| `retire_queue` | std::retire_queue: 10M values of a class with a destructor, 2000 a frame, freed three frames later (C++: std::deque) |
| `generic_containers_user_types` | 500k objects of a class with a destructor and a `clone()` pushed, moved into a `hash_map`, taken out, cloned and dropped, 6 rounds (C++: `std::vector`, `std::unordered_map`) |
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
| `serialize_yaml` | `std::serialize::yaml`: a scene of 20,000 entities saved as YAML text and loaded back, 5 times (C++: libyaml with its tree of nodes; by hand for this one shape, without a tree). |
| `serialize_binary` | `std::serialize::binary`: 100,000 items saved with one call per field, in a section and a list, and loaded back, 5 times (C++: the same format by hand) |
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
| `arena_alloc` | 1M strings of 8 to 64 bytes copied into a std::arena (std::string_with<std::arena_allocator>) per round, summed, then the arena reset: 20 rounds. (C++: `cpp/arena_alloc.cpp`) |
| `asset_load` | std::asset: 300 meshes (3000 vertex floats and 3000 indices each), 300 materials and 300 props that reference one of each are written by one registry, then a fresh registry loads every prop and resolves its mesh and material 5 times. The checksum is computed from the loaded values. (C++: `cpp/asset_load.cpp`) |
| `atomic_counter` | 4 threads adding 5M each to one shared std::atomic (contended), then to one counter each on its own cache line (std::cache_aligned), summed. (C++: `cpp/atomic_counter.cpp`) |
| `atomic_compare_exchange` | 4 threads adding 1..2M each to one std::atomic with a `compare_exchange_weak` loop, then 2M `exchange` each through one slot (C++: `std::atomic`) |
| `auto_vectorize` | Plain loops a compiler should vectorize: scale-and-add, clamp, min/max and a sum of squares over 4M i32, 50 passes, written as ordinary indexed loops. (C++: `cpp/auto_vectorize.cpp`, `cpp/auto_vectorize.unchecked.cpp`) |
| `bounds_checks_cost` | Indexing in hot loops with Edax's bounds checks on (the default): a 3-tap filter and a gather through an index array over 4M floats, 50 passes. C++: operator[] (no checks) and vector::at. (C++: `cpp/bounds_checks_cost.at.cpp`, `cpp/bounds_checks_cost.cpp`) |
| `bvh_build_and_query` | A bounding volume hierarchy over 100k random triangles (median split on the longest axis, 4 triangles per leaf), built 3 times, then 200k rays traced to their nearest hit with std::math::intersect_triangle. Edax's std has no BVH, so it is written here. (C++: `cpp/bvh_build_and_query.cpp`) |
| `case_convert` | ASCII to-lower of 64 MB of mixed-case text, 10 times. Edax's std has no case conversion yet, so it is a loop written here. (C++: `cpp/case_convert.cpp`, `cpp/case_convert.tolower.cpp`) |
| `closures_capture` | 1000 lambdas each capturing 64 bytes (a std::array of 8 u64) stored as std::function and called 20k times each; the call reads the whole capture. (C++: `cpp/closures_capture.cpp`, `cpp/closures_capture.move_only.cpp`) |
| `collision_broadphase` | Sweep and prune on x: 100k boxes sorted by their left edge, overlapping pairs counted, 20 frames with every box moving a little. (C++: `cpp/collision_broadphase.cpp`) |
| `color_convert` | Colour space conversion of 8M RGBA8 pixels with a gamma-2 curve (linear = c², back with a square root, so every step is exactly rounded in both languages), and the same through 256- and 4096-entry tables; 5 times. (C++: `cpp/color_convert.cpp`) |
| `compile_time_tables` | A CRC-32 table built at compile time (a compile_time function) used to checksum 256 MB; C++ builds its table with constexpr. Measures the table's use, and that building it costs nothing at run time. (C++: `cpp/compile_time_tables.cpp`) |
| `condition_variable_pingpong` | Wake-up latency: two threads hand a turn back and forth 100k times through a std::mutex and a std::condition. (C++: `cpp/condition_variable_pingpong.cpp`) |
| `coroutine_pipeline` | Generators chained like a pipeline: numbers -> keep the even ones -> squared -> the first 10M, summed. Each stage takes the one before by value (a template: every generator has its own type). (C++: `cpp/coroutine_pipeline.cpp`) |
| `directory_walk` | A tree of 20 x 20 directories with 25 files each (10k files) made once, then walked whole with std::filesystem::walk 30 times: files counted, name lengths summed. (C++: `cpp/directory_walk.cpp`) |
| `easing_curves` | std::math::ease: the polynomial and back/bounce curves at 10M points each, summed. (C++: `cpp/easing_curves.cpp`) |
| `ecs_queries_mixed` | std::ecs queries over 2 to 5 components with sparse matches: 1M entities spread over 12 archetypes (combinations of 6 component types), 100 frames of four systems, one of them with a `without` filter. The checksum sums integers, so it doesn't depend on the order entities are visited. (C++: `cpp/ecs_queries_mixed.cpp`, `cpp/ecs_queries_mixed.entt.cpp`) |
| `ecs_structural_changes` | std::ecs structural changes every frame: 100k entities; each of 100 frames gives a burning component to 10k of them and takes it from 10k others, destroys 2k and spawns 2k new ones, then runs one system over the burning entities and one over everything that moves. (C++: `cpp/ecs_structural_changes.cpp`, `cpp/ecs_structural_changes.entt.cpp`) |
| `effects_chain` | std::audio effects in a chain on 120 seconds of 48 kHz stereo noise, 256 frames at a time: a low pass, a compressor, a delay, a reverb and a limiter. (C++: `cpp/effects_chain.cpp`) |
| `env_and_time` | The monotonic clock: std::time::instant::now() 20M times; prints how many readings went forward or stayed (all of them), not the times. (C++: `cpp/env_and_time.cpp`) |
| `event_queue_deferred` | std::event::router: 200 frames of 10k events of two types posted on the main thread and delivered once a frame to three inboxes (two for damage, one for heals); then 2 threads posting 500k events each through posters into a second router while the main thread delivers and drains (its inbox holds all 1M, so none is ever dropped). (C++: `cpp/event_queue_deferred.cpp`, `cpp/event_queue_deferred.entt.cpp`) |
| `fft` | An iterative radix-2 complex FFT of 4096 points (f64), forward then inverse, 2000 times on the same signal. std has no FFT, so it is written here, as in the C++ version. (C++: `cpp/fft.cpp`) |
| `fiber_scheduler` | 10k std::fibers, each suspending 100 times, resumed round-robin by a simple scheduler (1M switches each way). (C++: `cpp/fiber_scheduler.boost.cpp`, `cpp/fiber_scheduler.cpp`) |
| `file_read_big` | A 64 MB file written once, then read whole with std::filesystem::read_bytes 8 times (from the page cache) and summed. (C++: `cpp/file_read_big.cpp`, `cpp/file_read_big.ifstream.cpp`) |
| `file_write_many` | 10k files of 1 KB written into a new directory, read back and removed, 3 times. (C++: `cpp/file_write_many.cpp`) |
| `frame_simulation` | A game frame, 60 times: std::ecs moves 200k objects, a turning camera's std::math frustum culls them, the visible ones are sorted by material and then id, and draw commands are recorded with a state change whenever the material changes. (C++: `cpp/frame_simulation.cpp`) |
| `frustum_culling` | std::math::intersects(frustum, aabb): 1M boxes against a camera's frustum, 50 frames with the camera turning. (C++: `cpp/frustum_culling.cpp`) |
| `fsm_dispatch` | std::fsm::machine: one data machine of 6 states (idle, walk, run, attack, hurt, dead) and 11 transitions over 4 values, run by 10k creatures for 500 steps; each step sets a creature's values and takes the transition the machine chooses. (C++: `cpp/fsm_dispatch.cpp`, `cpp/fsm_dispatch.switch.cpp`) |
| `generic_math` | A small generic vector library (one template for any element type and size) used for 2M normalize, dot and cross products on 3-vectors of f32 and f64, 20 rounds. (C++: `cpp/generic_math.cpp`) |
| `image_encode_png` | std::image::encode_png of a 1920x1080 RGBA8 picture (smooth gradients with some noise), 5 times, each decoded back to check it; prints the pixel checksum (encoders differ in their bytes). (C++: `cpp/image_encode_png.libpng.cpp`, `cpp/image_encode_png.stb.cpp`) |
| `image_resize` | A 1920x1080 RGBA8 picture scaled to 1280x720 and to 2560x1440 with bilinear filtering (fixed point, 8 bits of fraction), 5 times each. Edax's std has no resize yet, so it is written here. (C++: `cpp/image_resize.cpp`) |
| `interface_static_dispatch` | Generic code over an interface, resolved at compile time: a template taking any `shape` sums areas of 1M values of each concrete type (no table lookups), 50 passes. (C++: `cpp/interface_static_dispatch.cpp`) |
| `matrix_multiply` | std::math::mat4: 500k pairs of 4x4 matrices multiplied, 20 passes; then a 256x256 f32 matrix product written as loops, 4 times. The checksum is from the diagonals. (C++: `cpp/matrix_multiply.cpp`, `cpp/matrix_multiply.glm.cpp`) |
| `mesh_processing` | Smooth vertex normals of a 1000x1000 height-field grid (2M triangles): face normals with std::math::cross added to their corners, then normalized; 5 times. (C++: `cpp/mesh_processing.cpp`) |
| `mixer_voices` | std::audio::mixer, offline: 64 looping mono voices at different pitches (so each is resampled), volumes and pans, mixed to stereo for 60 seconds of 48 kHz audio. (C++: `cpp/mixer_voices.cpp`) |
| `mmap_read` | A 64 MB file mapped into memory with std::filesystem::map (no copy) and summed 8 times. (C++: `cpp/mmap_read.cpp`) |
| `move_heavy` | 1M heap strings (40 bytes) moved from one std::darray to another 20 times, reversed every other time: moves must cost a few words, not a copy. (C++: `cpp/move_heavy.cpp`) |
| `mpmc_queue` | std::channel with 3 producers and 3 consumers: 6M numbers through a bounded channel of 1024. (C++: `cpp/mpmc_queue.boost.cpp`, `cpp/mpmc_queue.cpp`) |
| `noise_generation` | std::math::noise::perlin over a 1024x1024 grid of 2D points, 8 frames (seeds); summed. (C++: `cpp/noise_generation.cpp`) |
| `number_format` | 300k doubles formatted in their shortest round-trip form and 300k integers in decimal and hex, into one string; the checksum is its length and a hash of its bytes. (C++: `cpp/number_format.cpp`) |
| `number_parse` | 4M integers and 4M decimals (3 places) parsed from text with std::str::parse. (C++: `cpp/number_parse.cpp`, `cpp/number_parse.strtod.cpp`) |
| `optional_chains` | Lookups that may fail, chained through std::option: 10M chains of three steps (an index, a table entry, a parse of its value), each step able to give none. (C++: `cpp/optional_chains.and_then.cpp`, `cpp/optional_chains.cpp`) |
| `overflow_checks_cost` | Integer-heavy code with Edax's overflow checks (the default): Collatz chain lengths for 1 to 3M and a polynomial hash of the results. C++: plain arithmetic (unchecked) and __builtin_*_overflow. (C++: `cpp/overflow_checks_cost.cpp`, `cpp/overflow_checks_cost.unchecked.cpp`) |
| `pack_unpack` | std::math::pack: 10M colours to unorm8 and back, and 10M 2D values to snorm16 and back. (C++: `cpp/pack_unpack.cpp`) |
| `parallel_for` | std::thread_pool::for_chunks over 64M floats (one worker per CPU): an update x = x * 0.999 + 0.001 in place, 30 passes, then a sequential sum. (C++: `cpp/parallel_for.cpp`, `cpp/parallel_for.openmp.cpp`) |
| `parallel_reduce` | std::thread_pool::reduce_chunks over 100M i64: sum, minimum and maximum together, 10 times. (C++: `cpp/parallel_reduce.cpp`, `cpp/parallel_reduce.openmp.cpp`) |
| `parallel_sort` | std::parallel::sort of 20M u32 on a pool with one worker per CPU, 3 times on fresh data. (C++: `cpp/parallel_sort.cpp`, `cpp/parallel_sort.sequential.cpp`) |
| `pattern_match_dense` | A bytecode interpreter: a match over 12 instructions (an enum with payloads) running a loop of 100k iterations 30 times (about 57M instructions). (C++: `cpp/pattern_match_dense.cpp`) |
| `pool_alloc` | Fixed-size 64-byte objects: 10k live, 10M times one freed and a new one made in its place, in random order. Edax's std has no pool allocator, so these are std::unique_ptr on the global heap. (C++: `cpp/pool_alloc.boost.cpp`, `cpp/pool_alloc.cpp`) |
| `process_spawn` | /bin/true started and waited for 1000 times with std::process::command. (C++: `cpp/process_spawn.cpp`) |
| `qoi_encode_decode` | std::image::encode_qoi and decode_qoi of a 1920x1080 RGBA8 picture, 10 times; QOI's bytes are fixed by the format, so both the file and the pixels are checked. (C++: `cpp/qoi_encode_decode.cpp`) |
| `quaternion_slerp` | std::math::slerp and nlerp between 1M pairs of unit quaternions at 4 times each, and rotating a vector by the result. (C++: `cpp/quaternion_slerp.cpp`) |
| `ray_triangle` | std::math::intersect_triangle: 2000 rays against a mesh of 20k triangles (every pair tested), the nearest hit per ray summed. (C++: `cpp/ray_triangle.cpp`) |
| `recursion` | Call overhead: naive Fibonacci of 32, Ackermann(2, n) for n below 300 and (3, 8), and a recursive walk of a perfect binary tree described by its depth. (C++: `cpp/recursion.cpp`) |
| `rw_lock` | std::rw_mutex around a hash_map: 3 reader threads doing 2M lookups each while one writer inserts 200k entries (read-heavy). Prints only what doesn't depend on timing. (C++: `cpp/rw_lock.boost.cpp`, `cpp/rw_lock.cpp`) |
| `scene_graph_update` | A transform hierarchy of 100k nodes (each node's parent comes before it; a new root every 1000): 100 frames of turning 1000 nodes a little and then computing every node's world position, rotation and scale from its parent's, with std::math quaternions. (C++: `cpp/scene_graph_update.cpp`) |
| `simd_explicit` | Explicit SIMD with f32x4: saxpy and a dot product over 4M floats, 200 passes. C++: GCC vector extensions (the same 4-wide code) and a plain loop at -O2. (C++: `cpp/simd_explicit.cpp`, `cpp/simd_explicit.vector.cpp`) |
| `spatial_audio` | std::audio::mixer in 3-D, offline: 48 looping voices on emitters circling the listener (distance falloff, panning, Doppler, air), moved 50 times a second for 30 seconds of 48 kHz stereo. (C++: `cpp/spatial_audio.cpp`) |
| `string_find` | Substring search: every occurrence of three needles (4, 9 and 17 bytes, cut from the text) in 64 MB of text from a small alphabet, with std::str::find from the last match on. (C++: `cpp/string_find.bmh.cpp`, `cpp/string_find.cpp`) |
| `string_split_join` | 1M CSV lines of 8 fields split at ',' (std::str::split) and joined again with ';' into one string, 3 times. (C++: `cpp/string_split_join.boost.cpp`, `cpp/string_split_join.cpp`) |
| `synth_oscillators` | std::audio::synth_voice rendered offline: 1600 notes of 0.25 s, cycling through sine, square, saw and triangle, each with a detuned second oscillator, a resonant low pass and an envelope. (C++: `cpp/synth_oscillators.cpp`) |
| `task_graph` | A frame's job graph on std::thread_pool: 16 independent jobs, then 4 jobs that each wait for 4 of those, then one that joins them; 5000 frames. Each job sums a slice of a shared table. (C++: `cpp/task_graph.cpp`) |
| `thread_spawn` | Starting and joining 20k threads, each returning a number. (C++: `cpp/thread_spawn.cpp`) |
| `ui_layout` | std::ui::immediate without a window: 30 frames of 4 windows holding 2500 widgets in rows (text, buttons, checkboxes, sliders: 10k widgets a frame), laid out and drawn into the draw list. There is no C++ version: it is here so that changes elsewhere show up in std::ui's time. |
| `unique_ptr_tree` | A complete binary tree of 2^20 nodes owned through std::unique_ptr: built recursively, summed, destroyed; 5 times. (C++: `cpp/unique_ptr_tree.cpp`) |
| `utf8_decode` | UTF-8: 16 MB of mixed text (ASCII, 2-, 3- and 4-byte characters) decoded to code points and validated, 10 times. Edax's std has no UTF-8 decoder over bytes yet, so it is written here. (C++: `cpp/utf8_decode.cpp`) |
| `variant_calls` | 1M shapes of three kinds stored by value as an enum with payloads, in random order: 100 passes summing their area with a match (the by-value counterpart of virtual_calls). (C++: `cpp/variant_calls.boost.cpp`, `cpp/variant_calls.std.cpp`) |
| `wav_qoa_codecs` | std::audio's WAV (16-bit, dithered) and QOA encoders and decoders, 3 times on 30 seconds of 48 kHz stereo: a triangle wave with noise. (C++: `cpp/wav_qoa_codecs.cpp`) |
| `weak_pointers` | A cache of std::weak_ptr to 100k std::shared_ptr values: 10M lookups through lock(), while one value in 50 is replaced every 1000 lookups (so some lookups find it gone). (C++: `cpp/weak_pointers.cpp`) |
| `compile_hello` | cold debug build of `compile/hello.ed` (empty caches) against `g++ -O0` of `compile/hello.cpp` |
| `compile_template_heavy` | cold debug build of `compile/template_heavy.ed`: 40 struct types through a generic holder, `darray`, `hash_map`, `sort_by` and a generic function (C++: the same with `std::vector`, `std::unordered_map`, `std::stable_sort`, `g++ -O0`) |
| `compile_std_only` | `edaxc check compile/std_only.ed`, which imports most of std and uses nothing (Edax only) |
| `incremental_rebuild` | a generated program of 100 modules built once, one module changed, built again with the same caches (C++: 100 translation units; the changed one compiled again and everything linked, as make does) |
| `binary_size` | the size in MB of `compile/hello` built in release mode (C++: `g++ -O2`) |
| `startup_time` | 200 starts of `compile/empty` (C++: `compile/empty.cpp`) |
| `bit_builtins` | The bit builtins on 50M values: count_ones, leading_zeros, trailing_zeros, rotate_left and rotate_right, as a hash would use them. (C++: `cpp/bit_builtins.cpp`) |
| `c_library_calls` | std::c_library: libm loaded at run time, 30M calls each of cos and hypot through the function pointers it hands out. (C++: `cpp/c_library_calls.cpp`) |
| `class_inheritance` | Classes with inheritance: 1M objects of three classes, two levels deep (shape, then circle and polygon, then square under polygon), behind unique_ptr<shape>. 40 passes of a virtual call, a base method that calls a virtual one, an override that calls its base, and cast::dynamic. (C++: `cpp/class_inheritance.cpp`) |
| `darray_ops` | std::darray beyond push and index: retain, insert and remove in the middle, swap_remove, append, contains, truncate and resize, and drain, on arrays of 100k to 2M u32. (C++: `cpp/darray_ops.cpp`) |
| `decode_jpeg` | std::image::decode: a 1920x1080 JPEG (4:2:0, from bench/data/make_data.sh) decoded to RGBA8, 20 times. Decoders differ in their inverse DCT and upsampling, so only the time is compared. (C++: `cpp/decode_jpeg.libjpeg.cpp`, `cpp/decode_jpeg.stb.cpp`) |
| `depth_pyramid` | std::geometry::depth_pyramid: the farthest-depth mip chain of a 1920x1080 depth buffer (for occlusion culling), built 30 times. (C++: `cpp/depth_pyramid.cpp`) |
| `derive_hash` | @std::derive::hashable: a struct key (two u32 and a short string) hashed from its fields, as a hash_map key: 500k inserts and 2M lookups (half of them misses). (C++: `cpp/derive_hash.boost.cpp`, `cpp/derive_hash.cpp`) |
| `destructors_raii` | Destructors: 100M objects made and dropped in a loop, each destructor adding to a global, and a darray of 1M of them filled and cleared 30 times. (C++: `cpp/destructors_raii.cpp`) |
| `distinct_types` | Distinct types (`distinct type meters = f32` with derived arithmetic): 20k falling bodies with heights in meters and speeds in meters per second, 20000 steps of one millisecond each. They should cost nothing over plain f32. (C++: `cpp/distinct_types.cpp`) |
| `enum_payloads` | Enums with payloads: a program of 4M instructions (a number, a pair, a name, or one of three operators) for a little stack machine, built once and matched by alternative 10 times. (C++: `cpp/enum_payloads.cpp`) |
| `extern_c_calls` | Calling C: 5M atol calls on numbers in one buffer, 10M memcmp calls on 24-byte records and 10M strlen calls, all through `extern(c)` declarations of libc's functions. (C++: `cpp/extern_c_calls.cpp`) |
| `float128` | f128 (quad precision, done in software): 3M terms of the sum of 1/k^2 and of a sqrt, and the difference from pi^2/6. (C++: `cpp/float128.cpp`) |
| `font_raster` | std::text::font: the 62 letters and digits of DM Sans rendered as signed distance fields at 16, 24, 32 and 48 pixels, 5 times, plus the advance and kerning of every pair of them. The two distance field algorithms differ, so only the time is compared. (C++: `cpp/font_raster.stb.cpp`) |
| `format_custom` | Formatting user types: 300k f-strings with a type that formats itself (std::formattable), a struct formatted by @std::derive::formattable, and numbers with width, precision and hex. (C++: `cpp/format_custom.cpp`) |
| `function_pointers` | std::fn_ptr: a table of 8 functions (lambdas without captures), 100M calls through it, the entry picked by the running value. (C++: `cpp/function_pointers.cpp`) |
| `hash_map_iterate` | hash_map<u64, u64> of 1M entries: 20 walks over entries(), 3 clones, and clear and refill. (C++: `cpp/hash_map_iterate.absl.cpp`, `cpp/hash_map_iterate.boost.cpp`, `cpp/hash_map_iterate.std.cpp`) |
| `integer_division` | Integer division: 40M signed divisions and remainders by changing divisors (Edax checks for a zero divisor and i64::min / -1), and by the constants 7, 10 and 1000. (C++: `cpp/integer_division.cpp`) |
| `operator_overloading` | User types with operators: a complex number (+, *, a method for the squared length) drawing a 1200x800 Mandelbrot (up to 500 steps) set, and a 16.16 fixed-point number (+, -, *, <=>) summing a series. (C++: `cpp/operator_overloading.cpp`) |
| `option_niches` | Options that fit in their value's niche: 2M option<unique_ptr<node>> (8 bytes, null is none), half of them empty, and 4M option<nonzero<u32>> (4 bytes), filled, emptied and summed 20 times. (C++: `cpp/option_niches.cpp`, `cpp/option_niches.unique_ptr.cpp`) |
| `parallel_algorithms` | std::parallel on a thread pool of every core: transform of 10M i64, find, any and all, and a sort_by_key, 5 rounds. (C++: `cpp/parallel_algorithms.cpp`) |
| `parameter_packs` | Parameter packs: a variadic template that mixes a hash from values of different types, expanded with `for compile_time` over the pack, called 20M times with 4 and with 6 values. (C++: `cpp/parameter_packs.cpp`) |
| `path_ops` | std::filesystem::path: 300k paths joined from parts with `/` (some with `.` and `..`), then their parent, file name, stem and extension, a changed extension and the normalized form. (C++: `cpp/path_ops.cpp`) |
| `path_normalize` | std::filesystem::path: 600k paths with `.`, `..` and doubled separators, `normalized()` and `file_name()` (C++: `lexically_normal`, `filename`) |
| `raw_pointers` | Raw pointers in `unsafe`: 50 passes over 4M u32 through std::raw_ptr (read with offset, write through a second pointer), and a strided gather. (C++: `cpp/raw_pointers.cpp`) |
| `render_graph` | std::graphics::graph: 30000 frames of a render graph of 30 to 36 passes (a shadow pass, chains of compute passes on mip levels, a history texture, a tonemap to the swapchain), compiled into barriers and memory aliasing and then run. The shape changes every frame, so nothing is reused. There is no C++ version: it is here so that changes elsewhere show up in its time. |
| `resumable_await` | Resumable functions: 1000 workers, each awaiting 20000 countdowns (0 to 2 polls of waiting each) and summing their values, polled round-robin until all are done. They are kept as std::boxed_awaitable (on the heap, like a C++ coroutine frame). (C++: `cpp/resumable_await.cpp`) |
| `small_floats` | Small floats: dot products of 1M f16 pairs (each product rounded to f16, summed in f32) 20 times, and 20M f8e4m3 and f8e5m2 round trips from f32. (C++: `cpp/small_floats.cpp`) |
| `small_strings` | Short strings (std::string keeps up to 23 bytes inline): 5M strings of 1 to 22 letters built a character at a time, compared with the previous one, cloned and dropped. (C++: `cpp/small_strings.cpp`) |
| `sort_strings` | Sorting 1M std::string of 3 to 14 letters (all kept inline: std::string holds up to 23 bytes in place), 3 times, then a sort_by on their lengths. (C++: `cpp/sort_strings.cpp`) |
| `span_slicing` | Spans: a divide-and-conquer sum over 4M u32 that halves its span with split_at down to 16 elements, and sums of 8-element windows taken with slice, 50 rounds each. (C++: `cpp/span_slicing.cpp`) |
| `spirv_reflect` | std::graphics::spirv: std::ui's two Vulkan shaders read and reflected at run time 50k times (module::read and its reflection: entry, stage, inputs, blocks). There is no C++ version: it is here so that changes elsewhere show up in its time. |
| `string_ops` | std::str methods on 200k CSV-like lines: split into lines and fields, trim, starts_with, ends_with, contains, find, slice, parse<i64>, comparison, and the lines rebuilt with push_str. (C++: `cpp/string_ops.cpp`) |
| `thread_locals_globals` | Thread-local and global variables: 4 threads, each making 60M calls of a function that changes two thread_local variables and reads a static one, plus a relaxed atomic add every 1000 calls. (C++: `cpp/thread_locals_globals.cpp`) |
| `time_zones_civil` | std::time: 2M instants turned into civil time in Europe/Oslo (from the system's tz database), in America/New_York and in UTC, and whether Oslo has daylight saving time then. (C++: `cpp/time_zones_civil.cpp`) |
| `trace_zones` | std::trace: 5M zones (a named zone around a small function, two levels deep) recorded while tracing is on, collected into a capture every 8192 steps (the default ring holds 65536 records); then 5M more while it is off. Plain release builds compile tracing out, so this one needs: release_with_debug_info (the profiling mode). (C++: `cpp/trace_zones.cpp`) |
| `tuples_destructure` | Tuples: 30M calls of a function returning a (u64, u64, u32) tuple, taken apart at the call; then 2M (u32, u32) pairs in a darray, destructured in a loop 20 times. (C++: `cpp/tuples_destructure.cpp`) |
| `ui_nodes` | std::ui::nodes without a window: 30 frames of a node editor with 300 nodes (an input, an output and a slider each) linked in a chain, laid out and drawn into the draw list. There is no C++ version: it is here so that changes elsewhere show up in its time. |
| `uuid_ops` | std::uuid: 500k name-based (SHA-1, version 5) UUIDs, each written as text and parsed back, plus 500k random ones (only their version is counted). (C++: `cpp/uuid_ops.boost.cpp`) |
| `versioned_reads` | std::versioned: 2 reader threads taking the current version 5M times each and reading from it, while the main thread publishes 20000 new versions of a 64-entry table. (C++: `cpp/versioned_reads.cpp`, `cpp/versioned_reads.mutex.cpp`) |
| `zlib_inflate` | std::image::inflate_zlib: 24 MB of word-like text compressed with zlib (10 MB, from bench/data/make_data.sh) inflated 5 times, with an FNV-1a hash of the output. (C++: `cpp/zlib_inflate.zlib.cpp`) |
| `compile_time_eval` | cold debug build of `compile/time_eval.ed`, which computes a prime sieve, 4096 xorshift values and a CRC table at compile time (C++: the same with constexpr, `g++ -O0`) |

The `ecs` row's gap to g++ (loops over `vec3` columns) depends on the size of the data: with 4096
entities, where the arrays stay in the cache, the same three loops take 3.8 s in LLVM's code (Edax,
clang++) and 11.4 s in g++'s for 100 000 frames; only with a million entities, when memory is the
limit, g++ is ahead (1.2 s against 1.65 s for 400 frames).

## Small programs built without tracing, formatting without the heap, growing small lists (2026-12-24)

Cloud, 2 cores, GCC 14 `-O2`, LLVM 20, best of 7:

| benchmark | Edax before | after | C++ | why it was slow |
|---|---|---|---|---|
| `compile_hello` | 0.285 | 0.080 | 0.033 | hello was built with std::trace's start, which used half of std::string, std::darray and `str::parse` |
| `compile_second_program` | 0.140 | 0.099 | 0.105 | the same, and std's method templates were checked in every program |
| `small_list_growth` (new) | 0.70 | 0.47 | 0.83 | glibc's `realloc` doesn't look at the blocks it keeps ready per thread |
| `text_parse` | 0.092 | 0.077 | 0.18 | the same |
| `string_split_join` | 0.60 | 0.50 | 0.66 | the same, and `std::format` |
| `format` | 0.096 | 0.078 | 0.29 | every f-string took a block of the heap for its text and gave it back |
| `number_format` | 0.047 | 0.042 | 0.087 | as `format` |
| `logging` | 0.18 | 0.15 | 0.10 | as `format`; the log thread read the pattern's text again for every record |

- **`std::trace` only starts in programs that have something to record** (`trace_start_` in `llvm_backend.cpp`): zones, heap
  memory (its counters) or a collector. Hello has none of them. Its announcement in `EDAX_TRACE_HUB`, three numbers, is
  written and read without `std::string`, `std::darray` and `str::parse` now, which every debug program had to compile
  (`trace.ed`). Hello is 3 units instead of 29; other programs build about 0.08 s faster the first time.
- **Std's method templates are not checked by themselves** (`check.cpp`, `defer_std`), only their instances, as std's other
  templates already were. A method with a `std::call_site` is one. `edaxc check` of hello: 71 ms before, 55 ms now.
- **An f-string's text starts in the function's frame** (168 bytes, `new_buffer`) in optimized code; only a longer one takes heap
  memory. In unoptimized code every f-string would have a place of its own in the frame, so it stays on the heap there.
- **`{x}` of an integer without a format** is written straight into the text (`edax_fmt_dec`), not into a buffer that is
  padded and copied. It must stay a call: inlined, its loop took registers from the loops around it
  (`explicit_overflow` 12 % slower).
- **Blocks of up to 1024 bytes grow with a new block** (`resize_block` in `std.ed`), larger ones with `realloc`, which can
  often extend them where they are.
- **Channels** store the mask of a power-of-two capacity. The test for one is a single instruction only with
  `popcnt`, which the default CPU level doesn't have; `mpmc_queue` runs 42 % fewer instructions. Its time is the cache
  lines the threads fight over, and stays.
- **`std::event::router`** finds the route of an event in four places by the address of its type. Two types with the same place threw
  each other out for every event, in one build and not in the next. A type has two possible places now.
- **`serialize_yaml`** (new) is 3.5x faster than libyaml, which makes the same tree. The hand-written C++ side knows only this one
  shape and makes no tree (5.6x). **`serialize_binary`** (new) is level with the same format written by hand.
- **Left:** cold `compile_hello` is 55 ms of reading and checking std and 20 ms of linking. 18 ms of that is checking destructors,
  operators and overrides of std's types that hello never uses: code generation reaches them without a call the
  checker sees, so they can only wait once the checker records which types a program uses.
- **Callgrind counts of programs that poll are chance:** valgrind runs one thread at a time, and `event_queue_deferred` waits
  for two others (0.5 to 42 billion instructions). `--fair-sched=yes` gives the same number every time.

## Every language feature timed; small checked functions inlined, whole SIMD blocks, std's objects shared (2026-12-24)

42 new benchmarks for what nothing timed: 128-bit integers, `checked_` and `saturating_` arithmetic, every cast,
characters, text and nested patterns, unions, packed structs, interface templates and queries, associated types, value
packs, distinct types with a check, call sites, singletons, annotations that wrap and generate, multiversion SIMD, float
modes, views, consuming methods and more (the Coverage section of [BACKLOG.md](BACKLOG.md) has them all), and one for the
compiler (`compile_second_program`). They found one compiler bug (below) and five parts far behind C++.

Cloud, 2 cores, GCC 14 `-O2`, LLVM 20, old and new edaxc run in turns:

| benchmark | Edax before | after | C++ | why it was slow |
|---|---|---|---|---|
| `value_packs` | 0.54 | 0.017 | 0.068 | an index function with three checked additions was a call |
| `simd_multiversion` | 0.51 | 0.14 | 0.10 | every block of std::simd::blocks went through a mask, a branch per lane without AVX |
| `text_replace` | 0.50 | 0.30 | 0.32 | no room asked for in advance, `rfind` compared at every place |
| `retire_queue` | 0.31 | 0.18 | 0.21 | every release moved the whole queue |
| `path_ops` | 0.19 | 0.12 | 0.50 | as `value_packs` |
| `network_snapshot_delta` | 0.25 | 0.20 | 0.21 | as `value_packs` (0.63x the instructions) |
| `closure_comparators` | 0.32 | 0.28 | 0.25 | the closure is inlined into the sort now (0.66x the instructions) |
| `gap_buffer` | 0.14 | 0.13 | 0.11 | as `value_packs` (0.78x the instructions) |
| `compile_second_program` | 0.31 | 0.15 | 0.13 | std was compiled again for every program (two small programs share 24 of 31 units; two large ones 12 of 74, as a unit holds just what the program uses) |

- **Failure paths don't count for the size of a function** (`FailurePathsAreFree`, `llvm_backend.cpp`). Every checked
  operation ends in a block that builds a panic. LLVM's inliner priced those calls like code that runs. They cost
  nothing now for functions of up to 64 instructions. The price: release builds take about 15 % more CPU time and code
  grows by 6 % (nine larger programs of this folder; debug and development builds don't change). A limit of 48 costs
  10 % and 4 %, but then closures in sorts, `gap_buffer` and `view_structs` gain nothing.
- **What that does to other functions:** a slow path that now fits is inlined too, and can push its caller over the
  limit. `std::string::push_str` lost its place in loops that way (`string_build` 3.4x slower) until `grow_to` was
  marked `@std::inline_never`, as `darray::grow` is. That is the thing to look for when a benchmark gets slower.
- **Times on the cloud machine vary by 10 to 20 %.** Whether something changed was decided by the machine code (108 of 233
  benchmarks compile to the same) and by instructions counted with callgrind.
- **Not improved:** `logging` (it hands each record to another thread, the C++ side writes on one),
  `ecs_structural_changes` (the C++ side flips a bit), `recursion`, `overflow_checks_cost`, `fixed_arrays_stencil`,
  `boids_spatial_grid`, `flow_field_crowd`, `ray_triangle` (what is left are checks the language promises),
  `compile_hello` (its cold build compiles the parts of std that `println` needs).
- `std::hash` scatters ids that lie in a row, `std::unordered_map` keeps them in a row: with ids 0, 1, 2, ... in a large map
  C++ was 2.5x faster in `generic_containers_user_types`. Both sides use scattered ids.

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

## Numbers as text (2026-12-16): shortest float digits, parsing without strtod

Cloud machine (2 cores), GCC 13.3 `-O2` for C++, best of 7 runs, seconds.

| benchmark | Edax before | Edax after | C++ | Edax / C++ |
|---|---|---|---|---|
| number_format | 0.319 | 0.041 | 0.083 (`std::format_to`) | 4.19x → 0.49x |
| number_parse | 0.770 | 0.535 | 0.527 (`std::from_chars`), 0.700 (`strtod`) | 1.32x → 1.01x |

- **`{x}` of a float** no longer searches with `snprintf` and `strtod` for the fewest digits that read back. The runtime
  computes them (`edax_shortest` in `compiler/src/llvm_runtime.cpp`: the Schubfach algorithm, one 128-bit multiply by a
  power of ten from `compiler/src/decimal_powers.inc` for the value and for each of its two neighbours) and lays them out
  itself. The text is the same as before, except for exact powers of two that need fewer digits than their nearest 17
  (2^172 is `5.986310706507379e+51`, was `5.9863107065073784e+51`): that is what `std::to_chars` writes too.
- **Integers** are written two decimal digits at a time; radix 16, 8 and 2 shift (they divided in 128 bits per digit).
  A text without a width skips the padding code.
- **`text.parse<f64>()`** reads plain decimals whose digits fit 2^53 and whose power of ten is at most 10^22 with one
  exact multiplication or division (no copy of the text, no `strtod`); every other text goes to `strtod` as before.
  **`text.parse<integer>()`** of up to 18 digits adds them up in an `i64` without a check per digit.
- What is left in `number_parse` is the 8M `std::format` calls that make the texts: each takes its buffer from the heap
  and frees it again (a fifth of the instructions). A buffer that starts in the function's frame would take that away.

## Containers and algorithms (2026-12-16): the benchmarks behind C++

Cloud machine (2 cores, noisy: ratios move by about 0.05 between runs), GCC 13.3 `-O2` for C++, Edax ÷ fastest C++.

| benchmark | before | after | what changed |
|---|---|---|---|
| bitset_sieve | 1.61x | 1.05x | `bitset::count()` counts a word at a time (it tested every bit); new `bitset::clear()` |
| handles | 1.48x | 1.05x | `std::handle_pool` keeps a value in its slot beside the generation: a lookup reads one place in memory, not a slot and then a dense array |
| priority_queue | 0.84x | 0.48x | new `std::priority_queue` (the benchmark had its own heap on a darray) |
| deque_queue | 1.51x | 1.16x | new `std::deque`, a ring that grows in place (the benchmark had its own ring on a darray) |
| hash_map_iterate | 1.30x | 0.97x | `entries()` and rehashing walk 16 slots at a time; `clone()` of number maps is two block copies |
| hash_int | 1.23x | 1.05x | a lookup asks for the group's first slots while it compares the control bytes (entries up to 16 bytes); 8 hash bits per control byte |
| hash_map_big_values | 1.24x | 1.15x | 8 hash bits per control byte: half as many slots read for keys that aren't in the map |
| hash_set_strings, lru_cache, flat_map | 0.96x, 0.99x, 1.06x | 1.02x, 1.02x, 1.04x | level before and after (within the noise) |
| derive_hash | 1.35x | 1.32x | `@std::derive::hashable` mixes integer fields with one multiply (`std::hash_part`); no measurable change |
| tree_map | 1.37x | 1.38x | not changed: nodes hold 15 keys, Abseil's about 30 for small keys, so a lookup visits more levels |
| gap_buffer | 1.14x | 1.14x | not changed: the buffer is written in the benchmark on a darray, and its byte loops check every index |

Still open: `tree_map` (larger nodes for small keys, binary search for keys that are expensive to compare), `deque_queue`
(std::deque's 512-byte chunks hand the memory a pop frees straight to the next push, a ring comes back to it one lap
later), `derive_hash`, `gap_buffer` (a block move in `darray`).

## Four benchmarks and eleven tests for parts nothing timed or tested (2026-12-18)

A list of every public function of the core std headers was compared with the text of 94 run tests and the
benchmarks; functions that none of them names got tests (`tests/action/run`): `atomic_operations`,
`select_and_partial_sort`, `core_hash_locks_and_drains`, `time_durations_and_limiter`, `env_variables_and_terminal`,
`archive_sections`, `thread_identity`, `event_subscription_state`, `math_colors_rects_projections`,
`filesystem_paths_and_reads`, `reallocate_and_drain`. The benchmarks below time four of those parts.
Cloud machine (2 cores), GCC 13.3 `-O2`, seconds, best of 3.

| benchmark | Edax | C++ | Edax / C++ |
|---|---|---|---|
| select_median | 0.472 | 0.443 | 1.07x |
| atomic_compare_exchange | 0.47 to 0.48 | 0.35 to 0.55 | 0.87x to 1.33x (4 threads on 2 cores: the C++ time moves with the scheduler) |
| hash_text_lengths | 0.110 | 0.116 | 0.95x |
| path_normalize | 0.351 | 0.652 | 0.54x |

## Recursion unfolded, log texts handed back, channels without a division, oscillator steps kept (2026-12-18)

Cloud machine (2 cores), GCC 13.3 `-O2` for C++, seconds, both columns from full runs of `run.py` on the same day
(the "before" run on a slower hour of the machine: the instruction counts are the firmer numbers).

| benchmark | Edax before | Edax after | fastest C++ | Edax / C++ | instructions |
|---|---|---|---|---|---|
| recursion | 0.048 | 0.022 | 0.013 | 3.09x → 1.66x | 490M → 351M (C++ 227M) |
| logging | 0.577 | 0.217 | 0.090 (format + fwrite), 0.548 (Boost.Log) | 5.54x → 2.42x, 0.40x of Boost.Log | no measure here: two threads that wait for each other |
| synth_oscillators | 0.522 | 0.252 | 0.163 | 3.29x → 1.55x | 4.78B → 4.30B (C++ 2.66B) |
| event_queue_deferred | 0.214 | 0.097 | 0.056 | 2.55x → 1.73x | routing: 602M → 379M |
| auto_vectorize | 1.076 | 1.259 | 1.499 (same checks), 0.712 (unchecked) | 0.88x → 0.84x | 4.84B, unchanged (C++ 5.59B) |

- **A small function that calls itself gets its own body in place of those calls** (new pass `UnfoldSelfCalls`, after
  the inliner; LLVM's inliner never inlines a function into itself, GCC does). The body grows by one copy per call
  and round, up to three rounds and 320 instructions, so `fib` pays for a call every third level. Functions with
  more than 64 bytes of locals, `@std::inline_never` functions and functions of more than 160 instructions stay as
  they are. Panics are those of the plain recursion (same place, same values). With a budget of 1280 instructions
  the benchmark runs in 0.019 s; the gain did not seem worth four times the code.
- **`std::log` hands the texts of written records back to the threads that log.** A text longer than a short string
  was allocated on the logging thread and freed on the log thread, which made the allocator take its slow path for
  nearly every record (half of the benchmark's time). The log thread now collects 64 written texts and passes them
  back; the next record on a logging thread frees them there. `send` also reads the count of dropped records before
  it writes to it.
- **Bounded channels** find a slot with a mask when the capacity is a power of two (it was a division per send and
  per receive), `receive` passes the option on that the take made, and the small parts are inlined. `spsc_ring` runs
  2 % fewer instructions.
- **`std::audio::oscillator::next_step(step)`** with `oscillator::step(hertz, rate)`: a voice computes the two phase
  steps when pitch or detune moved, not two f64 divisions per frame. The samples are the same bit for bit.
  The C++ side has no smoothed parameters and a computed envelope, so the rest of the distance is work the
  benchmark's two sides don't share.
- **`std::event::router`** borrows a parcel on its way to the inboxes (it was copied per level: 64 bytes), hands a
  parcel that holds its event in place to the inboxes in one pass, and keeps the routes of the last four event
  types (it was one, and the benchmark posts two types in turn).
- `auto_vectorize` was not changed: against C++ with the same checks it is ahead; against unchecked C++ it needs
  1.8x the time, which is what the overflow tests cost in SSE2 (no 32-bit min/max and no 32x32 → 64 multiply per
  lane before SSE4.1).
- Left: `logging` copies the 200-byte command about 13 times between the logging call and the sink (20 % of its
  instructions); `recursion`'s checked `fib(n - 1) + fib(n - 2)` cannot become a loop with a running sum the way
  clang does it for the unchecked sum.

## References LLVM may read early, headers and numbers that don't alias, QOI and pyramids through pointers (2026-12-18)

Cloud machine (2 cores), GCC 13.3 `-O2` for C++, seconds. The machine was 20 % slower than the day before and moved by
as much between runs, so instruction counts (`valgrind --tool=callgrind`) are given where the times don't settle it.

| benchmark | Edax before | Edax after | fastest C++ | Edax / C++ |
|---|---|---|---|---|
| depth_pyramid | 0.260 | 0.052 | 0.160 to 0.189 | 1.35x → 0.3x |
| qoi_encode_decode | 0.677 | 0.41 to 0.44 | 0.44 to 0.46 | 1.57x → 0.9x to 1.0x |
| frame_alloc | 0.057 | 0.033 to 0.043 | 0.041 to 0.046 | 1.29x → 0.8x to 0.95x (instructions: 940M → 800M, C++ 820M) |
| fft | 0.30 | 0.29 | 0.22 | 1.4x → 1.3x (instructions: 5.59B → 5.20B, C++ 3.16B) |
| event_queue_deferred | - | - | - | instructions: 1.14B → 1.03B |
| wav_qoa_codecs | - | - | - | instructions: 11.8B → 11.3B |
| fsm_dispatch | - | - | - | instructions: 932M → 847M |
| gap_buffer | - | - | - | instructions: 764M → 706M (C++ 524M) |

- **`std::darray::push` is inlined and its growth is not** (`grow` was meant to be out of line and was inlined into
  `push`, which made `push` too large to inline: the QOI encoder called it per byte, 2 of its 5.3 billion instructions).
- **`std::image` QOI**: the decoder writes a pixel as one 32-bit value into reserved room, the encoder reads pixels as
  32-bit values and writes into room for the largest possible file (5 bytes per pixel). Same bytes as before.
- **`std::geometry::depth_pyramid::build`** copies the image as one block and reads and writes the levels through
  pointers, with the 2 x 2 case of a texel that isn't in the last row or column written out. Same values (new test
  `depth_pyramid_sizes` compares every texel for nine sizes).
- **`std::arena`**: the allocation path has one overflow-free form (`start > size || bytes > size - start`).
- **References tell LLVM that their object is there** (`add_alias_attributes`): a `T&` parameter and `this` are
  `nonnull`, `dereferenceable(size of T)` and aligned. LLVM may then read a field before the code does, which is what
  lets a length or buffer address that is read behind a check of a loop move in front of the loop.
- **A darray's three words and numbers in buffers don't alias** (`add_buffer_tags`): loads and stores of a
  `std::darray`'s buffer address, count and room carry the type tag `header`; loads and stores through a reference
  that `darray<T>`, `span<T>` or `span_mut<T>` handed out for an integer or float `T` carry `number`. A loop that
  stores numbers no longer loads the lengths of the containers it reads again after every store.
- **`LoopCheckVersioning`** also takes an index that grows by any step that doesn't change in the loop
  (`data[k * stride]`), and unsigned sums and products of values that grow evenly with the rounds
  (`row * columns + column`, `start + k + half`): tested once before the loop at the last round.
- Looked at and left: `fiber_scheduler` (switching is level: 100M instructions against Boost.Context's 85M; the time
  is three system calls per fiber for the stack with its guard page, where Boost's `fixedsize_stack` is a `malloc`),
  `ecs_structural_changes` (tables against the C++ side's plain arrays; level with EnTT), `gap_buffer` (8 % fewer instructions from the
  tags, 706M against the C++ side's 524M; what its byte loops still read again per round was not looked at), `fft` (the
  butterfly loop is versioned now, but its loops are short at the small sizes and pay the tests before them; GCC also
  vectorizes it), `ray_triangle` (8 % more instructions, same time: LLVM reads early instead of branching).

## Checks out of loops, panics the optimizer can see through, a pool (2026-12-17)

Cloud machine (2 cores), GCC 13.3 `-O2` for C++, best of 5 runs, seconds. The machine's times move by 20 to 40 %
between runs; the ratios are from one run each.

| benchmark | Edax before | Edax after | fastest C++ | Edax / C++ |
|---|---|---|---|---|
| auto_vectorize | 1.239 | 0.37 to 0.47 | 0.37 to 0.39 (with the same checks), 0.22 (unchecked) | 3.15x → 0.82x to 1.0x |
| event_queue_deferred | 0.415 | 0.138 | 0.071 | 5.79x → 1.95x |
| pool_alloc | 0.094 | 0.038 | 0.030 (`boost::pool`) | 3.04x → 1.29x |
| destructors_raii | 0.251 | 0.165 | 0.136 | 1.80x → 1.21x |
| integer_division | 0.210 | 0.131 | 0.124 | 1.70x → 1.05x |
| extern_c_calls | 0.204 | 0.134 | 0.124 | 1.67x → 1.08x |
| mmap_read | 0.386 | 0.249 | 0.272 | 1.37x → 0.92x |
| errors | 0.022 | 0.018 | 0.016 (Boost.Outcome) | 1.39x → 1.14x |
| archive | 0.111 | 0.110 | 0.057 (hand-written), 0.126 (Boost) | 2.18x → 1.94x (instructions: -27 %) |

- **Loops with checks in two versions** (`LoopCheckVersioning` in `compiler/src/llvm_backend.cpp`, before the
  vectorizer). An innermost loop whose only side exits are index checks against a length that doesn't change and
  overflow checks gets a fast version without those exits: the index checks are tested once before the loop (the
  largest index it reaches against the length), a checked sum of narrower values (`total += cast<u64>(byte)`) is
  tested before the loop too (first value and number of rounds can't reach the type's limit), and every other
  overflow check only records that it failed, tested when the loop is done. The fast version has one exit, so LLVM
  vectorizes it. The loop as written stays as the checked version: it runs when a test before the loop fails (an
  index out of bounds panics at the same round, with the same text), and it runs again from the start when a
  recorded check failed and the loop stored nothing, so the panic names the values as before.
  **A loop that stores can't run again**: its panic names the operation and the place, and says
  `found when its loop was done, so the values are not known`. Nothing the fast version does can be seen before
  the panic: the loop calls nothing, and a value from a failed check never reaches an address, a branch or a divisor
  (such loops stay as they are).
- **Panics the optimizer can see through** (`internalize_runtime`). In an optimized executable with nothing else
  linked in, the runtime's `edax_...` functions become internal. A program that never calls `std::set_panic_hook`
  then has no call through the hook in its panic path, and the panics a check calls are marked as what they are:
  they read their arguments, print and end the process. A function that can only panic no longer makes its caller
  load globals and fields again (`destructors_raii`: the counter the destructor adds to stays in a register).
  A program with a hook is compiled as before.
- **Small structs chosen or merged as one value** (`SplitAggregateChoices`): a `select` or `phi` of a whole
  result, option or enum with payload that is only taken apart is made per field, so LLVM keeps what it knows
  about the fields (`errors`: the overflow checks on a value known to be below 1024 are gone).
- **`a % b` after `a / b`** is one divide on the CPU: the remainder of a signed division by -1 is skipped with a
  branch instead of a changed divisor, so both operations have the same operands (`integer_division`).
- **New `std::pool` and `std::pool_allocator`**: blocks of one size from chunks of the heap, the last one freed
  handed out first (`std::unique_ptr<T, std::pool_allocator>::make_in(value, pool.allocator())`). `make_in` and the
  pool's and arena's `allocate`/`free` are inlined; the arena's alignment no longer divides.
- **`std::event::router`** carries events of up to 8 plain bytes (numbers, bools, chars, structs of them) inside its
  parcels instead of in a heap block per event and per inbox, and keeps the route of the last event's type.
  Left: a parcel is 64 bytes and every inbox costs an atomic load and store per event.
- **`std::filesystem` streams** copy a write into their buffer as a block (it was pushed byte by byte), and a write
  as large as the buffer goes straight to the file. `logging` runs 15 % fewer instructions, **but its time on the
  2-core cloud machine went from 0.39 s to 0.46 s**: the log thread empties its queue sooner and the two threads
  meet at the channel more often. To be measured on the PC; the log thread taking its commands in batches would be
  the fix.
- **`std::archive`**: the reader's and writer's small functions are inlined. **`std::audio::synth_voice`** computes
  its detune ratio when the detune changes, not per frame (same samples).
- `extern_c_calls` tallied the result of `memcmp` with an `if`/`else if` where the C++ side adds
  `(c > 0) - (c < 0)`; the Edax side now does the same (the branch on random data was the difference).
- Not changed, with causes: `recursion` (clang++ needs 1.9x of g++'s time on the C++ file too: GCC turns the
  recursion into loops, and Edax's overflow check on `fib(n - 1) + fib(n - 2)` adds to it); `logging` against a
  bare `fwrite` (a thread, a channel and a pattern per record; 0.84x against Boost.Log); `decode_jpeg` (needs an
  integer SIMD IDCT); `synth_oscillators` (a division per oscillator and per envelope step in each frame, in f64).

## Debug builds of large modules (2026-12-16): units in parts, one text scan per trigger

A program of 3000 functions in one 2.3 MB file (cloud machine, 2 cores, debug):

| build | before | after |
|---|---|---|
| nothing cached | 17.0 s | 10.3 s |
| nothing changed | 6.8 s | 5.5 s |
| one function's body changed | the module's whole unit compiled again | 1 of 99 objects compiled again (5.4 s) |

- A unit of the object cache was a whole module, compiled by one thread: a large module (or the unit of every template
  instance) was what a build waited for at "127/128". A unit of more than 24000 instructions is now split into a power
  of two of parts (`Units` in `compiler/src/llvm_backend.cpp`), each function in the part its name hashes to, so the
  parts compile on all cores and a change compiles only the parts it touches.
- The loader asked "does the program's text name this std module" about 500 times per build, reading all of the
  program's text each time (`program_names` in `compiler/src/modules.cpp`, 13% of a build with nothing to do). Each
  trigger is looked for once now.
- Where a build with nothing changed spends the rest (instructions): making the LLVM IR 32%, splitting the module into
  units and writing each as bitcode for its cache key 31% (one thread), reading and checking 18%. The system linker
  took 0.06 s here.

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
