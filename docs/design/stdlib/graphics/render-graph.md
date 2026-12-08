# Render graph: `std::graphics::graph`

A frame is a list of passes. Each pass says which textures and buffers it reads and writes, and gives a function that records its commands. From that, the graph works out every frame which passes are needed, which state changes (barriers) go before each pass, how long each temporary texture lives and which of them can share memory. The pass functions only record draws and dispatches.

```edax
namespace rg = std::graphics::graph;
namespace vk = std::graphics::vulkan;

mut rg::vulkan_graph<vk_13, renderer> g = rg::vulkan_graph<vk_13, renderer>::make(gpu, rg::vulkan_graph_options{})?;

match (chain.begin_frame(size.width, size.height)) {
    std::some(f) => {
        g.begin_frame();
        rg::texture back  = g.import_frame(f);
        rg::texture depth = g.create_texture(rg::texture_desc{ .name = "depth", .format = rg::pixel_format::d32_float, .width = f.width, .height = f.height });
        rg::texture hdr   = g.create_texture(rg::texture_desc{ .name = "hdr", .format = rg::pixel_format::rgba16_float, .width = f.width, .height = f.height });

        mut auto opaque = g.pass("opaque");
        opaque.color(hdr, rg::load_op::clear, rg::clear_value::rgba(0.0, 0.0, 0.0, 1.0));
        opaque.depth(depth, rg::load_op::clear, rg::clear_value::depth_of(1.0));
        opaque.run([](mut renderer& r, mut rg::vulkan_pass<vk_13>& ctx) {
            ctx.begin_rendering();
            r.draw_opaque(ctx.commands());
            ctx.end_rendering();
        });

        mut auto tonemap = g.pass("tonemap");
        tonemap.sample(hdr);
        tonemap.color(back, rg::load_op::dont_care, rg::clear_value{});
        tonemap.run([hdr](mut renderer& r, mut rg::vulkan_pass<vk_13>& ctx) {
            u32 source = r.table.add_sampled_image(ctx.view(hdr));
            ...
        });

        g.execute(f.commands, mut my_renderer)?;
        chain.end_frame(f)?;
    },
    std::none => {},
}
```

## Rules

### Two layers
- **The core**, `frame_graph<F>` in `std::graphics::graph`, knows no graphics API. It holds the frame (resources, passes) and compiles it into a `plan`: which passes run, the transitions before each, the lifetimes and memory offsets of transient textures. `F` is the type of the pass functions. It needs no GPU, so its decisions are tested on their own.
- **A backend** carries plans out. `vulkan_graph<A, C>` (`std::graphics::graph::vulkan`, loaded when a program names both the graph and Vulkan) wraps a `frame_graph<std::inline_function<void(mut C&, mut vulkan_pass<A>&), 64>>`. An OpenGL backend can use the same core.

### Resources
| Kind | Made with | Lives |
|---|---|---|
| Transient | `create_texture(desc)`, `create_buffer(desc)` | One frame. Contents undefined at the first use; textures that don't live at the same time share memory |
| Persistent | `persistent_texture(desc)`, `persistent_buffer(desc)` | Across frames, found by name: ask for it every frame. A new description makes it new |
| History | `history_of(desc)` → `history{ current, previous }` | Two persistent textures that swap every frame (temporal anti-aliasing, reprojection). `previous` is undefined in the first frame |
| Imported | `import_texture`, `import_image(img, now, after)`, `import_frame(f)`, `import_buffer(b)` | The program's. The graph takes it from its start state and leaves it in its end state |

- Handles (`texture`, `buffer`) are 32-bit copy values, valid in the frame that made them.
- `texture_desc`: name, `pixel_format` (API-neutral), size, mips, layers, samples, `texture_shape` (flat, volume, cube). Usage flags are worked out from what the passes do with the texture; persistent textures get every usage their format allows, so a new pass never remakes them.
- Ranges: `t.mip(2)`, `t.mips(1, 4)`, `t.layer(3)`, `t.layers(0, 6)`, `t.all()`. **State is tracked per mip and per layer**: a bloom chain that reads mip n and writes mip n + 1 gets one exact barrier per step.
- `import_frame(f)` imports a swapchain image (start undefined) and presents it at the end of the frame.

### Passes
- `g.pass(name)`, `g.compute_pass(name)`, `g.ray_tracing_pass(name)`, `g.transfer_pass(name)` return a `pass_builder`. The kind decides the pipeline stages of the pass's barriers: a compute pass waits at the compute stage, a ray tracing pass at the ray tracing stage, not at all stages.
- What the pass does:
  - `use_texture(range, access_kind)`, `use_buffer(buffer, access_kind)`, and the shorthands `sample(t)`, `storage(t, how)`;
  - `color(t, load, clear)`, `color_range(range, load, clear)`, `depth(t, load, clear)`, `depth_test(t)` (depth test without writing);
  - `side_effects()`: keep the pass even when nothing uses what it writes.
- `access_kind`: `sampled`, `storage_read`, `storage_write`, `storage_read_write`, `color_attachment`, `depth_attachment`, `depth_read`, `transfer_src`, `transfer_dst`, and for buffers `uniform`, `vertex`, `index`, `indirect`.
- `run(function)` ends the declaration. The builder is `@std::must_use`: a builder dropped without `run()` is a compile error.
- **The pass functions don't allocate:** they are `std::inline_function<..., 64>`, so they capture handles by value. A stored lambda can't keep references in Edax; the program's state comes in as the `C&` given to `execute()`.
- The passes run in the order they were added.

### Compiling
- **Culling:** a pass runs when it has side effects, or writes something that outlives the frame (persistent, history, imported) or that a later running pass reads. One walk from the last pass to the first.
- **Lifetimes and memory:** each transient texture lives from its first to its last running pass. The textures are placed (biggest first) at the lowest offset where they overlap no texture that lives at the same time, so the frame needs memory for its widest moment, not for all its textures. Textures the memory type doesn't fit keep their own memory.
- **Transitions:** for every subresource the graph knows the last write and the reads since. Before a pass:
  - a layout change, a write after a write, or a write after reads gets a barrier that waits for exactly those;
  - a read gets a barrier only when the write it reads isn't yet visible to that kind of pass (a texture read in the fragment shader, then in a compute shader, gets one barrier each, the second read after the second write none);
  - per-subresource transitions are merged into runs of layers and mips.
- **Memory handed over:** the first use of a transient texture waits for the last use of the textures that had its bytes before. The first use in a frame also waits for the last frame's uses of transient memory, since the same images and bytes are used again.
- **Imported resources** wait, at their first change in the frame, for whatever used them before (the graph doesn't know what that was). Reads that need no layout change wait for nothing.
- **Plan reuse:** the frame's shape (resources, passes, uses) is hashed. When it equals one of the last two frames' (two, because history textures alternate), `plan.reused` is set, and the Vulkan backend keeps its images, views and memory for that shape.
- **Errors** come with the pass's name and where it was written, all at once: "pass 'bloom' (render/bloom.ed:42): reads 'hdr' (mip 0, layer 0), which no pass writes before it". Also: a pass without `run()`, a range outside its texture, attachments in a compute pass, handles of another frame. Nothing is recorded when there is an error.

### The Vulkan backend
- `execute(command_buffer, mut context)` compiles the frame and records it: per pass one `vkCmdPipelineBarrier2` with every transition, a debug label (with debug labels on), a timestamp, and the pass function with a `vulkan_pass<A>`.
- `vulkan_pass<A>`: `commands()`, `vk()`, `gpu()`, `image(t)`, `view(t)`, `view_of(range)` (only ranges the pass declared; anything else panics, because the graph didn't put it in the right state), `buffer_handle(b)`, `buffer_address(b)`, `begin_rendering()` / `end_rendering()` (dynamic rendering with the pass's attachments, load and store operations and clear values, viewport and scissor of the attachment size), `render_width()`, `render_height()`.
- A colour or depth attachment whose transient texture no later pass uses is not stored (`VK_ATTACHMENT_STORE_OP_DONT_CARE`).
- Transient textures of one shape share one block of device memory from the device's allocator; persistent textures and buffers have their own.
- `timings()`: the GPU time per pass of the newest finished frame (timestamps, read without waiting). While std::trace records, each timed pass is also a GPU zone on the trace clock (see [Tracing](../system/tracing.md)). `dump()`: the plan as a table (passes running or dropped, what they read and write, transient textures with their lifetimes and memory). `transient_bytes()`.

## Planned (not implemented yet)
- Async compute and transfer queues (with queue ownership transfers), split barriers (`vkCmdSetEvent2`), merging passes for tile-based GPUs, reordering passes, ray-tracing resources (acceleration structures), the OpenGL backend.
- `inspect()` for a node view of the graph in the editor (`std::ui::nodes`).

## Rationale
- **The core knows no API:** the decisions that are hard to get right (culling, lifetimes, placement, which barriers) are the same for every API and can be tested as data. A backend only translates.
- **Per-subresource states:** mip chains and cube faces are everywhere in a 3D renderer (bloom, environment prefiltering, shadow cascades). Whole-image tracking either adds barriers that serialize the chain or misses hazards.
- **Pass functions without references:** in C++ a render graph captures `this` and references to the scene in its lambdas and hopes they outlive the frame. In Edax the stored function can't hold a reference, so the scene comes in through `execute`'s `C&`: the borrow is visible and checked, and the functions fit in 64 bytes without allocating.
- **Order kept as written:** reordering passes saves little on desktop GPUs and makes frames hard to read in a debugger; culling and exact barriers give most of the benefit.
