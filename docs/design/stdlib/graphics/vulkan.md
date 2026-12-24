# Vulkan helpers: `std::graphics::vulkan`

[`std::graphics::vulkan`](graphics.md) is Vulkan as the registry describes it: every command, struct and constant, nothing more. The helpers in the same namespace do what every Vulkan program writes again: make a device, manage GPU memory, keep frames in flight, present to a window, make buffers, images and pipelines, and destroy objects only once the GPU is done with them. They are ordinary Edax code over the generated module; a program can use any of them alone and the raw API next to them.

```edax
namespace vk = std::graphics::vulkan;
compile_time std::graphics::api vk_13 = std::graphics::api{
    .name = std::graphics::api_name::vulkan, .version = std::version{ .major = 1, .minor = 3 } };

mut wnd::system sys = wnd::system::start()?;
vk::device<vk_13> gpu = vk::device<vk_13>::make_for_window(vk::device_options{ .validation = true }, mut window)?;
mut vk::swapchain<vk_13> chain = vk::swapchain<vk_13>::make(gpu, vk::swapchain_options{})?;
vk::buffer<vk_13> constants = vk::buffer<vk_13>::make(gpu, vk::buffer_desc{
    .size = 256, .usage = vk::VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, .memory = vk::memory_usage::gpu_upload })?;
```

## Rules

### Every helper takes the program's api
The helpers are templates over the `std::graphics::api` the program states once (`device<vk_13>`, `buffer<vk_13>`), like `functions<A>`. They need Vulkan 1.3 (synchronization2 and dynamic rendering): `device<A>` with an older `A` is a compile error.

### The device: `device<A>`
- `device<A>::make(options)` makes a device without a window (tools, tests, compute); `make_for_window(options, mut window)` makes the window's surface and takes a GPU whose queue presents to it.
- `make_for_surface(options, native)` does the same for a window given by its [`std::windowing::native_handle`](../windowing/windowing.md#native-handles): a window of `std::windowing`, of another library, or of the program that loaded this code as a plugin. The device makes the surface and owns it. It is `unsafe`: the window must stay open until the last device handle is gone, which the compiler can't check.
- What `make` does: opens libvulkan (`vulkan_library`, no window system needed), makes the instance (with `VK_LAYER_KHRONOS_validation` and a debug messenger when `validation` is set and the layer is installed), picks the GPU (`gpu_preference`: discrete, integrated, software; or `gpu_index`), makes one queue that draws, computes and presents, and enables:
  - always: synchronization2, dynamic rendering, timeline semaphores;
  - when the device has them: buffer device addresses, descriptor indexing (bindless), scalar block layout, sampler anisotropy, large points and wide lines, polygons drawn as lines or points (`gpu_info.wireframe`), geometry shaders and with them `gl_PrimitiveID` in fragment shaders (`gpu_info.geometry_shader`), indirect draws with several commands per call (`gpu_info.multi_draw_indirect`), with first instances other than 0 (`indirect_first_instance`) and with the count read from a buffer (`indirect_count`, `vkCmdDrawIndexedIndirectCount`; `max_draw_indirect_count`), 64-bit integers in shaders, `VK_EXT_memory_budget`, and hardware ray tracing (acceleration structures, ray tracing pipelines and ray queries; `gpu_info.ray_tracing`, `ray_query` and the sizes the shader binding table needs) unless `device_options.ray_tracing` is off.
  `info()` says what the device is and what is on (`gpu_info`).
  - `gpu_info.ray_tracing_emulated` is set when the driver offers that ray tracing without hardware for it: a software device traces on the CPU, and NVIDIA's cards without RTX (GTX, TITAN X, Quadro P and M) trace in ordinary shaders. The pictures are the same, many times slower: slow enough that a scene traced every frame runs into the driver's timeout and the device is lost. A program that traces every frame treats it as no ray tracing; one that traces once (a bake) can still use it.
- A `device<A>` is a **handle**: `clone()` is another handle to the same device, and the device is destroyed when the last handle is gone. Every helper object keeps a handle, so the device outlives everything made from it, whatever order the program drops things in.
- With `make_for_window` the surface belongs to the window (`std::windowing`): the window must be destroyed before the last device handle. Declare the window after the device. With `make_for_surface` the surface belongs to the device and the window must outlive it.
- `vk()` gives the device's commands; `instance()`, `physical_device()`, `handle()`, `queue()`, `surface()` the handles.
- Validation messages (warnings and errors) are printed to stderr and counted: `validation_messages()`. `set_name` and `begin_label` / `end_label` name objects and mark commands for validation messages and debuggers when debug labels are on (`debug_labels`, or `validation`).

### Submitting, and destroying what the GPU may still use
- `submit(submission)` sends command buffers to the queue (thread-safe) and signals the device's **timeline semaphore**; the value returned is reached when they have finished. `wait(value, timeout)`, `completed()`, `wait_idle()`.
- `retire(kind, handle, memory)` destroys an object once every submission made so far, and the next one, have finished. Every helper destroys its objects this way, so dropping a buffer that a frame in flight still reads is safe. Retired objects are destroyed by `submit()` (and `collect()`, `wait_idle()`) once the GPU has passed their value.
- `present(swapchain, image, semaphore)` is the queue's `vkQueuePresentKHR`, with the same lock as `submit`.

### GPU memory: `memory_allocator<A>` and `tlsf`
- `vkAllocateMemory` is slow and limited (often 4096 allocations per device), so buffers and images get pieces of big blocks. Each device has one allocator (`gpu.memory()`); it is thread-safe.
- **Blocks:** 256 MiB (`allocator_options.block_size`), an eighth of the heap for heaps up to 1 GiB. The first blocks of a memory type are smaller and grow, so a small program doesn't take a full block. Near the heap's budget, new blocks are as small as the request allows. One empty block per pool is kept for reuse; others go back to the driver.
- **Pieces:** a TLSF allocator per block (`tlsf`: two-level segregated fit, constant time, neighbours merged on free). `tlsf` knows nothing about Vulkan and is public: the render graph and programs use it to place things in a range.
- **Own memory:** resources bigger than half a block, and those the driver asks for (`VkMemoryDedicatedRequirements`), get their own `VkDeviceMemory`.
- **Buffers and images never share a block** (`resource_kind::linear` / `optimal`), so `bufferImageGranularity` never matters.
- **The memory type comes from what the memory is for** (`memory_usage`):

| Usage | For | Type |
|---|---|---|
| `gpu_only` | Render targets, meshes, textures | Device-local, not host-visible when possible (resizable BAR stays free) |
| `upload` | Staging: the CPU writes once, the GPU reads once | Host-visible, coherent, not device-local |
| `readback` | The GPU writes, the CPU reads | Host-visible, cached |
| `gpu_upload` | Written by the CPU every frame, read by the GPU | Device-local and host-visible (resizable BAR) when there is such memory, host memory otherwise |

  The best type is the one with the fewest missing preferred flags and present avoided flags; when it is out of memory the next one is tried.
- Host-visible blocks are mapped once; `allocation.mapped` points at the piece. `flush` / `invalidate` are needed only for memory that isn't coherent and do nothing otherwise.
- `stats()` (blocks, pieces, own allocations, live `VkDeviceMemory` objects) and `budgets()` (per heap: size, usage, budget; the driver's numbers with `VK_EXT_memory_budget`, 80% of the heap otherwise).

### Resources
- `buffer<A>::make(gpu, buffer_desc)`: a buffer and its memory. With buffer device addresses on, every buffer can have its address taken (`address()`), so shaders reach buffers through pointers in push constants. `write(offset, span)` and `read<T>(offset, count)` copy to and from mapped memory (with the flush or invalidate).
- `gpu_image<A>::make(gpu, image_desc)`: an image (optimal tiling), its memory and a view of all of it (2D, 2D array, 3D, cube or cube array by `image_kind` and `layers`). It starts `VK_IMAGE_LAYOUT_UNDEFINED`; its layout is the program's (or the render graph's) to track.
- `sampler<A>`: filtering, mipmaps, address mode, anisotropy (clamped to the device), comparison.
- `uploader<A>`: copies into `gpu_only` buffers and images through staging buffers, one command buffer per batch. `copy_to_image` leaves the mip and layer in `SHADER_READ_ONLY_OPTIMAL`. `submit()` returns the batch's timeline value; the staging memory is freed when the batch has finished.
- `format_bytes`, `is_depth_format`, `has_stencil`, `aspect_of`, `image_barrier` (one synchronization2 layout transition) are free functions.

### Frames and the swapchain
- `frames<A>` keeps one command pool and buffer per frame in flight. `begin()` waits (on the timeline) only when the CPU would overtake the GPU by more than the number of frames, resets the slot's pool and begins its command buffer; `end(f)` / `end_with(f, waits, signals)` submit it.
- `swapchain<A>` adds the window: `begin_frame(width, height)` remakes the swapchain when the size changed or the surface says so (`VK_ERROR_OUT_OF_DATE_KHR`, `VK_SUBOPTIMAL_KHR`), acquires an image and returns the `frame` (command buffer, image, view, format, size), or none while the window is minimized. `end_frame(f)` submits (waiting for the acquired image) and presents. The image starts `UNDEFINED` and must end in `PRESENT_SRC_KHR`; the render graph does that with `import_frame`.
- `swapchain_options`: `vsync` (FIFO; otherwise MAILBOX, then IMMEDIATE), `srgb` (B8G8R8A8_SRGB), `images`, `frames_in_flight`, `extra_usage`.
- **More windows on one device:** `unsafe window_surface<A>::make(gpu, native)` makes the surface of another window for a device that presents (made with `make_for_window` or `make_for_surface`); an error when the device's queue can't present to it. `swapchain<A>::make_on(gpu, surface.handle(), options)` is a swapchain on it. Every window then presents through the device's one queue, and an image one window's work made can be shown in another. The surface must outlive its swapchains, and the window the surface.
- One acquire semaphore per frame slot and one present semaphore per swapchain image: a binary semaphore is reused only after its present has waited on it.

### Descriptors
- **Bindless** (`bindless<A>`, needs descriptor indexing): one set with arrays of sampled images (binding 0), storage images (binding 1) and samplers (binding 2), partially bound and updatable after binding. `add_sampled_image(view)` returns the index shaders use; `remove_*` hands the index out again only after the GPU has finished every frame submitted so far. Buffers need no table: their device addresses go in push constants.
- `set_layout<A>` and `descriptor_arena<A>` (per-frame sets, reset when the frame has finished; one arena per frame in flight) for what doesn't fit bindless.

### Pipelines
- `shader<A>::make(gpu, spirv)`: SPIR-V bytes (`std::embed("x.spv")`; copied to words, the magic number checked). GLSL or Slang is compiled by a build step (`glslangValidator`, `glslc`, `slangc`).
- `pipeline_layout<A>::make(gpu, sets, push_constant_bytes)` (push constants visible to every stage) and `push(cmd, value)`, which checks the size.
- `draw_indexed_command` is a `VkDrawIndexedIndirectCommand` as compute shaders write it (20 bytes, `indexed_command_size` apart).
- `graphics_pipeline_desc` + `pipeline<A>::make_graphics`: dynamic rendering (colour, depth and stencil formats instead of a render pass), dynamic viewport and scissor, blending (`none`, `alpha`, `premultiplied`, `additive`), depth test, write and compare, depth bias (`depth_bias`, `depth_bias_slope`: an overlay such as a wireframe over the same triangles), polygon mode (`polygon`: filled, lines, points), culling, any topology (points, lines, triangles, patches), and vertex input. `make_compute` for compute.
- **Vertex input** is none by default: shaders that pull their data from storage buffers or make it from the vertex index need none. `d.add_stream<T>(binding, vk::input_rate::per_vertex)` (or `per_instance`) adds a buffer of `T`s described by [`std::graphics::layout::of<T>`](layout.md): one attribute per field, matrices and arrays taking one location per column and element, at the locations after the ones added so far. Up to 8 bindings and 16 attributes; `add_binding` and `add_attribute` set them by hand.
- `ray_tracing_pipeline_desc` + `pipeline<A>::make_ray_tracing`: stages (ray generation, miss, closest hit, any hit, intersection, callable) and the groups made of them (`shader_group::general`, `triangles`, `procedural`), with the recursion depth clamped to the GPU's.
- `pipeline_cache<A>::load(gpu, path)` / `save(path)`: the driver's compiled pipelines kept between runs, so the second start has no hitches. The path goes through the calling file's [file table](../io/filesystem.md); data from another driver or GPU is ignored.

### Ray tracing
- `acceleration_structure<A>::make(gpu, level, size, name)`: a bottom-level (triangles) or top-level (instances) structure in its own buffer; `address()` is what instances and shaders refer to it by. Destroyed like everything else, once the GPU is done with it.
- `bottom_sizes` / `top_sizes` say what a build needs (structure, build scratch, update scratch); `build_bottom(gpu, cmd, target, geometries, flags)` and `build_top(gpu, cmd, target, instances, count, scratch, flags, update)` record the builds from device addresses. `build_barrier(cmd)` orders builds before the traces (and other builds) that read them.
- `triangle_geometry` is one geometry of a bottom-level structure: positions (`vertex_stride` bytes apart, 32-bit floats), 32-bit indices, opaque or not, and whether its any-hit shader may run only once per primitive.
- `structure_instance` is the 64-byte instance the GPU reads: a 3 x 4 row-major transform, a 24-bit custom index and 8-bit mask, a 24-bit hit-group offset and 8 flag bits, the bottom-level address. The generated `VkAccelerationStructureInstanceKHR` has bit-fields, which the bindings don't pack.
- `compaction_queries<A>` + `compact(...)`: a structure built `fast_trace_compactable` copied into one of the size the GPU reports, often half.
- `shader_binding_table<A>::make(gpu, pipeline, table_layout)`: the group handles laid out at the GPU's alignments (one ray generation record, then the miss, hit and callable records); `trace(cmd, width, height, depth)` traces with its regions.
- The render graph has [ray tracing passes](render-graph.md): their barriers wait at the ray tracing stage.
- C unions are byte arrays in the bindings (`VkDeviceOrHostAddressKHR`, `VkAccelerationStructureGeometryDataKHR`); the helpers write their members, so programs need not.

## Rationale
- **Helpers instead of a wrapper API:** the generated module stays the real Vulkan, names and all, so tutorials, the specification and the validation layer's messages apply as they are. The helpers take over the parts where every program writes the same code; they hand out the raw handles, so nothing has to go through them.
- **A device handle in every object:** destruction order is the classic Vulkan crash. With the device kept alive by what was made from it, and destruction deferred until the GPU is done, dropping things is always safe; the cost is a reference count per object.
- **Our own allocator instead of binding VMA:** VMA's speed comes from a few rules (big blocks, TLSF, dedicated memory where it pays, the right memory type, mapped once, the budget), which fit in a page of Edax and can be tested without a GPU. The render graph uses the same TLSF.
- **Native handles for renderers in plugins:** a renderer that is a plugin gets the window from its host. The host's `std::windowing` objects live in the host's copy of std, so the plugin gets the window as plain data (the X display and window) and makes its own surface from it. Switching renderers then means unloading one and attaching the next to the same window.
- **Ray tracing helpers over the raw extension:** acceleration structures need sizes queried, scratch buffers aligned, unions filled, instances packed and a binding table laid out at three alignments; every ray tracer writes the same page for it. The helpers do that page, and the traces, shaders and hit groups stay the program's.
- **One queue:** one queue that draws, computes and presents keeps submission and destruction simple (one timeline). Async compute and transfer queues are planned with the render graph's queues.
