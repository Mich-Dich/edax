# Edax examples

Programs that show what Edax 0.8.0 can do. Most are a single `.ed` file (plus a module or
two); `build.ed` builds them all. `harbour` is a project of its own, for the engine.

```bash
cmake --build build --target examples          # all programs -> build/example/bin
build/example/bin/zoo                          # run one

# or with edaxc directly, from the repository root:
edaxc build --root=example --out-dir=build/example --bin-dir=build/example/bin
edaxc run --root=example calculator -- "2 * (3 + 4)"
edaxc run --root=example --mode=fast build_info   # a build mode defined in build.ed
edaxc test --root=example                         # the example's test program
edaxc build --root=example --list                 # targets, modes and options
```

| Program | Shows | Specs |
|---|---|---|
| `hello` | variables, functions, `while`/`for`/`match`, block values, f-strings with format specs | 03, 04, 10, 19 |
| `numbers` | integer widths up to 128 bits, checked/wrapping/saturating arithmetic, named casts, bits, floats, chars | 02, 16, 17 |
| `geometry` | a module with a header (`geometry/vec`, declaring namespace `geometry`), operators, enums with payloads, struct patterns, guards, sorting with a key | 05, 08, 09, 10, 16 |
| `zoo` | classes, `open`/`abstract`/`virtual`/`override`, interfaces, `cast::dynamic`, `unique_ptr`/`shared_ptr`/`weak_ptr`, destructors | 06, 07, 12, 13 |
| `generics` | templates with deduction, constraints, value parameters, method templates, generic enums, `if compile_time` | 14, 15 |
| `lambdas` | capture kinds, `std::function`, `std::fn_ptr`, an event bus of callbacks, `retain`/`sort_by_key` | 18 |
| `calculator` | a tokenizer and parser with errors as values (`std::result`, `?`), a `view` struct, `main(args)` | 04, 08, 11, 12 |
| `containers` | `darray`, `array`, `bitset`, `span`, `hash_map`, `tree_map`, text functions | 19, 20 |
| `ownership` | copies and moves, borrowing, `std::take`/`replace`/`swap`, destructor order, returned views | 12 |
| `gradebook` | files next to the executable, parsing a CSV, error enums, `map_error`, a report | 11, 19, 20 |
| `compile_time_demo` | compile-time functions and tables, types as values, checks, a declared warning, reflection | 15, 23, 26 |
| `ffi` | raw pointers, `unsafe`, `std::raw` memory, a C library built by `build.ed`, an Edax function called from C, libm | 13, 25 |
| `concurrency` | threads that borrow or own, channels, a mutex and an atomic, the thread pool's parallel loop and deterministic reduction, a pool task | 27, 28 |
| `annotations` | namespaces and an alias, `@std::derive::formattable/hashable/ordered`, annotations with checks, a table printer driven by `@column`, a command table from annotated methods (`std::meta::methods`, `m.call`), `std::meta::name_of`/`from_name` | 26, 29, 30 |
| `audio` | `std::audio`: a stream on the default device through PipeWire, else ALSA (`EDAX_AUDIO=alsa` picks ALSA; or `--device`, `--list`, `--null`) whose function runs on its own audio thread and synthesizes notes the main thread sends through a wait-free ring; `--file` plays a WAV, QOA, FLAC, Ogg Vorbis or MP3 file (decoded, remixed and resampled first), `--stream` reads it a block at a time on a worker thread (needs ALSA, or `--null`); `--mix` plays a groove through a `std::audio::mixer` (sounds made in code, scheduled to the sample on three buses with a reverb, an echo, ducking and a limiter, a fly circling the listener in 3-D, meters printed; with `--file` the file streams as the music); `--synth` plays an engine revving, wind and synth notes made from parameters; `--record 5` records five seconds from the default input into `recording.wav` | audio |
| `build_info` | reading the build mode and settings from `build.ed`, mode-gated checks, a user mode | 24, 25 |
| `mini_engine` | a game engine in small, the skeleton of Gluttony without a window (its own folder): modules behind one interface with a target each, a session as a `std::ecs` world, a router with facts and a request, a storm as a `resumable` function, the project read with `std::serialize::yaml` | ecs, events, io/serialize, functions/generators |
| `harbour` | a game project for [Gluttony](https://github.com/Mich-Dich/Gluttony), see its [README](harbour/README.md): two scripts, a mesh generator and the plugin that registers them, built against the real engine (`edaxc build --root=example/harbour/code`) | the engine |
| `windowing` | several windows with `std::windowing` (its own folder: `main.ed` the entry point, `application` the program): OpenGL Core 3.3 windows in one share group, an independent OpenGL 2.1 window, a Vulkan 1.3 window, tool windows drawn on demand, key bindings, mouse capture; the APIs are `std::graphics::api` values and their functions come from `std::graphics` (needs an X server) | windowing, graphics, 14, 26, 29 |
| `render_graph` | a window drawn through `std::graphics::graph` with the Vulkan helpers of `std::graphics::vulkan`: device, swapchain, bindless table, a compute pass and a draw pass, a dropped pass, the plan's dump and GPU timings (`FRAMES=n` closes it after n frames; needs an X server and a Vulkan driver) | graphics |
| `ui_spike` | milestone M0 of `std::ui` (its own folder, see its README): an immediate-mode UI whose scopes borrow their parent, ids from call sites, editors from reflection and annotations, an OpenGL 3.3 renderer; `--screenshot` replays input (needs an X server); `ui_spike_test` runs frames without a window | ui (draft 35), 12, 26, 29, 31 |
| `editor` | `std::ui` in the studio look: a scene editor with a top bar (menus, tools, play controls, a command field), docked cards with icon tabs, a hierarchy drawn by an own widget, a 3D scene view drawn with the draw list (`editor/viewport`: perspective grid, shaded low-poly car, shadow, bounds, gizmos; drag to orbit, wheel to zoom), the car paint's material on `std::ui::nodes::graph` (`editor/graph`: node kinds from an enum, an add-node menu, undo, saving to `car_paint.graph`; five styles, curved, subway or straight links), compiled to GLSL in the Shader tab, an inspector with a header card, summary, transform and the `vehicle` form (UIs from types), a fleet table of 10 000 cars, console, profiler gauges, history and a status bar; the layout saved in `editor.layout`; `--screenshot out.png [--drag] [--menu] [--graph [--nodes=metro\|blueprint\|neon\|paper] [--box] [--add]] [--profiler] [--accent=green\|orange\|violet]` | ui (draft 35 §7, §12), ui::dock, ui::immediate, ui::plot, ui::debug |
| `ui_plots` | milestone M4 of `std::ui`: plots (a frame-time history with a 60 fps line, a million-point signal reduced per pixel column, bars, scatter, a flight log by reflection, two plots sharing their x axis, a logarithmic axis), sparklines and stat cards, `perf_overlay` and `log_view` fed by `std::log`; `--screenshot out.png` | ui (draft 35 §8, §9), ui::plot, ui::debug, log |
| `ui_widgets` | milestone M2 of `std::ui`: `std::ui::immediate` windows, sections, a card, buttons, toggles, checkboxes, sliders, progress and an own widget (a star rating written with `make_id`/`allocate`/`interact`/`painter`); the "Style" window changes the theme's tokens live (corners, knob shape, bools as toggles or checkboxes, tick shape, accent, light/dark) and switches to the program's own painters; `--screenshot out.png [--custom]` writes one frame | ui (draft 35), ui::immediate |
| `ui_gallery` | milestone M1 of `std::ui` (its own folder): one card drawn with the dark and the light theme of one accent colour: text in the theme's roles, rounded boxes, borders, soft shadows, gradients, circles, lines, images with rounded corners, all from one draw list through `std::ui::opengl`; `--screenshot out.png` writes one frame (needs an X server) | ui (draft 35), math, image, text::font |

`compile_time_demo` prints a compiler warning on purpose: it shows a declared warning id
(`edaxc explain legacy`, run in this directory). Several files contain lines that are commented out
because they don't compile; their comments name the error you get.
