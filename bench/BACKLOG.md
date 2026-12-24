# Benchmark backlog

Benchmarks planned for `bench/`, with their state. `Edax ÷ fastest` is from the last full run on the development PC; values marked (cloud) are from the first run on a 2-vCPU cloud machine, until the next PC run. Below 1 means Edax is faster.

`bench/run.py` groups its table by the Area column here, so a benchmark that isn't listed shows under "Other". `--section <area>` runs one area; `--save` stores the times as a baseline and `--compare` shows every benchmark against it, so a change aimed at one area shows what it did to the others.


Status: **done** (in `bench/edax` and `bench/cpp`, or `bench/compile` for the compiler), **planned**, **blocked** (needs something std or the runner doesn't have yet).

| # | Area | Benchmark | Workload | Compared with | Status | Edax ÷ fastest | Notes |
|---|---|---|---|---|---|---|---|
| 1 | Containers and algorithms | `hash_int` | hash_map<u64,u64>: inserts, lookups, removes | std::unordered_map, Abseil, Boost | done | 1.05x (cloud) | lookups ask for the group's first slots while the control bytes are compared (entries of up to 16 bytes); control bytes carry 8 hash bits; was 1.23x |
| 2 | Containers and algorithms | `hash_words` | hash_map<string,u32>: word counts | std::unordered_map, Abseil, Boost | done | 1.03x |  |
| 3 | Containers and algorithms | `sort` | sort 2M u32 | std::sort, boost::sort::pdqsort | done | 0.28x |  |
| 4 | Containers and algorithms | `sort_by_key` | stable sort of 500k records | std::stable_sort, Boost | done | 0.23x |  |
| 5 | Containers and algorithms | `tree_map` | ordered map: inserts, lookups, ordered walk | std::map, absl::btree_map, boost::container::map | done | 1.32x |  |
| 6 | Containers and algorithms | `vec_push_sum` | darray push and sum | std::vector, boost::container::vector | done | 0.40x |  |
| 7 | Containers and algorithms | `small_vector` | many short lists with inline storage | boost::container::small_vector, absl::InlinedVector | done | 0.67x | Edax: written in the benchmark (std has no inline-storage vector) |
| 8 | Containers and algorithms | `deque_queue` | push back, pop front | std::deque, boost::circular_buffer | done | 1.16x (cloud) | std::deque (a ring that grows in place); was 1.51x with a ring on a darray. std::deque's chunks reuse memory that is still in the cache when a queue drains at the front |
| 9 | Containers and algorithms | `priority_queue` | Dijkstra on a grid with a binary heap | std::priority_queue, boost::heap::d_ary_heap | done | 0.48x (cloud) | std::priority_queue; was 0.84x (cloud) with a heap written in the benchmark |
| 10 | Containers and algorithms | `flat_map` | sorted array map: inserts and lookups | boost::container::flat_map | done | 1.09x | Edax: written in the benchmark on two darrays (std has no flat map) |
| 11 | Containers and algorithms | `hash_set_strings` | deduplicate words | std::unordered_set, absl::flat_hash_set, boost::unordered_flat_set | done | 1.18x | Edax: hash_map with empty values (std has no hash set) |
| 12 | Containers and algorithms | `hash_map_erase` | insert/erase churn with many deleted slots | Abseil, Boost | done | 0.52x |  |
| 13 | Containers and algorithms | `hash_map_big_values` | 128-byte values (moves, probing) | Abseil, Boost | done | 1.15x (cloud) | control bytes carry 8 hash bits (half as many slots read for keys that aren't there); was 1.24x. Level with Abseil |
| 14 | Containers and algorithms | `bitset_sieve` | set, test, count over large bitsets | std::bitset, boost::dynamic_bitset | done | 1.05x (cloud) | count() a word at a time, clear() in place; was 1.61x |
| 15 | Containers and algorithms | `stable_sort_records` | stable sort of structs by key | std::stable_sort, boost::sort::spinsort | done | 0.35x | darray::sort_by_key |
| 16 | Containers and algorithms | `top_k` | top 100 of 10M | std::nth_element, std::partial_sort | done | 1.12x (cloud) | darray::partial_sort_by (std got it for this benchmark); was 2.8x |
| 17 | Containers and algorithms | `binary_search` | lower_bound in a sorted array | std::lower_bound | done | 0.99x | Edax: written in the benchmark (std has no lower_bound) |
| 18 | Containers and algorithms | `set_operations` | union and intersection of sorted ranges | std::set_union, std::set_intersection | done | 0.50x | Edax: merges written in the benchmark (std has none) |
| 19 | Containers and algorithms | `handles` | generational handle pool: insert, remove, lookup | hand-written C++ slot map | done | 1.05x (cloud) | the value sits in its slot (one place in memory per lookup, not two); was 1.48x |
| 20 | Containers and algorithms | `lru_cache` | LRU cache (list + hash map) | std::list + unordered_map, boost::intrusive::list + unordered_flat_map | done | 1.10x | Edax: array-backed list written in the benchmark (std has no linked list) |
| 21 | Containers and algorithms | `gap_buffer` | text-editor inserts at a wandering cursor | gap buffer on std::vector | done | 1.15x (cloud) | 8 % fewer instructions since headers and numbers don't alias (706M against the C++ side's 524M); the rest was not looked at |
| 22 | Strings and text | `string_build` | appends and many short strings | std::string, Boost | done | 0.72x |  |
| 23 | Strings and text | `text_parse` | split a CSV text, parse numbers | std::string_view + from_chars, Boost | done | 0.97x |  |
| 24 | Strings and text | `format` | f-strings with int, float, hex | std::format, boost::format | done | 0.44x |  |
| 25 | Strings and text | `arguments` | std::args::parse of 12 arguments | Boost.ProgramOptions | done |  |  |
| 26 | Strings and text | `utf8_decode` | count code points, validate | simdutf, a scalar loop | done | 1.03x (cloud) |  |
| 27 | Strings and text | `string_split_join` | split a CSV line, join again | std::string_view, boost::algorithm::split | done | 1.15x (cloud) |  |
| 28 | Strings and text | `string_find` | substring search over 100 MB | std::string::find, std::boyer_moore_searcher | done | 0.65x (cloud) | str::find is memmem; was 2.4x |
| 29 | Strings and text | `number_parse` | parse ints and floats | std::from_chars, strtod | done | 1.01x (cloud) | plain decimals are read exactly without strtod, integers up to 18 digits without a check per digit; was 1.32x. The rest is the heap buffer of each std::format that makes the texts |
| 30 | Strings and text | `number_format` | shortest round-trip floats | std::to_chars, {fmt} | done | 0.49x (cloud) | the runtime computes the shortest digits (Schubfach, `edax_shortest`) instead of searching with snprintf and strtod, integers go out two digits at a time and hex by shifts; was 4.19x |
| 31 | Strings and text | `json_parse` | 50 MB document | nlohmann::json, simdjson, Boost.JSON | blocked |  | std has no JSON yet |
| 32 | Strings and text | `json_write` | structs to JSON | Boost.JSON, nlohmann | blocked |  | std has no JSON yet |
| 33 | Strings and text | `regex` | pattern matching (if Edax gets one) | std::regex, Boost.Regex | blocked |  | std has no regular expressions yet |
| 34 | Strings and text | `case_convert` | ASCII and Unicode to-lower | ICU, a hand-written loop | done | 0.50x (cloud) |  |
| 35 | Memory and ownership | `shared_pointers` | shared_ptr clone/release | std::shared_ptr, boost::shared_ptr | done | 0.93x |  |
| 36 | Memory and ownership | `frame_alloc` | small objects from an arena reset per frame | std::pmr::monotonic_buffer_resource, Boost.Pool | done | 0.97x (cloud) | the arena's allocation path lost two overflow tests; was 1.29x (cloud) |
| 37 | Memory and ownership | `arena_alloc` | many small objects freed together | std::pmr::monotonic_buffer_resource | done | 0.32x (cloud) |  |
| 38 | Memory and ownership | `pool_alloc` | fixed-size objects in random order | boost::pool | done | 1.29x (cloud) | std::pool (new) with std::unique_ptr; was 3.04x (cloud) on the global heap |
| 39 | Memory and ownership | `unique_ptr_tree` | build and destroy a binary tree | std::unique_ptr | done | 0.94x (cloud) |  |
| 40 | Memory and ownership | `weak_pointers` | a cache with weak references | std::weak_ptr | done | 0.93x (cloud) |  |
| 41 | Memory and ownership | `move_heavy` | moving darray<string> around | std::vector<std::string> | done | 0.95x (cloud) |  |
| 42 | Memory and ownership | `copy_on_write` | shared buffers copied on write (if Edax has it) | hand-written C++ | blocked |  | std has no copy-on-write buffer yet |
| 43 | Language features | `callbacks` | stored std::functions called | std::function, boost::function | done | 0.96x |  |
| 44 | Language features | `virtual_calls` | interface dispatch through unique_ptr | C++ virtual through unique_ptr | done | 1.37x |  |
| 45 | Language features | `variant_calls` | enum with payloads and match | std::variant, Boost.Variant2 | done | 0.99x |  |
| 46 | Language features | `errors` | result and ? through three calls | exceptions, Boost.Outcome | done | 1.14x (cloud) | a result chosen as one value is chosen per field, so the checks on the value are gone; was 1.39x (cloud) |
| 47 | Language features | `checked_math` | arithmetic with overflow checks | __builtin_*_overflow, Boost.SafeNumerics | done | 0.65x |  |
| 48 | Language features | `reflection` | generic code over fields | Boost.Describe | done | 1.11x |  |
| 49 | Language features | `generators` | generator handing out values | C++20 coroutine, Boost.Coroutine2 | done | 0.82x |  |
| 50 | Language features | `fibers` | std::fiber switches | Boost.Context, swapcontext | done | 0.03x |  |
| 51 | Language features | `closures_capture` | lambdas with large captures, stored and called | std::function, std::move_only_function | done | 0.58x (cloud) |  |
| 52 | Language features | `generic_math` | template-heavy vector math | GLM | done | 0.71x (cloud) |  |
| 53 | Language features | `compile_time_tables` | tables built at compile time vs at start-up | constexpr C++ | done | 0.83x (cloud) |  |
| 54 | Language features | `interface_static_dispatch` | generic code over an interface (monomorphized) | C++ templates | done | 0.90x (cloud) |  |
| 55 | Language features | `optional_chains` | long option/result chains | std::optional, std::expected | done | 1.02x (cloud) |  |
| 56 | Language features | `pattern_match_dense` | large match on enums (an interpreter loop) | switch, std::visit | done | 0.93x (cloud) |  |
| 57 | Language features | `bounds_checks_cost` | hot loops, checked vs @std::no_checks_left | vector::at, operator[] | done | 1.00x (cloud) |  |
| 58 | Language features | `overflow_checks_cost` | integer-heavy code, checks vs wrapping ops | plain C++ | done | 1.04x (cloud) |  |
| 59 | Language features | `simd_explicit` | f32x4/f32x8 kernels | std::experimental::simd, intrinsics | done | 1.04x (cloud) |  |
| 60 | Language features | `auto_vectorize` | plain loops the compiler should vectorize | clang, GCC | done | 0.86x (cloud) | the loops run in a version whose checks are tested before or after the loop, which LLVM vectorizes; was 3.15x (cloud). The C++ side has the same overflow checks and stays scalar |
| 61 | Language features | `coroutine_pipeline` | chained generators (filter, map, take) | std::generator, ranges | done | 0.79x (cloud) |  |
| 62 | Language features | `recursion` | fib, Ackermann, tree walks | C++ | done | 1.66x (cloud) | small functions that call themselves get their body in place of the calls (pass `UnfoldSelfCalls`, up to 320 instructions); was 3.10x (cloud). Left: GCC unfolds further, and the checked sum in `fib` cannot become a running sum |
| 63 | Concurrency | `channels` | 2 producers through a bounded channel | mutex queue, Boost.Lockfree queue | done | 0.70x (cloud) |  |
| 64 | Concurrency | `spsc_ring` | wait-free single producer/consumer ring | Boost.Lockfree spsc_queue | done | 1.23x |  |
| 65 | Concurrency | `mutex_contention` | 2 threads on one mutex | std::mutex, boost::mutex | done | 0.68x (cloud) |  |
| 66 | Concurrency | `thread_pool` | parallel reduce over 50M f64 | std::thread, Boost.Asio thread_pool | done | 0.53x |  |
| 67 | Concurrency | `atomic_counter` | one shared counter vs per-thread counters | std::atomic | done | 0.77x (cloud) |  |
| 68 | Concurrency | `rw_lock` | read-heavy map access | std::shared_mutex | done | 0.60x (cloud) |  |
| 69 | Concurrency | `mpmc_queue` | many producers and consumers | boost::lockfree::queue, moodycamel::ConcurrentQueue | done | 0.73x (cloud) |  |
| 70 | Concurrency | `parallel_for` | std::parallel over 100M elements | OpenMP, std::execution::par | done | 0.84x (cloud) |  |
| 71 | Concurrency | `parallel_sort` | sorting on all cores | std::sort(par), TBB | done | 0.38x (cloud) |  |
| 72 | Concurrency | `parallel_reduce` | reductions on all cores | TBB, OpenMP | done | 1.27x (cloud) |  |
| 73 | Concurrency | `task_graph` | dependent tasks (a frame job system) | TBB flow graph, Taskflow | done | 1.97x (cloud) |  |
| 74 | Concurrency | `condition_variable_pingpong` | wake-up latency between two threads | std::condition_variable | done | 0.79x (cloud) |  |
| 75 | Concurrency | `fiber_scheduler` | 100k fibers yielding to each other | Boost.Fiber | done | 1.9x (cloud) | switching is level in instructions (100M against Boost.Context's 85M); the time is mmap, mprotect and munmap per fiber stack (guard page) where Boost's fixedsize_stack is a malloc |
| 76 | Concurrency | `thread_spawn` | create and join threads | std::thread | done | 1.06x (cloud) |  |
| 77 | I/O and system | `logging` | std::log to a file sink | Boost.Log, std::format + fwrite | done | 1.61x (cloud) | the log thread hands written texts back to the logging threads (no free across threads), channels index with a mask; the pattern is read once per sink and short texts need no heap memory; was 5.54x (cloud). 0.31x against Boost.Log. Left: the command is copied about 13 times per record |
| 78 | I/O and system | `archive` | std::archive save and load | hand-written, Boost.Serialization | done | 1.57x (cloud) | the reader's and writer's small functions are inlined (27 % fewer instructions); 0.88x against Boost.Serialization. The format writes a name hash per field |
| 79 | I/O and system | `file_read_big` | read a 1 GB file | std::ifstream, fread | done | 1.15x (cloud) | read_bytes reads straight into the array (it pushed byte by byte); was 2.6x |
| 80 | I/O and system | `file_write_many` | 10k small files | std::filesystem, fwrite | done | 0.87x (cloud) |  |
| 81 | I/O and system | `directory_walk` | walk a large tree | recursive_directory_iterator | done | 0.28x (cloud) |  |
| 82 | I/O and system | `mmap_read` | memory-mapped reading (if supported) | mmap in C | done | 0.92x (cloud) | the checked sum of bytes is proved before the loop and vectorized; was 1.37x (cloud) |
| 83 | I/O and system | `process_spawn` | start `true` 1000 times | posix_spawn, Boost.Process | done | 1.03x (cloud) |  |
| 84 | I/O and system | `env_and_time` | now() 100M times | std::chrono::steady_clock | done | 0.91x (cloud) |  |
| 85 | I/O and system | `hot_reload_swap` | time to reload a plugin | dlopen | blocked |  | needs a plugin build step that run.py doesn't have yet |
| 86 | Math, geometry and graphics | `math_scene` | scene matrices and culling | GLM | done |  |  |
| 87 | Math, geometry and graphics | `geometry_bounds` | bounds of 10M points | min/max loop, Boost.Geometry | done | 0.57x |  |
| 88 | Math, geometry and graphics | `random` | PCG32 floats | std::mt19937, Boost.Random | done | 0.63x |  |
| 89 | Math, geometry and graphics | `particles` | SoA particles with a bounce | plain C++ | done | 0.43x (cloud) |  |
| 90 | Math, geometry and graphics | `plot_decimate` | plot decimation | plain C++ | done | 0.31x |  |
| 91 | Math, geometry and graphics | `decode_png` | PNG decode | libpng, stb_image | done |  |  |
| 92 | Math, geometry and graphics | `matrix_multiply` | 4x4 batches and large NxN | hand-written C++, GLM | done | 1.13x (cloud) |  |
| 93 | Math, geometry and graphics | `quaternion_slerp` | animation blending | hand-written C++ | done | 0.98x (cloud) |  |
| 94 | Math, geometry and graphics | `noise_generation` | Perlin and simplex (std::math::noise) | FastNoiseLite | done | 1.21x (cloud) |  |
| 95 | Math, geometry and graphics | `easing_curves` | std::math::ease | hand-written C++ | done | 0.93x (cloud) |  |
| 96 | Math, geometry and graphics | `ray_triangle` | Möller–Trumbore over a mesh | hand-written C++, Embree | done | 1.16x (cloud) |  |
| 97 | Math, geometry and graphics | `bvh_build_and_query` | BVH build and ray queries | the same BVH in C++ | done | 0.85x (cloud) |  |
| 98 | Math, geometry and graphics | `frustum_culling` | 1M boxes against 6 planes | hand-written C++ | done | 0.88x (cloud) |  |
| 99 | Math, geometry and graphics | `collision_broadphase` | sweep-and-prune, 100k bodies | Box2D broadphase | done | 1.40x (cloud) |  |
| 100 | Math, geometry and graphics | `mesh_processing` | normals, tangents, index optimization | meshoptimizer | done | 1.03x (cloud) |  |
| 101 | Math, geometry and graphics | `pack_unpack` | half floats, octahedral normals (std::math::pack) | GLM packing | done | 0.82x (cloud) |  |
| 102 | Math, geometry and graphics | `image_resize` | bilinear and Lanczos | stb_image_resize | done | 0.89x (cloud) |  |
| 103 | Math, geometry and graphics | `image_encode_png` | PNG encoding | libpng, stb_image_write | done | 0.41x (cloud) |  |
| 104 | Math, geometry and graphics | `qoi_encode_decode` | QOI both ways | QOI written in C++ | done | 0.9x to 1.0x (cloud) | darray::push is inlined (its growth isn't), and the codec reads and writes pixels as 32-bit values into reserved room; was 1.57x (cloud) |
| 105 | Math, geometry and graphics | `color_convert` | sRGB to linear and back (and a LUT) | hand-written C++ | done | 1.00x (cloud) |  |
| 106 | Audio | `decode_flac` | FLAC decode | libFLAC | done |  |  |
| 107 | Audio | `decode_mp3` | MP3 decode | libmpg123 | done |  |  |
| 108 | Audio | `decode_vorbis` | Ogg Vorbis decode | libvorbisfile | done |  |  |
| 109 | Audio | `resample` | 44.1 to 48 kHz sinc resampling | libsamplerate | done |  |  |
| 110 | Audio | `mixer_voices` | 256 voices: volume, pan, resampling (std::audio::mixer) | hand-written C++ DSP | done | 0.59x (cloud) | the C++ side does the same kind of DSP, not a port: output not compared |
| 111 | Audio | `effects_chain` | reverb, low-pass, compressor (std::audio::effects) | hand-written C++ DSP | done | 0.63x (cloud) | the C++ side does the same kind of DSP, not a port: output not compared |
| 112 | Audio | `spatial_audio` | HRTF and panning for 64 sources | hand-written C++ DSP | done | 0.41x (cloud) | the C++ side does the same kind of DSP, not a port: output not compared |
| 113 | Audio | `synth_oscillators` | band-limited oscillators (std::audio::synth) | hand-written C++ DSP | done | 1.02x (cloud) | the detune ratio and both phase steps are computed when pitch or detune changes (`oscillator::next_step`); was 3.29x (cloud). The C++ side does the same kind of DSP without smoothed parameters, not a port: output not compared |
| 114 | Audio | `fft` | 1024- and 4096-point transforms | the same FFT in C++ | done | 1.3x (cloud) | lengths stay in registers (references are dereferenceable, headers and numbers don't alias) and the butterfly loop is versioned: 7 % fewer instructions. Left: the tests before the short loops of the small sizes; GCC vectorizes the butterflies |
| 115 | Audio | `wav_qoa_codecs` | QOA encode and decode | WAV and QOA (after qoa.h) in C++ | done | 1.15x (cloud) |  |
| 116 | Engine-shaped workloads | `ecs` | ECS columns with lambdas per entity | std::vector columns | done | 0.91x (cloud) |  |
| 117 | Engine-shaped workloads | `ecs_soa` | ECS with one column per field | hand-written columns | done | 0.94x |  |
| 118 | Engine-shaped workloads | `ecs_world` | std::ecs: spawn, query, churn | EnTT | done |  |  |
| 119 | Engine-shaped workloads | `events` | std::event::bus with 100 handlers | std::function vector, Boost.Signals2 | done | 1.08x (cloud) |  |
| 120 | Engine-shaped workloads | `ecs_queries_mixed` | queries over 3-5 components, sparse matches | plain C++ (a struct per entity), EnTT | done | 0.31x (cloud) |  |
| 121 | Engine-shaped workloads | `ecs_structural_changes` | add/remove components every frame | plain C++ (slots and a free list), EnTT | done | 1.31x (cloud) |  |
| 122 | Engine-shaped workloads | `scene_graph_update` | transform hierarchy, 100k nodes | hand-written C++ | done | 0.86x (cloud) |  |
| 123 | Engine-shaped workloads | `animation_sampling` | sample and blend skeletal clips (std::anim) | ozz-animation | blocked |  | std has no animation module (animation is Gluttony's) |
| 124 | Engine-shaped workloads | `fsm_dispatch` | std::fsm, 10k state machines | the same data machine in C++, a switch | done | 1.18x (cloud) | `switch` (a machine written as code) is shown but not counted as the fastest |
| 125 | Engine-shaped workloads | `asset_load` | load and parse a mixed asset pack (std::asset) | the same container format written in C++ | done | 2.16x (cloud) |  |
| 126 | Engine-shaped workloads | `ui_layout` | lay out 10k widgets (std::ui) | - (Edax only) | done |  | Edax only: there to catch changes in std::ui's time |
| 127 | Engine-shaped workloads | `event_queue_deferred` | queued and cross-thread events (std::event::router) | a mutex queue with deques, entt::dispatcher | done | 0.62x (cloud) | events of up to 8 plain bytes travel inside the parcel (no heap block per event and inbox), parcels are borrowed on the way to the inboxes, the routes of the last four types are kept; was 5.79x (cloud). Left: 64-byte parcels, an atomic load and store per inbox and event |
| 128 | Engine-shaped workloads | `frame_simulation` | ECS update, culling, sorting, command recording | the same frame in plain C++ | done | 0.71x (cloud) |  |
| 129 | Compiler-side | `compile_time_script` | bench/compile_time.py: cold and warm builds | - | done (separate script) |  |  |
| 130 | Compiler-side | `compile_hello` | cold and warm compile of a tiny program | g++ -O0 | done | 2.4x (cloud) | cold debug build; was 7.7x: half of std::string and std::darray was compiled for std::trace's start |
| 131 | Compiler-side | `compile_template_heavy` | many template instantiations | g++ -O0 | done | 0.52x (cloud) |  |
| 132 | Compiler-side | `compile_std_only` | import and check the full std library | - | done |  | Edax only (`edaxc check`) |
| 133 | Compiler-side | `incremental_rebuild` | one file touched in a 100-file project | g++ -O0 as make does it | done | 1.33x (cloud) | one of 100 modules changed; C++: that file compiled again and everything linked |
| 134 | Compiler-side | `binary_size` | release executable size for the same programs | g++ -O2 | done | 1.35x (cloud) | MB, not seconds |
| 135 | Compiler-side | `startup_time` | an empty main | g++ -O2 | done | 1.00x (cloud) | 200 starts of an empty program |
| 136 | Language features | `tuples_destructure` | 30M tuple returns taken apart; 2M pairs destructured 20 times | std::tuple, structured bindings | done | 0.85x (cloud) |  |
| 137 | Language features | `enum_payloads` | 4M instructions of a payload enum matched by a stack machine, 10 times | std::variant + std::visit | done | 1.02x (cloud) |  |
| 138 | Language features | `class_inheritance` | 1M objects of 3 classes 2 levels deep: virtual calls, a base call, cast::dynamic, 40 passes | virtual functions, dynamic_cast | done | 0.58x (cloud) |  |
| 139 | Language features | `operator_overloading` | a complex type drawing a 1200x800 Mandelbrot set, a 16.16 fixed-point type | the same types with C++ operators | done | 0.98x (cloud) |  |
| 140 | Language features | `parameter_packs` | a variadic hash over 4 and 6 values of mixed types, 20M calls | a fold expression | done | 1.00x (cloud) |  |
| 141 | Language features | `distinct_types` | 20k bodies in distinct meters and speed types, 20000 steps | plain float | done | 0.81x (cloud) |  |
| 142 | Language features | `option_niches` | 2M option<unique_ptr> and 4M option<nonzero<u32>>, 20 passes | std::optional; a nullable unique_ptr and 0 | done | 1.09x (cloud) |  |
| 143 | Language features | `raw_pointers` | raw_ptr reads, writes and a strided gather over 4M u32, 50 passes | C pointers | done | 1.13x (cloud) |  |
| 144 | Language features | `extern_c_calls` | 5M atol, 10M memcmp and 10M strlen calls through extern(c) | the same libc calls | done | 1.08x (cloud) | the memcmp result is tallied without a branch, as the C++ side does; was 1.67x (cloud). Left: atol is a call into libc, glibc's header makes it strtol |
| 145 | Language features | `c_library_calls` | std::c_library: libm loaded at run time, 30M cos and hypot calls | dlopen + dlsym | done | 1.10x (cloud) |  |
| 146 | Language features | `thread_locals_globals` | 4 threads, 60M calls each changing thread_local variables | thread_local | done | 0.95x (cloud) |  |
| 147 | Language features | `resumable_await` | 1000 boxed resumables, 20000 awaits each, polled round-robin | C++20 coroutines | done | 0.73x (cloud) |  |
| 148 | Language features | `small_floats` | f16 dot products of 1M pairs; 20M f8e4m3 and f8e5m2 round trips | _Float16; the f8 conversions by hand | done | 0.95x (cloud) |  |
| 149 | Language features | `float128` | 3M f128 divisions and sqrt | __float128 + libquadmath | done | 1.03x (cloud) |  |
| 150 | Language features | `bit_builtins` | count_ones, leading/trailing zeros, rotates on 50M values | <bit> | done | 0.88x (cloud) |  |
| 151 | Language features | `integer_division` | 40M checked i64 divisions and remainders; u32 by constants | C++ (no checks) | done | 1.05x (cloud) | `a / d` and `a % d` share one divide; was 1.70x (cloud) |
| 152 | Language features | `destructors_raii` | 100M objects with a destructor made and dropped; a darray of 1M cleared 30 times | C++ destructors | done | 1.21x (cloud) | a call that can only panic no longer makes the loop load and store the global the destructor adds to; was 1.80x (cloud) |
| 153 | Language features | `span_slicing` | divide-and-conquer sums with split_at; 8-element windows with slice | std::span | done | 1.16x (cloud) |  |
| 154 | Language features | `function_pointers` | 100M calls through a table of 8 std::fn_ptr | function pointers | done | 0.82x (cloud) |  |
| 155 | Strings and text | `small_strings` | 5M strings of 1 to 22 letters built, compared, cloned (SSO) | std::string | done | 0.75x (cloud) |  |
| 156 | Strings and text | `string_ops` | str methods on 200k CSV-like lines: split, trim, starts/ends_with, contains, find, slice, parse | std::string_view, from_chars | done | 0.91x (cloud) | str::split uses memchr; was 2.9x |
| 157 | Strings and text | `sort_strings` | 1M short strings sorted 3 times, then sort_by length | std::sort | done | 0.65x (cloud) |  |
| 158 | Strings and text | `format_custom` | 300k f-strings with a formattable type, a derived one, width, hex, precision | std::formatter specializations | done | 1.30x (cloud) |  |
| 159 | Strings and text | `uuid_ops` | 500k version-5 UUIDs to text and parsed back; 500k random ones | Boost.Uuid | done | 0.97x (cloud) |  |
| 160 | Containers and algorithms | `darray_ops` | retain, insert/remove in the middle, swap_remove, append, contains, truncate/resize, drain | std::vector | done | 1.26x (cloud) |  |
| 161 | Containers and algorithms | `hash_map_iterate` | 1M-entry hash_map: 20 walks of entries(), 3 copies, clear and refill | std::unordered_map, Abseil, Boost | done | 0.97x (cloud) | entries() and rehash walk a group of 16 slots at a time, clone() of number maps is two block copies; was 1.30x |
| 162 | Containers and algorithms | `derive_hash` | @std::derive::hashable struct keys: 500k inserts, 2M lookups | std::unordered_map, boost::unordered_flat_map | done | 1.22x (cloud) |  |
| 163 | Concurrency | `versioned_reads` | std::versioned: 2 readers x 5M reads while 20000 versions are published | atomic<shared_ptr>, shared_mutex | done | 1.57x (cloud) |  |
| 164 | Concurrency | `parallel_algorithms` | std::parallel transform, find, any, all on 10M i64; a parallel sort_by_key | OpenMP, __gnu_parallel | done | 0.67x (cloud) |  |
| 165 | I/O and system | `path_ops` | 300k paths joined and taken apart: parent, file name, stem, extension, normalized | std::filesystem::path | done | 0.49x (cloud) |  |
| 166 | I/O and system | `time_zones_civil` | 2M instants to civil time in Oslo, New York and UTC (tz database) | std::chrono::zoned time | done | 1.15x (cloud) | the instants stay within the tz database's transitions (the POSIX rule after 2037 is slower) |
| 167 | I/O and system | `trace_zones` | std::trace: 5M zones recorded and collected, 5M while off | a hand-written zone recorder | done | 1.03x (cloud) |  |
| 168 | Math, geometry and graphics | `decode_jpeg` | std::image::decode of a 1920x1080 JPEG, 20 times (time only) | libjpeg-turbo, stb_image | done | 3.72x (cloud) | Huffman codes through a 9-bit table, n bits at a time, an IDCT that skips zero rows; was 7.8x. libjpeg-turbo uses an integer SIMD IDCT |
| 169 | Math, geometry and graphics | `zlib_inflate` | std::image::inflate_zlib of 24 MB of text, 5 times | zlib | done | 0.99x (cloud) |  |
| 170 | Math, geometry and graphics | `depth_pyramid` | std::geometry::depth_pyramid of a 1920x1080 depth buffer, 30 times | the same pyramid in C++ | done | 0.3x (cloud) | the image is copied as a block and the levels are read and written through pointers; was 1.35x (cloud) |
| 171 | Math, geometry and graphics | `font_raster` | std::text::font: 62 glyphs as distance fields at 4 sizes, advance and kerning (time only) | stb_truetype | done | 0.99x (cloud) |  |
| 172 | Math, geometry and graphics | `render_graph` | std::graphics::graph: 30000 frames of 30 to 36 passes compiled and run | - (Edax only) | done |  |  |
| 173 | Math, geometry and graphics | `spirv_reflect` | std::graphics::spirv: two shaders read and reflected 50k times | - (Edax only) | done |  |  |
| 174 | Engine-shaped workloads | `ui_nodes` | std::ui::nodes: 30 frames of a 300-node editor | - (Edax only) | done |  |  |
| 175 | Compiler-side | `compile_time_eval` | cold build of compile/time_eval.ed: a sieve, 4096 xorshift values, a CRC table at compile time | g++ -O0 with constexpr | done | 1.98x (cloud) |  |
| 176 | Containers and algorithms | `select_median` | the median of 2M numbers and of 1M records by key | std::nth_element | done | 1.07x (cloud) | darray::select_nth, select_nth_by |
| 177 | Strings and text | `hash_text_lengths` | std::hash of text of 8, 24 and 200 bytes | std::hash<std::string_view> | done | 0.95x (cloud) | two hash functions: output not compared |
| 178 | Concurrency | `atomic_compare_exchange` | compare-exchange loops and exchange from 4 threads | std::atomic | done | 0.87x to 1.33x (cloud) | 4 threads on 2 cores: measure on the PC |
| 179 | I/O and system | `path_normalize` | 600k paths normalized, their file names | std::filesystem::path::lexically_normal | done | 0.54x (cloud) |  |
| 180 | Engine-shaped workloads | `pathfinding_astar` | A* on a 512x512 grid with walls, 300 paths, open list in std::priority_queue | std::priority_queue | done | 0.69x (cloud) |  |
| 181 | Engine-shaped workloads | `boids_spatial_grid` | 20k boids, 30 steps: cell lists by counting sort, neighbours from nine cells | hand-written C++ | done | 1.11x (cloud) | cell lists written in the benchmark |
| 182 | Engine-shaped workloads | `rigid_body_solver` | 4000 discs in a pile, 240 steps: pairs through a grid, eight rounds of sequential impulses over the contact list | hand-written C++ | done | 0.95x (cloud) |  |
| 183 | Engine-shaped workloads | `skeleton_pose_blend` | 4000 characters x 64 bones x 30 frames: two clips sampled, blended, multiplied down the hierarchy | hand-written C++ | done | 1.15x (cloud) | maths written in the benchmark so both sides use the same formulas; std has no animation module |
| 184 | Math, geometry and graphics | `skinning_vertices` | 300k vertices skinned by four of 128 bone matrices, 40 frames, separate x/y/z arrays | hand-written C++ | done | 0.94x (cloud) | was 1.44x with an index check per matrix element (14 per bone); a vertex's bones and weights and each matrix are slices now |
| 185 | Engine-shaped workloads | `render_queue_sort` | 16 frames of 500k draws: 64-bit sort keys packed by shifts, radix sort, batches counted | hand-written C++ | done | 1.09x (cloud) | radix sort written in the benchmark (std has none) |
| 186 | Engine-shaped workloads | `behavior_tree_tick` | a behaviour tree of 605 nodes in a flat array ticked 150 times for 20k agents (recursion, match over an enum) | enum class and switch | done | 1.12x (cloud) |  |
| 187 | Engine-shaped workloads | `voxel_raycast_dda` | 1.5M rays walked cell by cell through a 128^3 voxel world | hand-written C++ | done | 1.13x (cloud) |  |
| 188 | Engine-shaped workloads | `network_snapshot_delta` | 4096 entities, 1200 ticks: delta snapshots written and read with a bit writer and reader | hand-written C++ | done | 1.14x (cloud) | bit writer written in the benchmark (std has none) |
| 189 | Engine-shaped workloads | `tilemap_caves_flood` | 2048x2048 tile map: cellular automaton caves, flood fill with a stack, autotile masks | hand-written C++ | done | 0.88x (cloud) |  |
| 190 | Concurrency | `worker_thread_jobs` | 2M closures posted to a std::thread::worker | std::thread with a deque of std::function behind a mutex | done | 0.50x (cloud) | 2 cores in the cloud: measure on the PC |
| 191 | Strings and text | `text_scan_blocks` | 60k asset blocks (`material "name" { key = value; }`) read with std::text::read_blocks, eight times |  | done |  | no C++ version yet |
| 192 | Engine-shaped workloads | `graph_expressions` | eight std::graph expressions read once, worked out 300k times each with names looked up |  | done |  | no C++ version |
| 193 | Math, geometry and graphics | `modeling_boolean` | std::modeling: 36 boxes cut out of a slab, a tube joined, eight times |  | done |  | no C++ version |
| 194 | Math, geometry and graphics | `modeling_sdf_mesh` | std::modeling: 24 spheres joined smoothly, a box cut out, meshed with surface nets |  | done |  | no C++ version |
| 195 | Language features | `struct_by_value` | 64-byte structs passed and returned by value through three functions (one recursive), 10M times | C++ structs by value, by const reference | done | 0.34x (cloud) | 0.23x against by value; look at what Edax passes before trusting the number |
| 196 | Language features | `fixed_arrays_stencil` | life on std::array<std::array<u8, 66>, 66> boards inside a struct, 20000 generations | std::array of std::array | done | 1.07x (cloud) |  |
| 197 | Engine-shaped workloads | `terrain_erosion` | a 768x768 height field: four blur passes, 40 rounds of thermal erosion, normals | hand-written C++ | done | 0.79x (cloud) | was 1.28x with a check per neighbour; the rows are slices now |
| 198 | Engine-shaped workloads | `narrowphase_gjk` | GJK and SAT on 200k pairs of boxes and convex hulls | hand-written C++ | planned |  |  |
| 199 | Engine-shaped workloads | `flow_field_crowd` | four flow fields over a 512x512 grid (breadth-first search from the goal), each followed by 50k agents for 200 steps | hand-written C++ | done | 1.17x (cloud) |  |
| 200 | Engine-shaped workloads | `command_buffer_replay` | 20 frames of 1M render commands (an enum with payloads) recorded into one darray and replayed | std::variant, a byte buffer | done | 1.06x (cloud) | C++: std::variant, switch over index() |
| 201 | Engine-shaped workloads | `name_interning` | 50k path-like names to ids and back, 3M lookups | std::unordered_map, Abseil | done | 0.64x (cloud) | against std::unordered_map only so far |
| 202 | Engine-shaped workloads | `frame_fork_join` | a frame of 12 systems with dependencies run on the thread pool, 2000 frames | std::thread pool written in C++ | planned |  | task_graph times the graph alone |
| 203 | Engine-shaped workloads | `ecs_undo_history` | std::ecs::edit: 20k edits watched, undone and redone |  | planned |  | no C++ counterpart |
| 204 | Engine-shaped workloads | `graph_flow_run` | std::graph::flow: a script graph of 200 nodes run by its step line 100k times |  | planned |  | no C++ counterpart |
| 205 | Engine-shaped workloads | `save_game_roundtrip` | a world of 100k entities written to an archive and read back | Boost.Serialization | planned |  |  |
| 206 | Engine-shaped workloads | `sprite_batch_fill` | 200k sprites, 150 frames: moved, turned and written as four vertices each into one vertex buffer | hand-written C++ | done | 1.05x (cloud) |  |
| 207 | Engine-shaped workloads | `light_clustering` | 20k point lights binned into a 64x36x24 cluster grid, 30 frames (count, prefix sum, fill) | hand-written C++ | done | 1.09x (cloud) |  |
| 208 | Audio | `audio_bus_graph` | 64 voices into eight buses with a low-pass each, master soft-clipped, 100 s of audio in blocks of 256 | hand-written C++ | done | 0.98x (cloud) |  |
| 209 | I/O and system | `config_files` | std::config: a file of 60 lines read, asked, changed, written as text, 30k times |  | done |  | no C++ version yet |
| 210 | Language features | `closure_comparators` | 600k records sorted four times with sort_by and a closure that captures | std::sort with lambdas | done | 1.23x (cloud) | was 1.47x: std's sort made 30 % more comparisons than std::sort on input sorted by another key (pivot from nine samples now). The closure is still called, not inlined (always inlined: 1.15x) |
| 211 | Language features | `generic_containers_user_types` | darray, hash_map and option of a user type with a destructor: moves, drops, clones | std::vector, std::unordered_map | done | 0.87x (cloud) | was planned; the ids are scattered on both sides (std::hash of an integer is the integer, which suits ids in a row) |
| 212 | Language features | `match_on_text` | a match over 40 texts, 200k names looked up 40 times | std::unordered_map, an if chain | done | 0.71x (cloud) |  |
| 213 | Engine-shaped workloads | `narrowphase_sat` | 20M pairs of turned boxes through the separating axis test in 2D, the smallest overlap kept | hand-written C++ | done | 0.55x (cloud) | C++ takes the boxes by reference, Edax by value: look at the generated code |
| 214 | Language features | `wide_integers` | 40M products of two u64 in a u128 (checked), 6M u128 divisions and remainders, 20M steps of a 64.64 fixed-point filter in i128 | unsigned __int128 (no checks) | done | 1.06x (cloud) |  |
| 215 | Language features | `explicit_overflow` | std::checked_add/mul with `?`, std::saturating_add/sub/mul on 16-bit samples, wrapping operators in a hash; 1M values, 60 passes | __builtin_*_overflow, clamping | done | 1.12x (cloud) |  |
| 216 | Language features | `cast_conversions` | cast::saturate, cast::checked, cast::truncate, cast::round and widening over 1M values, 60 passes | std::clamp, static_cast | done | 0.28x (cloud) |  |
| 217 | Language features | `bit_casts` | std::bit_cast between floats, integers and an RGBA struct, 4M values, 20 passes | std::bit_cast | done | 0.56x (cloud) |  |
| 218 | Language features | `text_chars` | str::chars of 2 MB of mixed UTF-8, each char in a class by a match over char ranges, cast::checked<char>, 40 passes | UTF-8 decoded by hand | done | 1.50x (cloud) |  |
| 219 | Language features | `nested_patterns` | tuple, struct, range and guard patterns over 2M payload events, `is` with a guard, 25 passes | std::variant, get_if | done | 0.99x (cloud) |  |
| 220 | Language features | `unions` | 4M unions of u32, f32 and four bytes written and read by a tag, 20 passes | a C++ union | done | 0.84x (cloud) |  |
| 221 | Language features | `packed_structs` | 3M packed 14-byte records changed in place, copied to a 32-byte aligned struct, 20 passes | __attribute__((packed)), alignas | done | 0.64x (cloud) |  |
| 222 | Language features | `inline_functions` | std::inline_function with 32 bytes of captures: 20M calls, 2M replaced | std::function | done | 0.49x (cloud) |  |
| 223 | Language features | `dispatch_hints` | @std::dispatch_hint on 160M interface calls, nine tenths of one type | virtual calls, a typeid compare by hand | done | 0.88x (cloud) |  |
| 224 | Language features | `interface_queries` | cast::dynamic from one interface to two others, 200k objects of four types, 25 passes | dynamic_cast across bases | done | 0.28x (cloud) |  |
| 225 | Language features | `interface_templates` | an interface template with default methods, called through source<u64>& | a class template with virtual functions | done | 0.88x (cloud) |  |
| 226 | Language features | `associated_types` | a filter over a map over a source, generic over `type element`, 200M elements | templates with nested using | done | 1.21x (cloud) | found a compiler bug (E6001 for `type element = S::element;` of a wrapped implementer), fixed |
| 227 | Language features | `operator_interfaces` | bezier curves constrained on std::addable and std::multipliable over f32, a vector and a distinct type; `implement` of an interface; 40M evaluations | C++20 concepts | done | 0.91x (cloud) |  |
| 228 | Language features | `checked_distinct_types` | 100M casts to two distinct types with a check | classes whose constructors test | done | 1.09x (cloud) |  |
| 229 | Language features | `value_packs` | tensor<f32, 16, 24, 32> indexed by walking `usize... N`, a 3D blur, 6000 rounds | a template over size_t... | done | 0.33x (cloud) | was 14x: the panics of three checked additions made the index function too big to inline |
| 230 | Language features | `call_site_parameters` | 100M calls with `compile_time` and `implicit std::call_site` parameters | std::source_location | done | 0.54x (cloud) |  |
| 231 | Language features | `singletons` | 40M calls of free functions changing the fields of two singletons | namespace-scope objects | done | 0.83x (cloud) |  |
| 232 | Language features | `boxed_generators` | a recursive generator over a tree of 111111 nodes, std::boxed_generator per node, 50 walks | C++20 coroutines | done | 1.03x (cloud) |  |
| 233 | Language features | `run_time_checks` | `run_time check` with formatted messages in small accessors of a tile grid, 117M calls | if and abort | done | 1.02x (cloud) |  |
| 234 | Language features | `annotated_functions` | 60M calls of functions with a `wrap` annotation, a `generate`d validator over 20M structs | written out by hand | done | 0.62x (cloud) |  |
| 235 | Language features | `simd_multiversion` | @std::simd::multiversion with std::simd::blocks: a gain and an integer sum over 4096 values, 200k times | target_clones | done | 1.44x (cloud) | was 5.5x: every block was loaded and stored with a mask |
| 236 | Language features | `float_modes` | @std::float_mode: sum, dot product and variance of 1M f32 reordered, 300 rounds | -fassociative-math per function | done | 0.93x (cloud) |  |
| 237 | Language features | `float_methods` | floor, ceil, trunc, min, max, clamp, abs, sqrt, copysign, is_finite over 1M f32, 40 rounds; 40M mul_add | <cmath> | done | 1.05x (cloud) |  |
| 238 | Language features | `view_structs` | a tokenizer in a view struct handing out tokens that borrow the text, 14 MB, 8 passes | std::string_view | done | 1.01x (cloud) |  |
| 239 | Language features | `mutable_captures` | two lambdas with `[mut state = ...]` over 100M samples, retain with a counting predicate | mutable lambdas | done | 1.01x (cloud) |  |
| 240 | Language features | `tuple_references` | a method returning a tuple of two field references, `for (auto (a, b) : list)` over 1M tuples, 60 passes | std::tuple of references, structured bindings | done | 1.20x (cloud) |  |
| 241 | Language features | `derive_ordered` | @std::derive::ordered on a four-field struct: 20M compares, a sort of 1M, tree_map keys | a defaulted operator<=> | done | 0.87x (cloud) |  |
| 242 | Language features | `loop_forms` | inclusive ranges, nested loops with break and continue, while, a darray walked by reference and taken apart by `move` | for, while | done | 0.85x (cloud) |  |
| 243 | Language features | `take_and_replace` | std::take, std::replace and std::swap on fields, 20M operations | std::exchange, std::swap | done | 0.91x (cloud) |  |
| 244 | Language features | `prefetch_lookups` | darray::prefetch: 24M scattered reads from 128 MB | __builtin_prefetch | done | 0.88x (cloud) |  |
| 245 | Language features | `consuming_methods` | a builder moved through five `move` methods 10M times, 20M @std::must_consume tickets | rvalue-qualified methods | done | 0.42x (cloud) |  |
| 246 | Language features | `list_literals` | arrays, spans and SIMD vectors written as lists of run-time values, 30M times | std::array, SSE | done | 0.83x (cloud) |  |
| 247 | Language features | `any_references` | std::any_ref and std::any_mut through a table of function pointers, 60M times | void* with a type_info | done | 0.72x (cloud) |  |
| 248 | Language features | `enum_names` | std::meta::name_of 24M times and from_name 6M times over an enum of 24 keys | a switch, a chain of compares | done | 0.98x (cloud) |  |
| 249 | Language features | `runtime_type_info` | std::meta::find_type, field by name, writing through the offset, 40M times | a table written by hand | done | 0.42x (cloud) |  |
| 250 | Language features | `command_registry` | std::meta::functions_with: 20M texts matched against 12 annotated functions and the function called | a table of names and function pointers | done | 0.52x (cloud) |  |
| 251 | Strings and text | `text_replace` | str::replace, replace_first, count and rfind on 100k paths and a 4 MB text, 20 rounds | std::string::find in a loop | done | 0.99x (cloud) | was 1.5x |
| 252 | Containers and algorithms | `stable_hash` | std::stable_hash: 60M steps, 4M names, a 16 MB buffer | FNV-1a by hand | done | 1.04x (cloud) |  |
| 253 | Memory and ownership | `retire_queue` | std::retire_queue: 10M values of a class with a destructor, 2000 a frame, freed three frames later | std::deque | done | 0.64x (cloud) | was 1.66x: every release built the queue again |
| 254 | Compiler-side | `compile_second_program` | cold build of compile/time_eval.ed after another program was built: the objects of std are in the cache | g++ -O0 | done | 0.95x (cloud) | std was compiled again for every program: its units carried the program's name; was 1.44x before programs without zones and heap memory were built without std::trace |
| 255 | Containers and algorithms | `small_list_growth` | many small darrays pushed one by one from empty, some alive together | std::vector | done | 0.61x (cloud) | was 0.85x: small blocks grow with malloc and free, which glibc serves per thread, instead of realloc |
| 256 | I/O and system | `serialize_yaml` | std::serialize::yaml: a scene of 20k entities to YAML text and back | libyaml, hand-written | done | 0.28x against libyaml, 5.6x against a reader of this one shape (cloud) | a tree of nodes in between, as libyaml's |
| 257 | I/O and system | `serialize_binary` | std::serialize::binary: 100k items, a call per field, a section and a list | the same format by hand | done | 0.88x (cloud) |  |

## Coverage

Every part of the language and of std, and the benchmarks that time it.

| Language feature | Benchmarks |
|---|---|
| Integers, checked arithmetic, division | `checked_math`, `overflow_checks_cost`, `integer_division`, `bit_builtins`, `wide_integers` (i128, u128), `explicit_overflow` (checked_, saturating_, wrapping) |
| Floats: f16, f8, f32, f64, f128, their methods, @std::float_mode | `small_floats`, `float128`, `generic_math`, `particles`, `float_methods`, `float_modes` |
| Casts, std::bit_cast | `cast_conversions`, `bit_casts`, `class_inheritance` and `interface_queries` (cast::dynamic) |
| `char` and text literals | `text_chars`, `match_on_text` |
| Control flow, loops, recursion | `loop_forms`, `recursion`, `pattern_match_dense`, `auto_vectorize` |
| Tuples, destructuring, list literals | `tuples_destructure`, `tuple_references`, `list_literals` |
| Structs, classes, destructors | `destructors_raii`, `move_heavy`, `unique_ptr_tree`, `generic_containers_user_types` |
| Memory layout: @std::layout, unions | `packed_structs`, `unions` |
| Inheritance, virtual functions, cast::dynamic | `class_inheritance`, `virtual_calls` |
| Interfaces: static and dynamic dispatch, templates, default methods, `implement`, @std::dispatch_hint | `interface_static_dispatch`, `virtual_calls`, `variant_calls`, `interface_templates`, `interface_queries`, `operator_interfaces`, `dispatch_hints` |
| Enums with payloads, match, `is`, nested patterns, guards | `enum_payloads`, `pattern_match_dense`, `nested_patterns`, `match_on_text`, `errors` |
| Operators on user types | `operator_overloading`, `derive_ordered` |
| Distinct types, also with a check | `distinct_types`, `checked_distinct_types` |
| Options and niches | `option_niches`, `optional_chains` |
| Ownership, moves, references, consuming methods, @std::must_consume, views | `move_heavy`, `unique_ptr_tree`, `weak_pointers`, `shared_pointers`, `consuming_methods`, `take_and_replace`, `view_structs` |
| Singletons | `singletons` |
| Spans, slices, prefetching | `span_slicing`, `binary_search`, `prefetch_lookups` |
| Raw pointers, unsafe | `raw_pointers` |
| Lambdas, captures, std::fn_ptr, std::inline_function | `closures_capture`, `callbacks`, `function_pointers`, `mutable_captures`, `inline_functions`, `closure_comparators` |
| `compile_time` and `implicit` parameters, std::call_site | `call_site_parameters` |
| Templates: packs, value packs, associated types, constraints | `generic_math`, `parameter_packs`, `value_packs`, `associated_types`, `operator_interfaces`, `compile_template_heavy` |
| Compile-time evaluation, reflection, derive | `compile_time_tables`, `compile_time_eval`, `reflection`, `derive_hash`, `derive_ordered`, `format_custom`, `enum_names`, `command_registry` (functions_with), `runtime_type_info` (@std::reflect), `ecs_soa` (generated fields) |
| Annotations of your own (`wrap`, `generate`) | `annotated_functions` |
| Generators, resumables (await) | `generators`, `coroutine_pipeline`, `boxed_generators`, `resumable_await` |
| Fibers | `fibers`, `fiber_scheduler` |
| Thread-local and global variables | `thread_locals_globals` |
| SIMD | `simd_explicit`, `simd_multiversion` (blocks, multiversion), `auto_vectorize` |
| Bounds and overflow checks, `run_time check` | `bounds_checks_cost`, `overflow_checks_cost`, `run_time_checks` |
| C interop: extern(c), std::c_library | `extern_c_calls`, `c_library_calls` |
| Errors: result and ? | `errors`, `optional_chains` |
| Modules, build | `incremental_rebuild`, `compile_hello`, `compile_second_program`, `compile_std_only`, `binary_size`, `startup_time` |

| std module | Benchmarks |
|---|---|
| darray, array, bitset, span | `vec_push_sum`, `darray_ops`, `small_list_growth`, `small_vector`, `bitset_sieve`, `span_slicing` |
| string, str, format | `string_build`, `small_strings`, `string_ops`, `string_find`, `string_split_join`, `case_convert`, `utf8_decode`, `format`, `format_custom`, `number_format`, `number_parse`, `text_parse`, `text_chars`, `text_replace` |
| hash_map, tree_map | `hash_int`, `hash_words`, `hash_map_erase`, `hash_map_big_values`, `hash_set_strings`, `hash_map_iterate`, `derive_hash`, `tree_map`, `lru_cache` |
| sort, sort_by_key, algorithms | `sort`, `sort_by_key`, `stable_sort_records`, `sort_strings`, `top_k`, `set_operations`, `binary_search`, `select_median` |
| handle_pool, retire_queue, versioned, uuid, any_ref, stable_hash | `handles`, `retire_queue`, `versioned_reads`, `uuid_ops`, `any_references`, `stable_hash` |
| Allocators, arena, smart pointers | `arena_alloc`, `frame_alloc`, `pool_alloc`, `shared_pointers`, `weak_pointers`, `unique_ptr_tree` |
| thread, atomic, mutex, rw_mutex, condition, channel, thread_pool, parallel | `atomic_counter`, `mutex_contention`, `rw_lock`, `condition_variable_pingpong`, `channels`, `mpmc_queue`, `spsc_ring`, `thread_spawn`, `thread_pool`, `parallel_for`, `parallel_reduce`, `parallel_sort`, `parallel_algorithms`, `task_graph` |
| fiber | `fibers`, `fiber_scheduler` |
| filesystem, process, env, time | `file_read_big`, `file_write_many`, `directory_walk`, `mmap_read`, `path_ops`, `path_normalize`, `process_spawn`, `env_and_time`, `time_zones_civil` |
| args, archive, serialize, log, trace | `arguments`, `archive`, `serialize_yaml`, `serialize_binary`, `logging`, `trace_zones` |
| asset, event, fsm, ecs | `asset_load`, `events`, `event_queue_deferred`, `fsm_dispatch`, `ecs`, `ecs_soa`, `ecs_world`, `ecs_queries_mixed`, `ecs_structural_changes`, `frame_simulation` |
| math, math::noise, math::ease, math::pack, math::random | `math_scene`, `matrix_multiply`, `quaternion_slerp`, `ray_triangle`, `frustum_culling`, `noise_generation`, `easing_curves`, `pack_unpack`, `random`, `bvh_build_and_query`, `collision_broadphase`, `mesh_processing`, `scene_graph_update` |
| geometry | `geometry_bounds`, `depth_pyramid` |
| image (PNG, QOI, JPEG, zlib) | `decode_png`, `image_encode_png`, `qoi_encode_decode`, `decode_jpeg`, `zlib_inflate`, `image_resize`, `color_convert` |
| audio | `decode_flac`, `decode_mp3`, `decode_vorbis`, `resample`, `mixer_voices`, `effects_chain`, `spatial_audio`, `synth_oscillators`, `wav_qoa_codecs`, `fft` |
| text::font | `font_raster` |
| graphics: graph, spirv | `render_graph`, `spirv_reflect` |
| ui: immediate, plot, nodes | `ui_layout`, `plot_decimate`, `ui_nodes` |

Not timed, and why:
- `std::windowing`, `std::graphics::vulkan`, `std::ui::vulkan` and `std::ui::opengl` need a display or a GPU, which a benchmark run can't count on.
- `std::audio`'s ALSA and PipeWire output needs a sound device.
- `std::hot_reload` and `std::plugin` need a plugin built next to the program (`hot_reload_swap` is blocked on that).
- `std::ui::dock` and `std::ui::styled` sit on the same layout code as `ui_layout`.

### What an engine does in a frame, and the benchmark that times it

The language is meant for engines and games, so every row here should have a benchmark; `planned` ones are in the table above.

| Engine or game work | Benchmarks |
|---|---|
| Entities and components | `ecs`, `ecs_world`, `ecs_soa`, `ecs_queries_mixed`, `ecs_structural_changes`, `handles` |
| Transforms and scene | `scene_graph_update`, `frustum_culling`, `bvh_build_and_query`, `math_scene` |
| Animation | `skeleton_pose_blend`, `skinning_vertices`, `quaternion_slerp`, `easing_curves` |
| Physics | `rigid_body_solver`, `collision_broadphase`, `ray_triangle`, `voxel_raycast_dda`; `narrowphase_sat`; planned `narrowphase_gjk` |
| Rendering on the CPU | `render_queue_sort`, `render_graph`, `depth_pyramid`, `particles`, `mesh_processing`, `light_clustering`, `sprite_batch_fill`, `command_buffer_replay` |
| Game AI | `pathfinding_astar`, `behavior_tree_tick`, `boids_spatial_grid`, `fsm_dispatch`, `flow_field_crowd` |
| World generation | `tilemap_caves_flood`, `noise_generation`, `modeling_boolean`, `modeling_sdf_mesh`, `terrain_erosion` |
| Networking | `network_snapshot_delta`, `pack_unpack` |
| Scripting and tools | `graph_expressions`, `pattern_match_dense`, `ui_layout`, `ui_nodes`; planned `graph_flow_run`, `ecs_undo_history` |
| Assets and saving | `asset_load`, `text_scan_blocks`, `archive`, `serialize_yaml`, `serialize_binary`, `image_encode_png`, `qoi_encode_decode`; `name_interning`, `config_files`; planned `save_game_roundtrip` |
| Frame and threads | `frame_simulation`, `frame_alloc`, `task_graph`, `thread_pool`, `worker_thread_jobs`, `fiber_scheduler`, `events`, `event_queue_deferred`; planned `frame_fork_join` |
| Audio | `mixer_voices`, `effects_chain`, `spatial_audio`, `resample`, `audio_bus_graph` |

## Gaps in std these benchmarks found

Benchmarks that had to write the container in Edax themselves, because std has none (std now has
`select_nth`/`partial_sort`, `hash_map::clone()` and zero padding `{x:02}`, which `top_k`,
`hash_map_iterate` and `format_custom` found missing, and `std::deque` and `std::priority_queue`, which `deque_queue` and
`priority_queue` use now, and `std::pool`, which `pool_alloc` uses now):

- An inline-storage vector (`small_vector`)
- A flat (sorted array) map (`flat_map`)
- A hash set (`hash_set_strings` uses `hash_map` with empty values)
- A dynamic bitset, and `and`/`or`/`xor` on `std::bitset` (`bitset_sieve`)
- Binary search on sorted spans: `lower_bound`, `upper_bound` (`binary_search`)
- Set operations on sorted ranges (`set_operations`)
- A linked list, intrusive or not (`lru_cache`)
- A bounding volume hierarchy (`bvh_build_and_query`)
- An FFT (`fft`)
- JSON, regular expressions and a copy-on-write buffer (`json_parse`, `json_write`, `regex`, `copy_on_write`: blocked)
- Animation clips and skeletons (`animation_sampling`: blocked; that lives in Gluttony)
- A radix sort (`render_queue_sort`)
- A bit writer and reader (`network_snapshot_delta`)
- Cell lists for neighbour searches (`boids_spatial_grid`, `rigid_body_solver`)
