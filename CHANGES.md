# Edax changes (2026-12-26)

## Course and examples

No change to the compiler or the library. `python3 course/check.py --solutions` and `--examples` check all of it.

- **Course:** a third track, `course/engine/` (`e1` to `e5`), whose lessons use the real modules of Gluttony without a window: scripts, messages, input, meshes, a plugin. New lessons: 13 (generators, resumable functions, singletons), s14 (`std::ecs`), s15 (`std::event`, `std::fsm`), s16 (`std::serialize`). Most
  lessons have a section "In the engine" with a program reduced from Gluttony's code (`examples/engine_*`).
- **Corrected in the lessons:** zero padding (`{x:06}`), `std::log::ensure`, a function's name as a lambda, needless `_ =`, `replace`, `rfind`, `count` and `join`; headings are no questions.
- **`course/check.py`:** `e3`-style names, `--track engine`, `--engine=<Gluttony>` (or `GLT_ENGINE`, or a folder Gluttony next to this one). Without the engine its track is skipped.
- **Examples:** `mini_engine` and `harbour` (a game project for Gluttony) are new. `editor` and `windowing` build again.

**Rebuild and install edaxc**, then rebuild programs and plugins. No change to the language. Nothing was committed. Made while Gluttony got its animation graphs.

- **`std::graphics::graph`, fixed:** two races. When several passes read a texture one after another, the later ones waited for the write but not for the layout change made for the first reader, so they could read while it still ran. And nothing told a later submission
  when the change into an imported texture's promised end state was over. The UI's last change before it presents had the same gap (`std::ui::vulkan`).
- **`vulkan_graph.unfinished_passes()`:** which passes the GPU had begun and not ended when it was lost. Needs `VK_AMD_buffer_marker` (`device.features().markers`), empty without it.
- **`std::fsm`:** `std::fsm::follower`, for changes that take time: ways between states, each with how long it takes and whether another may cut it short. It keeps the state, the change under way and how far that is.
- **`std::graph`:** a library can name its parameters and variables otherwise (`parameters_title`, `variables_title` and a note each) and say which types they may have (`parameter_types`, `variable_types`). A parameter that is an asset gets a file picker. `members_panel` takes the
  `folder_view` its pickers show.
- **`std::ui::files::folder_view`:** remembers what it listed for its pickers until `forget()`; `parts` offers the parts of a file as choices (`file#part`).
- **`std::ui`, fixed:** a tooltip after a line of text belongs to the text. It showed when the widget before the text was hovered.
- **Test:** `std_fsm_follower`.

# Edax changes (2026-12-25)

## Night: a lost GPU is noticed

**Rebuild and install edaxc**, then rebuild programs and plugins. No change to the language. Nothing was committed.

- **`std::graphics::vulkan::device::is_lost()`:** the device remembers that a call answered `VK_ERROR_DEVICE_LOST`. From then on `submit()` answers the error, `wait()` and `wait_idle()` return at once, also those that another thread
  already waits in, and a swapchain gives no more frames. Before, a program could wait up to a minute at a time, or forever for the swapchain's next image. `note(result)` tells the device about a loss that a direct Vulkan call answered.

## Evening: a crash in the Vulkan layer, levels of detail for std::modeling, small PNGs

**Rebuild and install edaxc**, then rebuild programs and plugins. No change to the language. Nothing was committed.

- **Fixed: `std::graphics::vulkan::device::retire()` could free too early.** An object was destroyed once the *next* submission had finished. With two threads on one device (an editor's window and its scene) the next submission is
  often the other thread's, and the object went while the frame that used it was still being recorded. Now the device knows the recordings that are open (`open_recording`, `drop_recording`, `submission.recording`; `frames`, `swapchain` and
  `uploader` do it by themselves) and waits for them. New: `frames::abandon(f)`. `wait_idle()` on one thread no longer destroys what another is recording with.
- **`std::modeling::simplify`:** fewer triangles for the same shape (quadric edge collapse; small loose parts such as leaves go as a whole and the others grow).
- **`std::modeling` pictures:** `photograph` (a geometry seen from a direction: colour and normals), `stitch` (an atlas of them with a map of directions), `card` (the polygon that shows one), `pictures_shown`. A geometry carries its pictures.
- **`std::image::encode_png`** really compresses (row filters, LZ77, dynamic Huffman codes): files about as large as libpng's.
- **Test:** `std_modeling_levels`.

## Morning

**Rebuild and install edaxc** (the standard library is part of it), then rebuild programs and plugins. No change to the
language. Nothing was committed. Made while Gluttony's graphs moved to YAML.

- **`std::graph::document` is written as YAML** (`library/std/graph/document.*`), through `std::serialize::yaml`: one function
  names the entries for both ways. Texts stand in quotes, expressions don't, so `label: "wide"` is a text and `size: $width * 2`
  is worked out. Files in the format of before are still read.
  `compiler/src/modules.cpp`: `std::graph::` brings the serializer along.
- **`std::yaml` reads texts over several lines** (`|` and `>`, with `-` and `+`) and writes a text of several lines as `|`.
  Comments above a key or an item are kept (`node.comment`) and written again. New: `node::of_quoted`
  (a text whose quotes say something), `std::yaml::is_plain`. A plain value with a comma no longer lands in a list on one line,
  where it would have been read as two.
- **`std::serialize::yaml` and `binary`:** `entry_unless(key, mut value, usual)` leaves out what is as usual, `comment(mut text)` is the
  comment at this place (nothing in a binary file), `problem(key, message)` adds one of your own. YAML only: `keys()`. An entry may be a `std::yaml::node`.
- **`std::modeling`:** `drop_points(mut points, surface, direction, facing)` puts points onto a surface along a direction (its time goes with the
  polygons, not with polygons times points); `geometry::keep_points(keep)`. **Fixed:** `merge` turned parts black that had their colour
  (`Cd`, `Alpha`) on polygons when another part had it on points.
- **Tests:** `std_serialize_yaml` has the texts over several lines, comments and `entry_unless`.

# Edax changes (2026-12-24)

Written straight into `~/workspace/edax`. Nothing was committed. **Rebuild and install edaxc** (the standard library
is part of it), then rebuild programs and plugins. No change to the language or the compiler.

All of it is for tools that design widgets (Gluttony's widget editor and design editor), in `std::ui::retained`
(`library/std/ui/retained.*`, `docs/design/stdlib/ui/retained.md`) and one function in `std::ui`:

- **A widget file in a widget:** `widget.file` names a file whose widgets become the widget's children.
  `tree::unplaced()` lists the widgets to fill, `tree::place(widget, part)` fills one with a copy of another tree
  (named `<widget>/<their name>`), `tree::is_placed(id)` says a widget came that way, `tree::forget_placed()` asks
  for all of them again. A tree reads no files itself, and `write()` leaves what was placed out.
- **For designers:** `tree::widget_at(point)` (the topmost shown widget under a point, any kind),
  `tree::pose(id, hover, press, focus)` and `unpose(id)` (a widget held in a state, to show a look's states side by
  side), `tree::rename(id, name)` (names are what a tree finds widgets by, so they are not changed through
  `change()`), `tree::design_changed()` (the design given to `update()` was edited: lay out again).
- **`design.text_scale`** and `design::set_text_scale(scale)`: a design file's `text_scale` was applied when read
  and lost when written. It is kept now.
- **Files are written plainer:** whole numbers without a fraction (`gap = 14;`, `width = 460px;`), a parent's name
  without quotes where it is one word (`in = card;`). What was written before still reads.
- **`std::ui::draw_list::add_scaled(other, scale, offset)`** (`library/std/ui.*`): draws another list scaled and
  moved inside the clip of this one, with its boxes, outlines, shadows and texts scaled along: a screen laid out at
  its own size shown smaller in a panel.
- Test `tests/action/run/std_ui_retained.ed` covers all of it (new file `std_ui_retained_data/badge.widget`).
- **Four needless `_ =` in std** (`ui/immediate.ed`: `icon_label_button`; `ui/plot.ed`: three in the gauge's texts): a
  program got them as W4151 warnings the first time it used those functions (Gluttony's editor did, with the widget
  editor's "Add an animation" button).

Later the same day, for the Profiler of Gluttony's editor (it catches frames that take too long; **build edaxc again**):

- **`std::trace::capture` takes records from elsewhere** (`library/std/trace/capture.*`,
  `docs/design/stdlib/system/tracing.md`): `take_in()` puts what it was handed through `std::trace::reader`'s functions
  into its lanes, without draining the recorder and without letting old data go; `tell_names(reader)` tells another
  collector the threads and sites it knows, as the recorder tells each of them only once. Test: `std_trace`.

In the afternoon, from a trace of the same editor (**build edaxc again**):

- **Text is measured 27 times faster** (`library/std/ui.ed`): `std::ui::fonts` searched the font file's tables for every
  letter drawn or measured, close to a third of what the editor's main thread did. It reads the widths and the kerning of
  ASCII once now (about 2 ms when a fonts is made); a line of 43 letters takes 0.2 us instead of 5.9, to the same width.
- **Lists of plain values are copied in one piece** (`library/std/std.ed`: `std::darray::clone` and `append`, for every type
  that is `std::plain_bits`: vectors, vertices, structs of numbers), and `draw_list::append` uses it.
- Test: `tests/action/run/std_ui_text_widths.ed` (new).

In the evening, for speed and benchmarks (**build and install edaxc again**, then rebuild programs and plugins; the language
is the same):

- **Std's objects are shared between programs again** (`compiler/src/llvm_backend.cpp`). Since the units are moved out of the
  program's module (Dec 23), all of them shared one debug-info compile unit, which ended up with the program's file name,
  so every program, target and plugin compiled all of std's units itself. Each unit has a compile unit of its own now,
  and Edax's metadata kinds are numbered in one order. A second small program finds 24 of its 31 units in the
  cache (305 ms before, 147 ms now), a large one about a sixth: a unit holds just the functions of std the program uses.
  `EDAX_CACHE_DUMP=<folder>` also writes each unit's bitcode, which is what is hashed.
- **Small functions with checks are inlined** (the pass `FailurePathsAreFree`): the code that reports a failed check doesn't
  count for a function's size. Release builds take about 15 % more CPU time for it, code grows by 6 %;
  debug and development builds are as before.
- **`std::simd::blocks`: whole blocks are ordinary loads and stores**, only the last one uses its mask, as the SIMD page says.
- **`type element = S::element;`** in a template that wraps another implementer works (it was E6001, `{unknown}`, where the
  template was used; `compiler/src/check.cpp`).
- **`library/std/std.ed`:** `str::replace`, `replace_first`, `rfind` and `count` with less work; `std::retire_queue` is a queue
  (a release costs what it releases); `darray::resize` fills plain values in one piece; `std::string` grows out of line.
- **`bench/`:** 42 benchmarks for language features and std that nothing timed, and `compile_second_program`; what they
  found is on top of the dated sections of `bench/README.md`.
- Tests: `simd_block_masks`, `retire_queue_order`, `str_search_edges`, `inlined_checks_panic` (new), `associated_types`,
  and the unit test of the object cache.
- **Noticed, not changed:** `docs/design/language/user-types/enums.md` describes `parse_error::from_value(1)`, which edaxc
  doesn't know (E3025).

Also in the evening, serializers (**build edaxc again**; nothing existing changes its meaning):

- **`std::serialize`: an object with functions that saves and loads with the same calls** (new: `library/std/serialize.*`,
  `library/std/serialize/yaml.*`, `library/std/serialize/binary.*`, `docs/design/stdlib/io/serialize.md`). Which way is
  said when the object is made (`yaml::save(file)`, `yaml::load(file)`, `yaml::open(file, way)`); it writes its file
  when it is closed or goes out of scope. `entry(key, mut value)` is one value, `object(mut value)` a struct under its
  type's name, `fields(mut value)` a struct's fields at this place, `section(name, inside)` and
  `list(key, mut items, each)` take a function that gets the same serializer. Values are found by their key: any
  order, and what a file doesn't have keeps its value. What can't be read is a problem with its line
  (`problems()`, `close()`), never the end of the load.
- **`std::serialize::yaml`** writes YAML a person can edit: maps, lists, a list of plain values and a struct of up to
  four numbers on one line, texts quoted when they would be read as something else. Read: that, and what is typed by
  hand (comments, another order, `{x: 1, y: 2}`, `[1, 2]`, single and double quotes). Not read, each a problem with
  its line: texts over several lines (`|`, `>`), anchors, aliases, tags.
- **`std::yaml`**, the tree under it: `node`, `parse(text)`, `write(node)`, `node_of(value)` and
  `read(node, mut into, what, mut problems)` by reflection, `convertible` for classes.
- **`std::serialize::binary`** has the same functions for bytes, built on `std::archive`: what it saves is what
  `std::archive::save` writes for a struct whose fields are the entries. Each reads the other's files, and
  `fields(mut value)` gives the bytes of `std::archive::save(value)` exactly.
- **`@std::serialize::skip` and `@std::serialize::renamed{ .from = ... }`** say what of a struct is saved, for both
  serializers and for `std::archive` (`library/std/archive.*` honours them next to its own `@std::archive::skip` and
  `@std::archive::renamed`, which stay valid).
- **The compiler** got the three modules in its list (`compiler/CMakeLists.txt`) and when each is loaded
  (`compiler/src/modules.cpp`): `std::serialize` with `std::archive`, the two serializers for programs that name them.
  No change to the language.
- Tests: `tests/action/run/std_serialize_yaml.ed`, `std_serialize_binary.ed` (new).

Late in the evening, more speed (**build and install edaxc again**, then rebuild programs and plugins; the language is
the same):

- **Small programs build much faster** (cold `compile_hello` 0.29 s before, 0.08 s now, in the cloud). `std::trace` starts only in
  programs that have something to record (`compiler/src/llvm_backend.cpp`), and announces its hub without `std::string`,
  `std::darray` and `str::parse` (`library/std/trace.ed`). Std's method templates are checked in their instances, no
  longer by themselves in every program (`compiler/src/check.cpp`).
- **f-strings need no heap memory for short texts** in optimized code: the text starts in the function's frame (168 bytes).
  `{x}` of an integer without a format is written straight into it (`compiler/src/llvm_runtime.cpp`, `llvm_backend.cpp`).
  `format` takes 0.8x the time.
- **`library/std/std.ed`:** small blocks of `darray` and `string` grow with a new block instead of `realloc`
  (`small_list_growth` 0.67x the time); channels store the mask of a power-of-two capacity.
- **`library/std/log.ed`:** a pattern's text is read once per sink, not for every record.
- **`library/std/event.ed`:** two event types whose addresses fell on the same place of the router's short cut no longer
  throw each other out.
- **`bench/`:** `small_list_growth`, `serialize_yaml` and `serialize_binary` (new; `libyaml-dev` for the comparison with
  libyaml), a dated section on top of `bench/README.md`.
- Tests: `format_buffer_edges`, `log_pattern_pieces` and a unit test for programs without tracing (new).

# Edax changes (2026-12-23)

Written straight into `~/workspace/edax`. Nothing was committed. **Rebuild and install edaxc, then rebuild programs and
plugins:** the layout of vtables and interface tables changed (plugins of an older edaxc are refused when loaded).

- **`std::ui::retained`** (new, `library/std/ui/retained.*`, `docs/design/stdlib/ui/retained.md`): a user interface
  that is kept, for menus, a HUD and loading screens, beside `std::ui::immediate` for tools. A `tree` of widgets (one
  kind of box that can have a look, a text, an image and children; kinds `panel`, `button`, `progress`, `spinner`),
  layout by slots (free with anchors, row, column, grid), values shown in texts (`{name}`), animations, events with
  the widget's name and action, and a `design` (a theme and looks with a box per state). Trees and designs are read
  from and written to text files. Loaded when a program names `std::ui::retained`
  (`compiler/CMakeLists.txt`, `compiler/src/modules.cpp`: it brings `std::text::scan` and `std::math::ease`).
  Test `tests/action/run/std_ui_retained.ed` with its two files in `std_ui_retained_data/`. Made for Gluttony's
  loading screen (`docs/roadmap/ui.md` there).
- **`std::ui::fonts::version()` is never the same for two fonts** (`library/std/ui.ed`: the number of the fonts in
  the high half, its changes in the low one). A renderer or presenter that is handed another fonts (a window that
  changes hands) uploads that one's atlas; before, two fonts with as many glyphs looked alike to it and it kept the
  wrong atlas.
- **CI is green again** (`.github/workflows/ci.yml`; both jobs run in a clean Ubuntu 24.04 with only the workflow's packages).
  It failed because 157 tests still spoke the language of early December: `public:` and `private:` labels, `&x`, `_ =` in
  front of calls that need none. Their sources are moved along; what they expect stays, except for new messages and help
  texts and shifted line numbers (16 files).
  - *Found by the tests:* a function a plugin exports (`@std::plugin_export`) that returns a struct, such as a
    `std::string`, crashed its caller: it was called with C's convention but didn't have it (`llvm_backend.cpp`).
  - *std* had 23 needless `_ =` itself, which programs that used those functions got as W4151 warnings.
  - *Runner* (`tests/run_tests.py`): the size of a target's sources is recorded as `<size>` and places in std as `<n>`
    everywhere, so an edit of the library doesn't break tests that only show it. `docs/testing.md` says how.
  - *Workflow:* warnings are errors again (`-DEDAX_WERROR=ON`; the old name `RIFT_WERROR` was ignored since the rename, five
    warnings fixed). zlib, ALSA and shaderc are installed: LLVM's CMake files need the first, two tests the others.
  - The projects of the tests `dependency_options`, `dependency_options_unknown` and `module_roots_c_import` were never
    committed; they are written again from the tests' descriptions.
- **A program its plugins link: `g.add_plugin_host`** (`library/std/build.edh/.ed`, `compile_time.cpp`, `driver.cpp`,
  `llvm_backend.cpp`; `docs/design/stdlib/system/dynamic-libraries.md`, "A program its plugins link"). A program made
  with it has its modules (those in its root's folder) for itself and for every plugin that links it
  (`g.link(plugin, host)`): the plugin calls the program's code and shares its state, singletons included, with no
  shared library between them. What `-rdynamic` gives a C++ engine. How it is done:
  - The program is compiled like a shared Edax library with a `main`: everything its modules define that isn't generic
    is emitted and exported under the program's name, and it is linked with `-rdynamic`. No link-time optimization
    across it and no whole-program devirtualization, as for a shared library.
  - The plugin declares the program's modules and is linked without them; the loader resolves them against the
    program that loads the plugin. Only that program can load it.
  - The rule for state held across calls works as through a library: E4235 when both are built together,
    `state_conflict` from `std::plugin` when they were not.
  - Only a plugin may link a host: another program or a test that links one is refused before anything is built
    (it compiles the modules in instead, `g.import_modules`).
  - A plugin's build never builds its host, also not when the host is another project's (`g.target_of`): it isn't
    needed for the plugin, and a running program is not rewritten under itself. `g.depends_on(host, plugin)` still
    builds the plugins with the program.
- **A dependency that names a target of the project that depends on it** (a plugin project naming the program it
  links) no longer makes that name ambiguous: `edaxc build engine` and `edaxc run engine` take the target itself.
  - Tests: `tests/action/build/plugin_host` (the state is the program's, used from the plugin), `plugin_host_errors`
    (E4235 through a host), `plugin_host_only_plugins`; project `plugin_host_project`. The shared library tests are
    unchanged and pass.
  - Linux only so far. Windows would need an import library of the program, macOS `-bundle_loader`.
- **`vk::gpu_info.ray_tracing_emulated`** (`library/std/graphics/vulkan/device.edh/.ed`; `docs/design/stdlib/graphics/vulkan.md`):
  set when the driver offers ray tracing without hardware for it (a software device, NVIDIA's cards without RTX: GTX,
  TITAN X, Quadro P and M, told by the device's kind, vendor and name). Tracing a scene every frame on such a driver is
  slow enough to lose the device, so a program can treat it as no ray tracing. The list of names is from what NVIDIA's
  driver is known to do, not from a test on such a card.
- **A setting a machine can't use: `registry.set_unavailable<T>(field, why)`** (`library/std/settings.edh/.ed`;
  `docs/design/stdlib/io/settings.md`, "What a machine can't do"). `field_about.unavailable` carries the reason for a
  settings window. The kept value and the file are not touched, so a settings file shared between machines keeps what
  the machine that can use the field chose. Both are std library only (rebuild edaxc: the library is built into it).
- **edaxc itself is faster.** On the cloud machine (2 cores), before → after:

  | | before | after |
  |---|---|---|
  | Gluttony, nothing changed | 13.3 s | 1.1 s |
  | Gluttony's core, one source changed (objects cached) | 32 s | 13 s |
  | one plugin rebuilt (objects cached) | 4.9 s | 3.3 s |
  | incremental_rebuild | 0.45 s | 0.25 s |
  | compile_hello, cold / objects cached | 0.22 / 0.12 s | 0.18 / 0.08 s |
  | compile_time_eval | 0.23 s | 0.19 s |
  | checking all of std | 0.29 s | 0.17 s |

  - *Bug: C libraries were made new in every build.* `import_c_headers` always rewrote its module, although it was the
    same, and the `.a` or `.so` was always packed again. Every target that links one was then built again as well
    (`assimp_factory`, `mesh_optimizer` and `physics` in Gluttony). Both now stay when nothing changed (`driver.cpp`).
  - *Proving checks* (`eir_ranges.cpp`) copied everything known about every local for every block, which was 61 % of
    core's build. Blocks now share what didn't change. The same checks are proven as before; core needs about 0.9 GB less memory.
  - *Units* (`llvm_backend.cpp`): a unit's functions are moved into its module instead of copied. Writing the
    units, looking them up in the object cache and compiling the missing ones happen on all cores. Only units that are
    compiled have their IR verified.
  - *Front end:* std's files are parsed in parallel, a template is parsed twice at most and copied for its other
    instances (`Cloner::decl`), name lookups are remembered per module, a token takes 40 bytes instead of 128.
  - *Start and end:* only the std texts a program needs are put together, edaxc is linked at a fixed address, and a
    single file's syntax trees are left to the ending process.
  - Test: unit test "a build with nothing changed keeps the C libraries and what links them".
- **Optimization pass over the benchmark list** (22:23 run). Edax ÷ C++ on the cloud machine (2 cores), before → after:
  particles 1.38 → 0.43, ecs 1.36 → 0.91, event_queue_deferred 1.61 → 0.62, mutex_contention 1.47 → 0.68, synth_oscillators
  1.49 → 1.02, small_strings 1.17 → 0.75, parallel_sort 1.72 s → 1.0 s. In detail:
  - *Compiler, generated code:* loops over structs of 2 to 4 equal numbers become loops over the numbers (new pass
    `flatten_lanes.cpp`); what two separate `darray`s hold is known not to overlap also when references reuse a stack slot
    (`llvm_backend.cpp`). A `std::fn_ptr` cast to `usize` was an internal compiler error.
  - *Compiler, its own speed:* small blocks come from lists of their size (`driver/allocator.cpp`, only edaxc, Linux), the
    parser refers to tokens instead of copying them, comparisons (`i < n`) are no longer parsed speculatively as template
    arguments (an exception each), and compile-time code returns, breaks and continues without exceptions and reads
    `table[i]` without copying the table. Cold hello world 0.31 → 0.25 s, compile_time_eval 0.53 → 0.28 s, checking all
    of std 0.49 → 0.33 s, incremental rebuild 0.76 → 0.54 s, a cold build of Gluttony's launcher 32.6 → 25.6 s
    (peak memory +3 %).
  - *`std::parallel::sort`, `sort_by`, `sort_by_key`:* a sample sort. Before, one thread sorted everything once more at the
    end. It needs room for a copy of the elements and one byte each while it runs.
  - *Strings:* short text is copied with fixed-size moves, `push` of an ASCII letter is one or two stores.
  - *Locks and channels:* waiting threads back off; an empty channel is seen without its lock; a value is moved into the
    channel once. `std::thread::worker` takes all waiting jobs under one lock.
  - *`std::ecs`, `std::event`:* a structural change walks the columns once; a queued event is two words.
  - *Audio:* `oscillator::fill` and `envelope::apply` work on blocks (new), `synth_voice` uses them; every biquad
    computes its next state in an order the next sample waits less for.
  - *`std::is_utf8(bytes)`* is new in `std`: the check that `std::archive` and file reading each had a copy of, 8 bytes at a time.
  - Tests: `action/run/flatten_lanes`, `compile_time_control_flow`, `parallel_sort`, `utf8_and_arena`. The `.expected` files of
    today's std tests (`std_config`, `std_settings`, `std_ecs_edit`, `std_graph*`, ...) were in the wrong form.
- **Per-file optimization reached almost nothing: fixed** (`llvm_backend.cpp`). `g.optimize_files(t, "src/**/*.ed", level)`
  and a file's `@std::optimize{ ... };` looked a function up by the file of its *declaration*. A function declared in a
  header (`.edh`) was therefore never found under `*.ed`, and the file annotation (only allowed in a `.ed`) never
  reached it either: only private functions and methods written in the `.ed` alone were optimized. Now the file of the
  function's body counts. Measured on a loop over a million floats in a debug build: 4.7 ms a pass before, 0.66 ms
  with the fix (release: 0.67 ms). For Gluttony this means the plugins that ask for `speed` in their build.ed really
  get it in debug builds now (the engine's full debug build took 5 m 02 s instead of about 3 m 30 s on the cloud's two
  cores, because that code is now optimized). Test: `unit/test_codegen.cpp` ("a file's optimization reaches the
  functions whose bodies are in it"), which fails without the fix; `docs/design/build/build-system.md`,
  `performance.md` and `spec-34-status.md` say which file counts.
- **A body of one statement needs no braces** (`parser.cpp`; `docs/design/language/basics/control-flow.md`, "Bodies without
  braces"): `if`, `else`, `for`, `while` and the `else` after a call take a block or one statement, on the same line or
  on the next. `match`, function bodies and an `if` used as a value keep their braces. What mandatory braces protected
  against is now checked: without braces the indentation has to agree with the code (new **E2042**): the body is
  indented, the statement after it is not, and an `else` is lined up with the `if` it belongs to. A declaration as the
  body, a value without `;` and a call's own `else` inside an `if` without braces are E2005 (its text changed to "this
  body needs braces"). Parser only: the body becomes a block of one statement, nothing after the parser changed.
  Tests: `feature/10-control-flow/bodies_without_braces.ed`, `mandatory_braces.ed` (what still needs them),
  `action/run/bodies_without_braces.ed`, `action/check/syntax_errors`, `unit/test_parser.cpp`.
- **A view made for the call can be passed as `mut`** (`check.cpp`; `functions.md`): `run_hooks(mut make_context())`.
  It was E4025 ("not a variable or field"). A view is made of references, so what the call changes is what the view
  refers to; any other value without a name still is E4025, with a note that says why. The borrow checker treats the
  unnamed view like a named one: a callee that changes what it holds another way is E5022 ("which the argument holds").
  Tests: `feature/04-functions/call_site_mut_view.ed`, `feature/12-ownership-references/view_result_borrow.ed`,
  `action/run/mut_view_argument.ed`.
- **A program's root file may stand in the folder of a shared library it links** (`driver.cpp`;
  `dynamic-libraries.md`): the root is the program's own module. Before, the program expected its own `main` in the
  library and failed at link time (`undefined reference to ... main`). Test: `action/build/shared_library_root`.
- **`tests/action/cli/explain_all.expected` was out of date** (E2041, E4234, E4235, W4232, W4151 were missing): written
  again.
- **Found and not fixed: a later argument can invalidate an earlier reference argument of the same call.**
  `first(list[0], growing(mut list))` and the same with a singleton's field (`first(state.events[0], growing())`)
  compile and read freed memory (valgrind: invalid read). `f(mut a, a)` is caught; what a call inside a later argument
  changes is not. Closing it needs a decision first: `values.push(values.length())` must stay legal, so the borrow of an
  earlier argument has to start at the call for some uses and at its evaluation for others (what Rust calls two-phase
  borrows). A language change of its own.
- **Holes in the borrow checker closed** (`ownership.cpp`). All of these compiled and read freed memory at run time:
  - A binding of a `match` on a place didn't borrow it: `match (mut list[0]) { std::some(x) => { list.push(y); x += 1; } }`.
  - References, views and `for` loops into fields of `this` weren't checked at all: `u64& x = a[0]; a.push(1); use(x);`.
  - A reference made from another reference (or from a view) forgot what that one borrowed.
  - `mut T& r = singleton.field;` counted as reading the field for the callers of the function, not as changing it.
  - The result of `cast::dynamic` borrowed nothing.
- **A method called on `this` borrows only the fields it changes** (`own_writes`), itself or through the methods it calls on
  `this`: inferred, inside one type only. From outside, a `mut` method still borrows the whole object.
- **False alarms gone:** an inner loop made the outer one borrow the whole object instead of its field; `x = f(r)` was an error
  when `r` refers into `x` and isn't used after; a `std::str` search key counted as the source of a found object.
- **A named reference whose last use is a value argument** no longer borrows during the call, as `v.push(v[0])` never did:
  `match (counts.get(key)) { std::some(n) => { counts.insert(key, n + 1); }, ... }`. This morning's build refused it.
- **A function's result may refer to several fields of a singleton** (`ownership.cpp`): a function that builds a view
  struct out of several places (a context) may return it, and the caller's local holds each place. Before: E5012,
  "nothing to borrow from". Made for Gluttony's `GLT::application::update_context()`.
- **Three more holes in the singleton check closed, found on the way.** All compiled and read freed memory:
  - what a function changed through a reference another function returned (`list().push(x)`) wasn't counted as its change,
    so callers holding a reference into that field weren't stopped;
  - the same for changes through a `mut T&` field of a view struct made from a singleton's fields;
  - a reference or view into a part of what a function returned (`get().list[0]`, `get().name.as_str()`) borrowed nothing,
    and a `std::str` field of a view struct taken from a singleton's string didn't either.
- **`cast::dynamic` from an interface to another interface**, also for objects of plugins, and **to `mut T&`**
  (`cast::dynamic<mut looper&>(mut m)`, which didn't parse before) (`parser.cpp`, `resolve.cpp`, `check.cpp`,
  `llvm_backend.cpp`). 
- **Three more holes, in the singleton check:** the object a method is called on, reference arguments and the container of a
  loop weren't held during the call: `for (p : state.parts) { p->run(); }` compiled when `run` cleared `state.parts`.
- **Plugins can use the program's state** (`check.cpp`, `ownership.cpp`, `driver.cpp`, `llvm_backend.cpp`, `std.ed`): a plugin
  that links a shared Edax library uses its singletons (E4210 only for modules compiled into the plugin, now also for a `static`
  that can change). What one binary holds while it calls another is inferred on both sides and compared when the plugin is
  compiled, at the end of the build (**E4235**) and when it is loaded (`std::plugin_error::state_conflict`). Plugin format 5.
- **Shared Edax libraries:** symbols are named after the library and the file, so a module imported under another name, or a
  root file that is imported too, is the same module; the library has a SONAME instead of being recorded by its absolute path.
- The tests of plugins and shared libraries use today's syntax again (`public:`, `private:` and `_ =` made them fail since
  2026-12-20; many other action tests still have this).
- **One more hole in the borrow checker closed:** a view made in place (`view struct` literal, `std::some(place)`, a tuple)
  borrowed nothing, so what it referred to could be changed while it was used. std had five such places: `audio/formats.ed`,
  `ui/immediate.ed`, `ui/plot.ed`.
- **A function may return a `match` binding into a singleton** (`match (mut state.window) { std::some(w) => return w, ... }`),
  and callers' borrows are checked as for any other reference.
- **Shared Edax libraries, found by making Gluttony's core one:** functions with large structs by value were called with
  another convention than they were compiled with (`lower_aggregates.cpp`); a constant that the library itself didn't use was
  missing when a plugin did (constants are now each binary's own); a target of another project (`g.target_of`) landed in the
  referring project's output folder (`driver.cpp`). When a plugin's file is there but can't be loaded, the system's reason
  goes to stderr instead of only `not_found` (`std.ed`). Invalid IR names the function; `EDAX_DUMP_INVALID=<file>` writes it.
- **Plugins with C++ code are really unloaded** (`llvm_backend.cpp`): they exported every symbol of their C++ libraries, and
  g++'s unique ones kept the plugin and the shared libraries it links loaded until the program ended. The symbols stay
  inside now (Gluttony's assimp_factory: 89589 exported symbols before, 11 now; 39 MB before, 26 MB now).
- **`std::plugin<I>::close()`** (destroys the object, hands the library back), **`std::plugin_library::open_copy(path)`** (a
  library of its own while the same file is loaded), and `open` loads a file that was replaced while its old build is
  loaded, instead of returning the old build.
- std: the colour picker (`ui/immediate.ed`) stores its state through the open popup's scope; `ecs.ed` makes the raw pointers
  for its systems without holding a reference.
- Docs: `ownership-and-references.md`, `casts.md`. Tests: `feature/12-ownership-references/{match_borrow,own_method_borrow,
  dynamic_cast_borrow}.ed`, `feature/17-casts/dynamic_between_interfaces.ed`, `action/run/dynamic_interface_cast.ed`,
  `action/build/plugin_interface_cast.ed`, `action/build/plugin_shared_state{,_errors,_refused}.ed`,
  `feature/12-ownership-references/{singleton_held_by_call,view_struct_borrow,value_argument_borrow,view_result_borrow}.ed`, `action/build/{shared_library_values,
  plugin_cpp_unload,plugin_replaced_file}.ed`.

## Benchmarks for engine and game work (night)
17 new benchmarks in `bench/edax` (13 with a C++ version in `bench/cpp`), 16 more planned in `bench/BACKLOG.md`, which
also got a table of what an engine does in a frame and the benchmark that times it. Nothing in the compiler or std changed.

- **Game and engine work:** `pathfinding_astar`, `boids_spatial_grid`, `rigid_body_solver`, `skeleton_pose_blend`,
  `skinning_vertices`, `render_queue_sort`, `behavior_tree_tick`, `voxel_raycast_dda`, `network_snapshot_delta`,
  `tilemap_caves_flood`, `worker_thread_jobs`.
- **The library modules that came from Gluttony** (no C++ version): `text_scan_blocks`, `graph_expressions`,
  `modeling_boolean`, `modeling_sdf_mesh`.
- **Language:** `struct_by_value` (against C++ by value and by const reference), `fixed_arrays_stencil`.
- **Second batch (ten more, nine with C++):** `terrain_erosion`, `flow_field_crowd`, `command_buffer_replay`,
  `name_interning`, `sprite_batch_fill`, `light_clustering`, `narrowphase_sat`, `audio_bus_graph`, `closure_comparators`,
  and `config_files` (std::config, no C++ version). Seven rows stay planned.

## Sort and two benchmarks made faster (night)
- **`darray::sort_by`, `span::sort_by` and the sorts built on them** (`library/std/std.ed`, `quick_sort`, `insertion_sort`,
  new `order_three`): the pivot of a run over 128 elements is the median of three medians of three, the cutoff to
  insertion sort is 16 (was 24), and an insertion no longer compares an element with its neighbour twice. Input that was
  sorted by another key before split badly with a pivot from three samples and fell to the heap sort hundreds of times:
  `closure_comparators` made 76.9M comparisons where `std::sort` makes 58.9M; now 55.8M.
- `tests/action/run/std_ui_tables.expected`: the row clicked among equal values is another one (the sort is not
  stable, and the table's sort has no tie-break).
- **`bench/edax/skinning_vertices.ed`, `terrain_erosion.ed`**: what is indexed with a fixed offset from one base (a
  bone's 12 matrix elements, a cell's neighbours in its row) is taken as a slice, so it is checked once: 1.44x to 0.94x
  and 1.28x to 0.79x of C++ (cloud). Results unchanged.
- **Seen, not changed:** a closure with checked arithmetic is not inlined into the sort (each check's panic path
  counts for the inliner); and index checks with constant offsets from one base (`m[b]`, `m[b + 1]`, ... `m[b + 11]`)
  stay 12 checks because each reports its own index. Checking the largest offset first would let LLVM drop the rest.

## Generic code from Gluttony in the standard library (evening)
New modules, each with a page under `docs/design/stdlib` and a test in `tests/action/run`. Rebuild edaxc: the library is
part of it.

- **`std::text::scan`** (`library/std/text/scan.edh/.ed`, `text/scan.md`, test `std_text_scan`): `scanner` (blanks,
  comments, line counted; `take`, `expect`, `word`, `number`, `quoted`, `value`, `rest_of_block`), `problem`, `value`,
  blocks (`read_blocks`, `write_blocks`: `word "label" { key = value; }`), and `uncommented`, `quoted`, `unquoted`, `words`.
- **`std::config`** (`config.edh/.ed`, `io/config.md`, test `std_config`): `key = value` files that keep comments and
  order; `get_as<T>`, a struct's fields as the lines (`read<T>`, `read_fields`, `write`), `value_in`, `value_of`,
  `set_value`, `list`.
- **`std::settings`** (`settings.edh/.ed`, `io/settings.md`, test `std_settings`): the registry of settings structs
  (`@std::settings::page`, `add<T>`, `get<T>`, `version<T>`, `set`, `entries`, `draw`, `field_text`), kept in a
  `std::config` file.
- **`std::ecs::edit`** (`ecs/edit.edh/.ed`, `ecs/edit.md`, test `std_ecs_edit`): undo and redo for a world by watching
  it; the `describer` resource names entities in step labels.
- **`std::timing`** (`timing.edh/.ed`, `system/timing.md`): `lane_timer`, `lane`, `part`, `board`.
- **`std::thread::worker`** and **`std::thread::job`** (`thread.edh/.ed`, `threads.md`, test `std_thread_worker`): a
  thread with a queue of its own.
- **`std::stable_hash`** (`std.edh/.ed`, `utilities.md`, test `std_stable_hash`): FNV-1a, the same in every run:
  `start`, `step`, `value`, `text`, `bytes`, `of_text`.
- **`std::math::color::to_text()` / `from_text()`**: `#RRGGBBAA` (`math.edh/.ed`, `math.md`).
- **`std::graph`** (`library/std/graph/{expression,document,library,runtime,flow}.edh/.ed`, `graph/graph.md`, tests
  `std_graph`, `std_graph_flow`): node graphs as a program's own language. The file format (`read_document`,
  `write_document`), settings as values or expressions (`value`, `evaluate`), a library of node kinds with its checks
  (`library`, `node_kind`, `settings_of<T>`, `check`), running by the step line (`flow_state`, `run_flow_node`) and a
  whole graph at once (`waves`, `result_cache`, `budget`). Loads when a file names `std::graph::`.
- **`std::graph::editor`** (`graph/editor.edh/.ed`, test `std_graph_editor`): the graph editor on `std::ui::nodes`:
  `canvas_panel`, `details_panel`, `members_panel`, `canvas` (view, selection, undo, requests), `look` (the "Graphs"
  settings page), `node_style`, `type_color`. Loads only when it is named.
- **`std::ui::files`** (`ui/files.edh/.ed`, `ui/files.md`): a field that picks a file of a folder, with a search and
  drops from the tool's file browser: `folder_view`, `choice`, `choices`, `list`, `fits`, `pick`.
- **`std::modeling`** (`library/std/modeling/{geometry,ops,curves,solid,sdf}.edh/.ed`, `geometry/modeling.md`, test
  `std_modeling`): the modelling kernel. Attribute geometry (points, vertices, primitives, detail; attributes and
  groups), operations (`box`, `extrude`, `fuse`, `normals`, ...), curves (`spline`, `sweep`, `loft`, `revolve`), exact
  booleans (after csg.js, MIT: `modeling/licenses/LICENSE-csg-js.txt`) and distance fields (`sdf_*`, `mesh_sdf`).
- `compiler/CMakeLists.txt` and `modules.cpp`: the modules and what loads them.

**Found, not fixed:** a value captured by `move` in a lambda and moved again into a lambda inside it is destroyed twice
(`[move n]() { std::function<void()> inner = [move n]() { ... }; inner(); }` prints the destructor's line twice). The
outer lambda can be called again, so moving out of its capture should probably be an error.

# Edax changes (2026-12-21)

Written straight into `~/workspace/edax`. Nothing was committed.

- **`@std::optimize` as a file annotation** (`library/std/std.edh`, `check.cpp`, `llvm_backend.cpp`, `symbols.hpp`):
  `@std::optimize{ .level = std::build::optimization::speed };` after the imports of a `.ed` file sets the level of
  every function, method and lambda of the file. Order: the function's own annotation, the file's, `g.optimize_files`,
  the mode. Docs: `performance.md` section 6, `build-modes.md`. Tests: `feature/34-performance/file_optimize*.ed`.
- **The object cache in debug builds with optimized files** (`llvm_backend.cpp`): a mode that doesn't optimize goes
  through the cache even when files or functions ask for `speed`; their units are optimized like the library's. Before,
  one optimized file made the whole program one module: Gluttony's engine rebuilt an edit in 150 s instead of 59 s.

# Edax changes (2026-12-20)

Written straight into `~/workspace/edax`. Nothing was committed.

## Language
- **Rejected for good: `is` with `mut`/reference bindings, and let-else.** Recorded in
  `docs/design/language/basics/control-flow.md` ("Rejected" section): raised 2026-12-18 and 2026-12-20, use `match`.
- **`std::any_ref` / `std::any_mut`** (`library/std/std.edh`, `std.ed`): type-erased references with a type id;
  `of`, `get<T>() -> std::option<T&>` / `std::option<mut T&>`, `is<T>()`, `type_id()`, `as_ref()`. No `unsafe` at the use.
- **Classes follow the struct privacy rule** (`parser.cpp`, `resolve.cpp`, `check.cpp`): what the `.edh` declares is
  public, what only the `.ed` adds is private. `protected:` stays (it must be in the header); `public:` only ends a
  protected section; `private:` is E2021. A class differs from a struct by a destructor, inheritance and `protected:`.
  `cpp_wrap.cpp` and `graphics_registry.cpp` no longer write labels.
- **Run-time initialization before `main`:** only `singleton`, in import order (docs only).
- **`unsafe @std::never_zero`** (E4234 without `unsafe`), and **W4232** for an `unsafe std::sendable` / `std::shareable`
  promise the compiler can prove anyway. The redundant promises in std were removed.
- **`std::raw::address_of(x)` / `std::raw::address_of(mut x)`** replace `&x` / `mut &x` (E2041 for the old form,
  E4030 for a wrong argument count).
- **`std::is_plain_bits<T>()` and the constraint `std::plain_bits`** (`compile_time.cpp`, `check.cpp`).
- **`type id = u32;`** at file and namespace scope (short form of `compile_time type`). C typedefs import as `type`.
- **C unions import as Edax `union`** (`c_import.cpp`), with `untranslated_storage` when a member can't be translated.
- **`std::log::assert` is now `std::log::ensure`** (`ensure_failed` too).
- **W4151:** `_ =` in front of a call whose result nothing requires to be used. About 230 were removed in std.
- **`edaxc fix --shorten-names <file> [--min-uses=N] [--dry-run] [--root=DIR]`** (`driver.cpp`): adds
  `namespace last = a::b;` for a namespace written out in full N (default 3) times and shortens its uses; the file is
  re-checked and left alone when that fails.
- `std/graphics/layout.ed` accepts `std::padding<N>` fields in GPU blocks; `vulkan/memory.ed` fixes an ambiguous compare.

## Migrated
std, tests, course (code and READMEs), example, bench (`bench/edax`, `bench/compile`), packages/jolt.
`bench/cpp` and other non-Edax files are untouched.

## Docs
classes, structs, modules, control-flow, variables, lexical (contextual keywords), raw pointers, C interop,
namespaces (aliases, orphan rule), annotations (fifth capability row, chapter links), metaprogramming
(reflection privacy), templates (stream vocabulary, experimental marks), generators and SIMD (experimental),
layout, threads, logging, utilities (`any_ref`/`any_mut`), stdlib README, design README (principle 2, startup),
error handling (W4151), README (`edaxc fix`).

## Tests
New: `feature/13-pointers-unsafe/address_of*`, `feature/27-threads/redundant_promises`,
`feature/34-performance/plain_bits`, `feature/20-std/any_references`, `feature/06-classes/access_labels`,
`feature/11-error-handling/redundant_discard`, `action/run/file_scope_type_alias`, `action/run/any_references`,
`action/cli/fix_shorten_names` (+ `fix_project/`). Goldens updated where labels, `&` or sizes changed.
In the cloud: unit 203/203, feature 242/242, action 129/134. The 5 failures (`cpp_habit_notes`,
`std_graphics_spirv_errors`, `employees_symbols`, `header_rule_errors`, `run/std_graphics_spirv`) failed the same
way before these changes (files not copied to the cloud, or stale goldens). Course: every solution and example passes.

`tests/action/run/log_assert.ed` keeps its name (files can't be deleted from here); it tests `ensure`.

## SIMD (later the same day)
- **Vector math:** `v.sin()`, `cos`, `tan`, `exp`, `exp2`, `log`, `log2` and `v.pow(w)` on float vectors (`check.cpp`,
  `llvm_backend.cpp` `vector_math`). Inline polynomials in the vector registers, no call per lane: about 1 ulp for f32,
  1–2 ulp for f64; the scalar functions' edge cases. Without SSE4.1/FMA they use no rounding or FMA instructions.
- **8-wide noise** (`library/std/math/noise.ed/.edh`): `perlin(x, y, seed)`, `perlin(x, y, z, seed)`,
  `fbm(x, y, octaves, lacunarity, gain, seed)` and `fbm(x, y, z, ...)` on `f32x8` lanes, bit for bit the f32 results.
- **Fixed: `@std::simd::multiversion` copies called their callees at the build's level.** A `f32x8` passed from an AVX2
  copy to a helper arrived in the wrong registers (wrong results in debug builds). Now each copy calls copies of its
  callees made for its level, all the way down (`level_variant_of`), as the docs said. A multiversion function can't take
  or return a vector wider than 16 bytes by value (E4210): its dispatcher couldn't pass it on.
- **Fixed: copies were named `name@level`;** in a plugin `.so` the linker read that as a symbol version and failed. They
  are `name.cpu.level` now.
- **Fixed: the default heap ignored alignments past 16 bytes** (`std.ed`, `global_allocator`): a `darray` of a struct
  holding an `f32x8` crashed at `x86_64_v3` (aligned AVX stores into a 16-byte aligned block).
- Tests: `action/run/simd_math`, `noise_simd`, `aligned_heap`, `multiversion_callees`; `feature/21-simd/vectors` and
  `multiversion_bad` extended. Docs: `simd.md` (vector math, multiversion), `stdlib/math/math.md` (8-wide noise).
- Cloud: unit 203/203, feature 242/242, action 133/138 (the same 5 as before).
