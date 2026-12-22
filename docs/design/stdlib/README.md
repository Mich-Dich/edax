# The Standard Library

Everything in `std::` is ordinary Edax code, except for the few things the compiler must provide. This page explains the library's rules and lists every area with its page.

## Rules

### Naming
- Always `std::`-qualified. There is no `using`; a file can shorten a namespace with an alias (see [Namespaces](../language/organization/namespaces.md)).
- `snake_case`, with **full words over abbreviations**: `std::error`, not `std::err`. Established short forms are kept where they are clearer than the long name: `darray`, `str`, `ptr`, `io`.
- Names say what something *is*. There is no `std::list`: in C++ that name means a linked list.
- **The boundary test:** if a feature can be written as an ordinary Edax function or type, it belongs in `std::`, not in the language.

### Map of the library
| Area | Names | Page |
|---|---|---|
| Core | `std::take`, `replace`, `swap`; `std::checked_*`, `std::saturating_*`; bit functions; `std::hash`, `std::hashable`; `std::ordering`, `std::sort_order`; `std::comparable`, `std::cloneable`, `std::formattable`; `std::exit_code`, `std::panic`, `std::set_panic_hook`; `std::version` | [Core utilities](core/utilities.md) |
| UUIDs | `std::uuid`: random (v4), time-ordered (v7) and name-based (v5) ids, text, bytes, hashing | [UUIDs](core/uuid.md) |
| Optimizer facts, layout | `std::assume`, `std::unreachable`, `std::bit_cast`, `std::padding<N>`, `std::nonzero<T>` | [Core utilities](core/utilities.md), [Memory layout](../language/user-types/layout.md) |
| Results | `std::result<T, E>`, `std::option<T>`, `std::ok`, `std::error`, `std::some`, `std::none` | [Error handling](../language/errors/error-handling.md) |
| Strings | `std::string`, `std::string_with<A>`, `std::str`, `std::static_str` | [Strings](text/strings.md) |
| Formatting | `std::format_args`, `std::format`, `std::print`, `std::println`, `std::eprint`, `std::eprintln` | [Formatting and printing](text/formatting.md) |
| Sequences | `std::darray<T>`, `std::array<T, N>`, `std::span<T>`, `std::bitset<N>` | [Sequences](containers/sequences.md) |
| Maps | `std::hash_map<K, V>`, `std::tree_map<K, V>`, `std::map_entry<K, V>` | [Maps](containers/maps.md) |
| Pointers | `std::unique_ptr<T>`, `std::shared_ptr<T>`, `std::weak_ptr<T>` (and the language's `std::raw_ptr<T>`) | [Smart pointers](memory/smart-pointers.md) |
| Allocators | `std::allocator`, `std::global_allocator`, `std::arena`, `std::arena_allocator`, `std::sealable_allocator`, `std::seal_heap`, `std::no_allocator`, `std::no_allocations` | [Allocators](memory/allocators.md) |
| Raw memory | `std::raw::allocate`, `read`, `write`, atomics, futex, `cycle_counter`, `std::raw::array<T, N>` | [Raw memory](memory/raw-memory.md) |
| Generators and tasks | `std::sequence<T>`, `std::boxed_generator<T>`, `std::awaitable<U>`, `std::boxed_awaitable<T>`, `std::waker` | [Generators](../language/functions/generators.md) |
| Type-erased references | `std::any_ref` / `std::any_mut`: a reference to a value of any type, with its `std::meta::type_id`; `get<T>()` gives `std::option<T&>` (`std::option<mut T&>`) | [Core utilities](core/utilities.md) |
| Callables | `std::function<R(A...), I...>`, `std::inline_function<R(A...), N>`, `std::fn_ptr<R(A...)>`; **planned:** `std::any_of<I...>` | [Lambdas](../language/functions/lambdas.md) |
| Threads | `std::thread::spawn`, `handle<R>`, `scoped_handle<R>`, `options`, `id`, `sleep`; `std::sendable`, `std::shareable`, `std::thread_bound`; `std::cache_aligned<T>`; `std::fiber`, `std::fiber_stack`, `std::raw::stack_switch`, `std::raw::stack_start`, `@std::may_switch_fiber` | [Threads](concurrency/threads.md) |
| Synchronization | `std::atomic<T>`, `std::memory_order`, `std::mutex<T>`, `std::rw_mutex<T>`, `std::condition` | [Synchronization](concurrency/synchronization.md) |
| Channels | `std::channel<T>`, `std::channel_sender<T>`, `std::channel_receiver<T>` | [Channels](concurrency/channels.md) |
| Versions, handles, deferred release | `std::versioned<T>`, `std::handle<T>`, `std::handle_pool<T>`, `std::retire_queue<T>`; `@std::must_consume` | [Singletons](../language/memory/singletons.md) |
| Events | `std::event::bus<C>`, `dispatch<C>`, `subscription`, `flow`, `router`, `inbox<E>`, `poster`; `@std::event::request` | [Events](events/events.md) |
| State machines | `std::fsm::machine` (from data: states and transitions by index, conditions, exit times, events, consumed triggers), `transition`, `condition`, `compare`, `step`, `holds`, `reached`, `tracker<S>` (over an enum), `bind_names<S>`, `indices_of<S>` | [State machines](fsm/fsm.md) |
| Thread pool | `std::thread_pool`, `task<R>`, `scoped_task<R>`; `std::parallel::sort`, `find`, `transform`, ... | [Thread pool](concurrency/thread-pool.md) |
| Entities | `std::ecs::world` (entities, components, queries from lambda parameters, `each_table`, `par_each`, `par_each_rows`, resources, events, change detection, hierarchy, systems and stages, saving, loading, merging, forgetting a plugin's code), `std::ecs::entity`, `filter`, `commands`; `@std::ecs::resource`, `@std::ecs::tracked`, `@std::ecs::persist`, `@std::ecs::transient` | [Entity component system](ecs/ecs.md) |
| Time | `std::time::duration`, `instant`, `wall_time`, `civil_time`, `zone`, `loop_repeat_limiter` (fixed-rate loops) | [Time](time/time.md) |
| Dynamic libraries | `std::plugin_library`, `std::plugin<I>`, `std::c_library` (`function`, `table<T>`), `std::hot_reload` (hot reload of programs) | [Dynamic libraries and plugins](system/dynamic-libraries.md) |
| Tracing | `std::trace::begin`, `begin_named`, `zone`, `@std::trace::profile`, `frame`, `counter`, `message`, `gpu_zone`, `intern`, `enable`/`disable`, `compiled()`, `add_options` (`-Dtracing`, `-Dtrace_allocations`), `drain`, `reader`; `std::trace::capture` (lanes, statistics, Chrome JSON); `std::ui::profiler::timeline`, `statistics` | [Tracing](system/tracing.md) |
| Processes | `std::process::command`, `child`, `exit_status`, `completed`, `stream`, `error` | [Processes](system/processes.md) |
| Assets | `std::asset`: `@kind`, `registry` (kinds, handlers, factories, catalog, load/save/import, hot reload, `forget_code`), `ref<T>`, resident assets, `reader`/`writer`, `archived<T>` | [Assets](io/asset.md) |
| Values as bytes | `std::archive`: `save`, `load`, `writer`, `reader`, `archivable`, `@skip`, `@renamed`, `supports<T>()`, `name_hash` | [Archive](io/archive.md) |
| Files and environment | `std::file`, `std::io_error`, `std::filesystem::path` (`absolute_path`, `relative_path`), mount tables, `walk`, `watch`, `rotating_file`, `std::env` | [Files and environment](io/io.md), [Filesystem](io/filesystem.md) |
| Sound | `std::audio::system` (`start`: PipeWire, else ALSA, or `EDAX_AUDIO`; `start_with`; `null`), `devices`, `open_input` (capture), `device_info`, `stream` (`open_output`: a function called on an audio thread per block), `stream_options`, `stream_format`, `block_info`, `stream_state`, `error`; `offline` streams (`render`); `ring<T>`, `ring_writer<T>`, `ring_reader<T>` (wait-free, two threads); `buffer`, `channel_layout`, `from_int16` ... `to_int24` (dithered), `interleave`, `remix`, `resampler`, `resample`, `peak`, `rms`, `decibels`, `zero_crossings`, `spectrum`; `sound`, `loop_range`, `decode` (WAV, QOA, FLAC, Ogg Vorbis, MP3), `decoder` (streaming, `seek`), `encode_wav`, `encode_qoa`; `mixer` (`open`, `make`, `play` with `voice_options`, `stop`, `set_volume`, `set_pan`, `set_pitch`, `set_paused`, buses with `set_bus_volume`, `set_mute`, `set_solo`, `level`; virtual voices, `per_sound` limits), `mixer_renderer`, `voice`, `bus`, `meter`, effect chains (`add_effect`, `set_control` to the sample, `set_bypass`, `replace_effect`), `ducking`; `effect` (an interface), `parameter`, `@control`, `controls`, `control_index`, `set_control`, `gain`, `panner`, `biquad`, `three_band`, `delay`, `chorus`, `reverb` (decay per band), `compressor`, `limiter`, `distortion`, `convolution`; 3-D: `listener`, `emitter` (`falloff`, `cone`, spread, Doppler, air), `acoustics` (occlusion per band, apparent position, extra delay, sends, paths), `stream` (a `decoder` read a second ahead by the mixer's worker), `stream_ready`, `crossfade`, `stop_at`, `set_volume_at`, `tempo` (`next_beat`, `next_bar`); `set_listener`, `set_emitter`, `set_acoustics`, `speaker_gains` (stereo, quad, 5.1, 7.1), `distance_gain`, `cone_gain`, `doppler_factor` ; procedural: `oscillator`, `noise`, `envelope`, `generator`, `synth_voice`, `engine`, `wind`, `render`, `play_generator`, `set_generator`; on screen (`std::ui::audio`): `w.level_meter`, `w.waveform`, `w.waveform_of` | [Sound](audio/audio.md), [mixer](audio/mixer.md), [effects](audio/effects.md), [3-D](audio/spatial.md), [synth](audio/synth.md), [widgets](audio/widgets.md) |
| Text formats | `std::text::scanner`, `problem`, `value`; `block`, `entry`, `read_blocks`, `write_blocks`; `uncommented`, `quoted`, `unquoted`, `words` | [Reading text formats](text/scan.md) |
| Settings files | `std::config::file` (`key = value` lines, comments kept; `get_as<T>`, `read<T>`, `write`), `value_in`, `value_of`, `set_value`, `list` | [Settings files](io/config.md) |
| Program settings | `std::settings::registry`, `add<T>`, `entry`, `field_about`; `@std::settings::page` | [Program settings](io/settings.md) |
| Node graphs | `std::graph::document` (`read_document`, `write_document`), `value`, `evaluate`, `library`, `node_kind`, `check`, `flow_state`, `run_flow_node`, `waves`, `result_cache`; `std::graph::editor::canvas_panel`, `details_panel`, `members_panel`, `look` | [Node graphs](graph/graph.md) |
| File picker | `std::ui::files::pick`, `folder_view`, `choice`, `choices`, `list`, `fits` | [Picking a file of a folder](ui/files.md) |
| Modelling | `std::modeling::geometry` (points, vertices, primitives, attributes, groups), `box`, `extrude`, `fuse`, `normals`, `curve`, `sweep`, `loft`, `revolve`, `boolean`, `sdf`, `mesh_sdf` | [Modelling](geometry/modeling.md) |
| Pass timing | `std::timing::lane_timer`, `lane`, `part`, `board`, `working_ms`, `waiting_ms` | [Where a pass goes](system/timing.md) |
| Undo for a world | `std::ecs::edit::begin`, `end`, `undo`, `redo`, `name`, `finish`, `forget`, `current`; `history`, `step`, `describer` | [Undo and redo](ecs/edit.md) |
| Command-line arguments | `std::args::parse<T>`, `std::args::error`, `std::args::help<T>`; `@std::args::positional`, `option`, `flag`, `range`, `subcommand`, `command`, `flatten`, `skip`, `program` | [Command-line arguments](io/args.md) |
| Windows | `std::windowing::system`, `window`, `gl_window`, `vulkan_window`, `native_handle`, events, `input_state`, `bindings<A>`, `opengl::share_group`, `opengl::frame`, `vulkan::loader`, `file_dialog` | [Windowing](windowing/windowing.md) |
| Graphics APIs | `std::graphics::api`, `api_name`, `function_source`; `std::graphics::opengl` and `std::graphics::vulkan` (made from the Khronos registries) | [Graphics APIs](graphics/graphics.md) |
| Vulkan helpers | `std::graphics::vulkan::device<A>` (`make`, `make_for_window`, `make_for_surface`), `memory_allocator<A>`, `tlsf`, `buffer<A>`, `gpu_image<A>`, `sampler<A>`, `uploader<A>`, `frames<A>`, `swapchain<A>`, `bindless<A>`, `set_layout<A>`, `descriptor_arena<A>`, `shader<A>`, `pipeline_layout<A>`, `pipeline<A>` (`add_stream<T>`), `pipeline_cache<A>` | [Vulkan helpers](graphics/vulkan.md) |
| GPU data layouts | `std::graphics::layout::of<T>`, `description`, `field`, `format`, `component`, `rules`, `fits<T>`, `@layout::block`, `@layout::as`, `@layout::location`, `@layout::skip`, `@layout::vector`, `@layout::matrix`, `vulkan_format`, `opengl_attribute_of` | [GPU data layouts](graphics/layout.md) |
| Shaders at run time | `std::graphics::shaders::compiler` (`make`, `compile`, `compile_file`, `add_include_dir`, `define`), `options`, `stage`, `language`, `stage_of` | [Shaders at run time](graphics/shaders.md) |
| SPIR-V reflection and checks | `std::graphics::spirv::reflect`, `reflection`, `variable`, `block`, `member`, `value_type`, `check_vertex_input<T, U, V>`, `check_block<T>`, `check_push_constants<T>`; `module` (`read`, `verify_*`) | [SPIR-V](graphics/spirv.md) |
| Render graph | `std::graphics::graph::frame_graph<F>`, `pass_builder<F>`, `texture`, `buffer`, `plan`; `vulkan_graph<A, C>`, `vulkan_pass<A>` | [Render graph](graphics/render-graph.md) |
| Math | `std::math`: `vec2/3/4`, `mat2/3/4`, `quat`, `transform` (all generic, `f32` by default), typed angles (`radians`, `deg(45.0)`), projections, `aabb`, `sphere`, `plane`, `ray`, `frustum`, `cull`, curves, `rect`, `color`, `oklch`; `std::math::ease` (easing curves), `std::math::noise` (Perlin, simplex, Worley, fbm), `std::math::pack` (packed formats) | [Math](math/math.md) |
| Geometry | `std::geometry`: bounds (boxes and spheres) of meshes of any vertex type, read through an accessor, triangle checks (open, non-manifold, degenerate and duplicate), screen metrics and level selection, backface cones and the cluster cut | [Geometry](geometry/geometry.md) |
| Images | `std::image::rgba8`, `decode`, `decode_png`, `decode_qoi`, `decode_jpeg`, `encode_png`, `encode_qoi`, `inflate_zlib` | [Images](image/image.md) |
| Fonts | `std::text::font`, `distance_field`, `line_metrics`, `outline` | [Fonts](text/fonts.md) |
| User interfaces | `std::ui::theme`, `palette`, `controls_style`, `skin`, `painter`, `paint::*`, `text_style`, `fonts`, `draw_list`, `texture`; `std::ui::opengl::renderer<A>` | [User interface core](ui/core.md) |
| UIs on the screen | `std::ui::display::screen` (`open`, `window`, `upload`, `release`, `draw`, `draw_and_capture`): a window showing std::ui's draw lists; `presenter`: the same into a window made elsewhere; `window_options`, `error`; `std::ui::vulkan::renderer<A>` (`draw`, `upload`, `add_view`, `release`), `target`, `presenter<A>`, `presenter_options`: the same with Vulkan | [Display](ui/display.md) |
| UIs from types | `@ui::range`, `label`, `unit`, `group`, ... (annotations), `ui::form<T>`, `ui::edit`, `ui::rules`; `scope.inspect`, `field` | [UIs from types](ui/forms.md) |
| Immediate-mode UI | `std::ui::immediate::context`, `frame`, `scope` (windows, sections, cards, rows, buttons, checkboxes, toggles, sliders, progress, own widgets); `std::ui::input_of` | [Immediate-mode widgets](ui/immediate.md) |
| Docking | `std::ui::dock::layout` (splits, tab stacks, the central area, floating stacks, closed windows; text), `workspace` (named layouts, saving), `f.dockspace`, `space.window`/`document`, `w.split_x`/`split_y`, `window_menu` | [Docking](ui/docking.md) |
| Styled look | `std::ui::styled::settings` (one value: accent, brightness, corners, density, glow, backdrop, colours; `to_text`/`parse`), `apply`, `make_skin`, `tokens`; widgets `button`, `page_header`, `section`, `text_field`, `options`, `toggle`; shapes `box`, `outline`, `glow`, `backdrop`, `tag`, `dot`, `segments` | [Styled](ui/styled.md) |
| Tools and editors | `ui::theme::studio`, `ui::skin::studio`, `ui::icon` and `draw_list::draw_icon`; `scope.icon_button`, `icon_toggle`, `badge`, `spacer`, `menu`, `menu_item`, `available_height`; `frame.panel(id, rect, order, inset)` | [Tools and editors](ui/studio.md) |
| Node editor | `std::ui::nodes::editor` (`w.node_editor`: nodes with pins and scope bodies, links, frames, selection, zoom, minimap, styles), `nodes::edits`, `nodes::topological_order`; `nodes::graph<K>` and `nodes::graph_editor` (a whole editor from an enum of kinds: `@nodes::kind`, `@nodes::in`, `@nodes::out`, `@nodes::converts`, add-node menu, copy and paste, undo, text files) | [Node editor](ui/nodes.md) |
| Plots and debug tools | `std::ui::plot::scope` (`w.plot`: lines, areas, scatter, bars, reflection, logarithmic axes), `history<T, N>`, `decimate`, `w.sparkline`, `w.stat`; `std::ui::debug::perf_overlay`, `log_sink`, `log_view` | [Plots and debug tools](ui/plots.md) |
| Logging | `std::log::info` ... `fatal`, `validate`, `ensure`, `session`, sinks, patterns | [Logging](logging/logging.md), [Logging output](logging/output.md) |
| Call sites | `std::call_site`, `std::implicit<T>` | [Functions](../language/functions/functions.md) |
| SIMD | `std::simd::vec<T, N>` (`f32x8`, ...), `std::simd::mask<N>`, `std::simd::block<N>`, `std::simd::blocks`, `std::simd::native_lanes`, `std::simd::x86::*`, `std::simd::arm::*` | [SIMD](../language/simd/simd.md) |
| Compile time | `std::is_integer`, `std::is_float`, `std::is_same`, `std::implements`, `std::is_plain_bits` (and the constraint `std::plain_bits`), `std::size_of`, `std::align_of`, `std::type_name` | [Compile-time evaluation](../language/compile-time/compile-time.md) |
| Reflection | `std::meta::*`, `std::meta::type_id`, `std::meta::layout_hash`, `std::embed`, `std::embed_text`, `std::meta::runtime_info`, `std::meta::find_type`, `std::meta::describe` | [Metaprogramming](../language/compile-time/metaprogramming.md) |
| Annotations | `std::derive::*`, `std::deprecated`, `std::allow`, `std::must_use`, `std::inline_always`, `std::inline_never`, `std::cold`, `std::test`, `std::optimize`, `std::float_mode`, `std::no_checks_left`, `std::interior_mutable`, `std::layout`, `std::hot_reload_state`, `std::must_consume`, `std::owns_values`, `std::kept`, `std::runs_kept`, `std::reflect` | [Annotations](../language/compile-time/annotations.md) |
| Diagnostics | `std::diagnostic`, `std::compile_error`, `compile_warning`, `compile_note`, `std::location_of`, `std::is_compile_time`, `std::literal_text` | [Checks](../language/errors/checks.md) |
| Build | `std::build::graph`, `std::build::mode::*`, `std::build::current_mode`, `mode_is`, `std::build::setting<T>`, `target_has`, `capability`, `std::build::package` | [Build modes](../build/build-modes.md), [Build system](../build/build-system.md), [Packages](../build/packages.md) |

`import std;` makes all of it available; `import std::filesystem;` and the like load only part of it.

### What the compiler provides
The library is Edax code built on `std::raw` (see [Raw Memory: `std::raw`](memory/raw-memory.md)) and a few `extern(std::build::language::c)` functions. The compiler provides only what can't be written in Edax:
- the `std::raw` intrinsics,
- `std::option` / `std::result` methods and `?` (see [Error Handling](../language/errors/error-handling.md)),
- formatting (`f"..."`, `std::format`, printing),
- `std::checked_*` / `std::saturating_*` and the bit functions,
- the compile-time functions (`std::size_of`, `std::meta::...`, the diagnostic functions),
- `std::graphics::opengl` and `std::graphics::vulkan`, which edaxc writes from the Khronos registries it embeds (see [Graphics APIs](graphics/graphics.md)).

Binary files of the library (the fonts of `std::text::font`, the shaders of `std::ui::opengl` and the SPIR-V of `std::ui::vulkan`) are built into edaxc too: `std::embed` and `std::embed_text` in a std module read them from edaxc, not from the disk.

### Performance
The standard library is meant to be the fast option, not a baseline that needs a third-party replacement. Each container uses the design the fastest C++ libraries converged on, and its layout is part of its page. None of this weakens safety: every public operation stays bounds- and state-checked; the `unsafe` code is inside the library, behind the same API. Edax functions have no exceptions, so the optimizer can inline and specialize across the whole program.

## Rationale
- **Library over language:** the boundary test keeps the language small. A feature in `std::` can be read, debugged and replaced like any other code.
- **Full names:** `std::error` and `std::darray` are longer than `err` and `vec`, but every reader understands them without a glossary.
