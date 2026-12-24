# Tracing: `std::trace`

`std::trace` records what a program does, and when: zones (a scope's begin and end on its thread), frames, counters, messages, GPU work and the heap. `std::trace::capture` collects the records into lanes, keeps the newest seconds and computes statistics or a Chrome trace file. `std::ui::profiler` shows a capture: a timeline and a table.

```edax
void update(mut world& w) {
    std::trace::zone z = std::trace::begin();               // a zone named after the function
    {
        std::trace::zone physics = std::trace::begin("physics");
        step(mut w);
    }
    std::trace::counter("bodies", cast<f64>(w.bodies()));
}

@std::trace::profile                                        // the whole function is a zone
void load_level(std::str name) { ... }

std::trace::frame();                                        // once per frame, at its end
```

## Rules

### Two switches
- **The build** compiles tracing in or out:
  - by default, it is in for every mode but plain `release` (`release_with_debug_info`, the mode for profiling, keeps it);
  - `-Dtracing=on|off` on the command line, once build.ed called `std::trace::add_options(mut g, target)`;
  - `std::trace::set_mode(mut g, t, on)` in build.ed, and `set_mode(mut g, t, "physics/**", off)` for some files only.

  The order is the file's setting, then `-Dtracing`, then the target's, then the mode. **Compiled out, a zone is nothing**: no code, no data, no check. `std::trace::compiled()` says which, at compile time.
- **The program** starts and stops recording while it runs: `std::trace::enable()`, `disable()`, `enabled()`, or `EDAX_TRACE=1` at start.
  - Compiled in but not recording, a zone costs one load and one well-predicted branch (with optimization; a debug build calls a function).
  - `disable()` lets zones that are open record their end.

### Recording
| Call | Records |
|---|---|
| `std::trace::begin()` | A zone named after the calling function, until the `zone`'s scope ends |
| `std::trace::begin("name")` | A zone with a compile-time name |
| `std::trace::begin_named(name)` | A zone named at run time: a `std::static_str` (an ECS system's name, a render pass's, `intern(text)`) |
| `@std::trace::profile`, `@std::trace::profile{ .name = "..." }` | The whole function as a zone (an annotation that wraps the body) |
| `std::trace::frame()`, `frame("render")` | The end of a frame; named marks are frames of their own |
| `std::trace::counter("name", value)`, `counter_named(name, value)` | One sample of a value over time |
| `std::trace::message(text)` | A text at this moment (copied, the first 1024 bytes) |
| `std::trace::gpu_zone(name, begin_ns, end_ns, lane)` | Work on the GPU, already on the trace clock |
| `std::trace::intern(text)` | A run-time text that lives as long as the process, for `begin_named` (takes a lock: once per name, not per zone) |
| `std::trace::now_ns()` | The trace clock: CLOCK_MONOTONIC nanoseconds |

- **A `zone` ends on the thread it began on**: it is `std::thread_bound`.
- **Zones nest**: a zone begun inside another is its child, also across the program and its plugins on one thread.
- **Every record carries its call site**: function, file and line come from `std::call_site`. A key is computed at compile time from them and the name, so a zone's record is 16 bytes: the time and the key. A thread writes a site's names the first time it uses the key.

### How it is fast
- **Time stamps** are the CPU's counter: `std::raw::cycle_counter()`, which is `rdtsc` on x86-64 and `cntvct_el0` on AArch64. A collector turns them into nanoseconds.
- **Each thread writes into a ring of its own**, made on its first record:
  - 65536 slots of 16 bytes by default (`std::trace::set_buffer_slots`);
  - no lock, no allocation and no system call per record: plain stores, then one release store of the new head;
  - when the ring is full, records are dropped and counted (`std::trace::dropped()`), never waited for;
  - every open zone keeps a slot for its end, so a zone that began is always closed.
- **A collector drains the rings**, usually once a frame. It reads the records up to each ring's head and gives them to a `std::trace::reader`; the threads keep recording meanwhile.
- **The heap** is counted per thread when `std::trace::allocations_compiled()` (`-Dtrace_allocations=on|off`; on with tracing):
  - edaxc then sends `std::raw::allocate`, `reallocate` and `free` through std's heap functions, which add the block sizes (`malloc_usable_size`) to the thread's totals while recording;
  - not recording, an allocation costs one more load and branch.
- Measured on an x86-64 cloud VM (`release_with_debug_info`, loops of 4 million zones):

  | Case | Cost per zone |
  |---|---|
  | Compiled out | nothing (the loop compiles to the same code) |
  | Compiled in, not recording | ~1 ns |
  | Recording | ~26 ns, of which two `rdtsc` are ~23 ns on that VM (bare metal is several times faster) |
  | Draining by the collector | ~5 ns |

### Plugins and the process
- **Each binary has its own copy of std**: the program and every plugin. Each copy of `std::trace` joins one recording per process when it is loaded:
  - the first copy makes the *hub* and announces it in `EDAX_TRACE_HUB` (pid, a stamp of the process image, address);
  - the others find it there, and a fork or exec doesn't take a stale one;
  - `enable()` in any copy switches every copy.
  - a binary that has nothing to record (no zone, no heap memory it counts, no collector) is built without its copy: hello stays small.
- **A plugin's records may point at its texts.** Unloading a plugin (`~std::plugin_library`) first copies the texts of records not yet drained (`std::trace::release_library`), and frees its threads' rings once drained.
- **A thread that ends** leaves its ring to be drained, then freed.

### std records by itself
| Where | Zone |
|---|---|
| `std::thread_pool::spawn` tasks | Named after the function that spawned them |
| `for_chunks`, `for_index_chunks`, `reduce_chunks` chunks | "parallel chunk" |
| `std::ecs::world` systems | Named after the system |
| `std::graphics::graph::vulkan_graph` | One GPU zone per timed pass, on GPU lane 0 |

The render graph's GPU times are put on the trace clock by an offset: a frame can't start on the GPU before it was recorded on the CPU, so the largest (recorded − first timestamp) of the last 512 frames is used. That is exact for frames the GPU started at once, and a bound for the others.

### Collecting: `std::trace::capture`
Loaded for programs that name `std::trace::capture` or `std::ui::profiler`.
```edax
mut std::trace::capture c = std::trace::capture::make(std::trace::capture_options{ .keep_seconds = 10.0 });
std::trace::enable();
while (running) {
    update();
    std::trace::frame();
    c.collect();                                            // once a frame
}
std::filesystem::write_text(path, c.to_chrome_json());     // ui.perfetto.dev and chrome://tracing open it
```
- `collect()` drains, puts each thread's begins and ends in time order (a thread may write into several rings: the program's and plugins'), and builds `zone_span`s: start, stop, own time (without nested zones), site and depth.
- It keeps what ended in the last `keep_seconds` (and at most `max_zones` zones), and samples the heap as the counters "heap: bytes" (allocated minus freed since recording started) and "heap: allocations" (per collect).
- `lanes()` gives a lane per thread (`id`, `name`, `zones` in the order they ended, `depth`, `longest`) and per GPU queue (`gpu`); `lane.first_ending_after(t)` finds the zones of a view.
- `frames()`, `counters()`, `messages()`, `sites()`, `site(i)`, `first_time()`, `last_time()`, `zone_count()`, `dropped()`.
- `stats(from, to)` gives count, total, own, shortest and longest per site, for the zones that start in the stretch. `frame_milliseconds(n)` gives the newest frame times.
- `to_chrome_json()` writes Chrome's trace event format: complete events per thread (process "CPU") and GPU queue (process "GPU"), counters, frame marks and messages.

A second collector (one that watches on a thread of its own, or reads a file) hands its records to a capture through the functions of `std::trace::reader` and then calls `c.take_in()` in place of `collect()`: nothing is drained, nothing old goes. The recorder tells the name of a thread or site only once, to whoever drains then, so such a collector starts with `c.tell_names(mut mine)`.

### Showing: `std::ui::profiler`
```edax
mut std::ui::profiler::view_state v = default;
std::ui::profiler::timeline(mut w, c, mut v, 420.0);
std::ui::profiler::statistics(mut w, c, mut v, 220.0);
```
- **`timeline`** shows, from the top:
  - a strip of every kept frame (bars by duration: green to 16.7 ms, amber to 33.3 ms, red above), with the view's part outlined;
  - a time ruler;
  - a lane per thread, then the GPU lanes (zones by depth, coloured by name, frame boundaries as lines);
  - the counters as steps.

  Zones narrower than two pixels are drawn as merged grey runs, and only the zones of the view are visited.
- **Using it:**
  - the wheel zooms around the cursor; Shift + wheel scrolls the lanes;
  - a drag pans; Shift + drag selects a stretch of time;
  - a click selects a zone (its site is highlighted everywhere), and hovering shows its name, duration, own time, function and line;
  - the view stays near the data: at most nine tenths of it before the first record or after the newest;
  - a double-click fits everything; a click in the frame strip moves the view there;
  - `follow` keeps the newest frames in sight (panning turns it off), and the first frames set the width to about three of them.
- **`statistics`** is the table of the selection (or of the view): zone, count, total, own, mean and longest. A click on a header sorts, a click on a row highlights the zone.

## Planned (not implemented yet)
- Calibrated GPU timestamps (`VK_KHR_calibrated_timestamps`) where the device has them, and GPU queues other than the graphics one.
- Lock contention, waits on futexes and context switches as zones of their own.
- A Tracy-protocol sink, for the Tracy profiler.
- Saving and loading captures in a binary format of their own.

## Rationale
- **Two switches.** A run-time switch can't be free: a zone that may record must at least look at the switch. The build switch is the way to pay nothing, and per-file settings keep a hot inner loop out of a traced build.
- **Keys from call sites.** A record of 16 bytes means fewer stores, and less memory traffic, per zone. The names are written once per thread and key, so a run-time cache of 256 keys per thread decides it, without a lock or a table shared by threads.
- **One recording per process, found through the environment.** A plugin can't reach the program's globals, and its singletons run when it is loaded. A variable of the process is the one place every copy of std can look at then. The stamp of the process image (AT_RANDOM) keeps an exec from taking the old address.
- **Dropping instead of waiting.** A profiler that blocks the program when a ring is full changes what it measures. A dropped record is counted, and the collector decides how often it drains.
