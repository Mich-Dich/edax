# UIs on the screen: `std::ui::display`

`std::ui` turns widgets into a draw list, plain data. `std::ui::display` shows draw lists in a window, through OpenGL 3.3: for programs whose window is mostly UI, like a launcher, a tool or an editor without a scene view. It draws draw lists and nothing else, so it is not a renderer for a program's own content: what a mesh is, how it is uploaded and which shaders draw it differs from engine to engine, so engines and games write their renderer from [`std::graphics`](../graphics/graphics.md), the [Vulkan helpers](../graphics/vulkan.md) and the [render graph](../graphics/render-graph.md), and can still show `std::ui` in their window with a `presenter`.

The module is loaded when a program names `std::ui::display` (or `ui::display::` after `namespace ui = std::ui;`), and brings `std::windowing`, `std::graphics::opengl` and [`std::ui::opengl`](core.md).

## Rules

### `screen`: a window that shows draw lists
- `screen::open(mut sys, window_options)` opens the window (OpenGL 3.3 core, `display::api`), makes the GL objects of `std::ui::opengl` in its context, and sets the swap interval from `vsync`. The error is `error::no_window(text)` (the window system's message) or `error::no_graphics(text)` (the driver's).
- `window()`: the window, for events, input, size, closing and the title bar's actions (`begin_move`, `maximize`).
- `draw(list, fonts, background)` clears to `background`, draws the list with the glyphs of `fonts` (an `im::context`'s `draw_data()` and `fonts()`) and presents. `draw_and_capture(...)` also returns the frame's pixels, top row first (screenshots, tests).
- `upload(picture)` makes a texture for `draw_list.image()`, `release(texture)` frees it. Textures have linear filtering and no mipmaps, so a picture drawn much smaller than its file is better made smaller first (`picture.resized(w, h)`).

| `window_options` field | Default | |
|---|---|---|
| `title` | `"Edax"` | |
| `width`, `height` | 1280 x 720 | in screen units |
| `resizable` | `true` | |
| `decorated` | `true` | false: the program draws its own title bar |
| `samples` | 0 | multisampling: 0, 2, 4 or 8 |
| `vsync` | `true` | wait for the screen's refresh when presenting |

### `presenter`: the same, in a window made elsewhere
- `presenter::make(mut win)` makes the GL objects in the context of a `gl_window` someone else owns (an engine's window system). The context must be of `display::api` or newer, core profile, and the window must outlive the presenter.
- `upload`, `release`, `draw(mut win, ...)` and `draw_and_capture(mut win, ...)` work like a screen's, with the window as the first argument. A `screen` is a window plus a presenter.

## Vulkan: `std::ui::vulkan`

The same draw lists, drawn with Vulkan 1.3: for programs whose renderer is Vulkan, so a UI and the scene can share a device and a frame, and a scene image can be shown in the UI as it is (no copy through OpenGL). The vertex format and the shader are the OpenGL renderer's (`library/std/ui/shader.vk.vert` and `shader.vk.frag`, built into edaxc as SPIR-V, so nothing compiles shaders at run time); the pixels match the OpenGL renderer's. Loaded when a program names `std::ui::vulkan` (or `ui::vulkan::` after `namespace ui = std::ui;`); it brings `std::windowing` and the [Vulkan helpers](../graphics/vulkan.md).

### `renderer<A>`: draw lists in the program's own frame
- `renderer<A>::make(gpu, frames_in_flight)` makes the shaders, the descriptor set layout, a linear clamped sampler and a white texture on a `std::graphics::vulkan::device<A>`.
- `draw(commands, target, list, fonts)` records the list into a command buffer **inside** rendering the program began (dynamic rendering), over what the attachment holds. `target` says the colour attachment's `format` (one pipeline is made per format, the first time it is drawn to), its size in pixels, the `window` size the list was laid out for (HiDPI: 0 x 0 means the pixels), and the frame-in-flight `slot` (each slot has its own vertex and index buffers in host-visible memory, so a slot is drawn again only after its last frame finished, which `frames` and `swapchain` wait for).
- The font atlas is uploaded when its `version()` changed, as a new image through an `uploader` (a submission of its own, ahead of the frame's): frames in flight keep sampling the old one, which is retired through the device.
- `upload(picture)` makes an image texture (the error says why it couldn't); `add_view(view, width, height)` shows an image view of the program, such as a scene rendered offscreen, which must be in `SHADER_READ_ONLY_OPTIMAL` whenever a frame that draws it runs; `release(texture)` frees either. An entry's descriptor set is used again only once the device's timeline shows the frames that may have drawn it have finished. A released or unknown texture draws white.
- One descriptor set per texture (`COMBINED_IMAGE_SAMPLER`, set 0, binding 0), 16 bytes of push constants (the layout size), scissor per command, premultiplied blending; no descriptor indexing needed.

### `presenter<A>`: a window that shows only UI
- `unsafe presenter<A>::make_for_surface(presenter_options, native)` makes a device that presents to a window someone else made (`window.native()`, or an engine's window system), its swapchain and a renderer. The presenter owns the surface, so any window works, also one made for OpenGL as long as nothing else presents to it; the window must stay open until the presenter is gone.
- `unsafe presenter<A>::make_on_device(presenter_options, gpu, native)` makes a presenter for one more window on an existing device (a handle of another presenter's `device()`): its own surface and swapchain there. The windows then share images: one window's `add_view` can show what work for another made (an editor's scene in a window of its own).
- `draw(list, fonts, background, window, pixels)` clears to `background`, draws and presents; false while the window is minimized. `draw_and_capture(...)` also returns the frame's pixels, top row first, after waiting for the GPU (needs `presenter_options.capture`, which lets the swapchain's images be copied from).
- `upload`, `add_view`, `release` as the renderer's; `device()` for the program's own Vulkan work.

| `presenter_options` field | Default | |
|---|---|---|
| `application` | `"edax ui"` | the Vulkan application name |
| `vsync` | `true` | FIFO; false: MAILBOX or IMMEDIATE |
| `validation` | `false` | the validation layer, when it is installed |
| `capture` | `false` | `draw_and_capture` works |

## Example
```edax
namespace im = std::ui::immediate;

mut std::windowing::system sys = std::windowing::system::start()?;
mut std::ui::display::screen s = std::ui::display::screen::open(mut sys,
    std::ui::display::window_options{ .title = "Gluttony launcher", .width = 1280, .height = 800, .decorated = false })?;
std::ui::texture logo = s.upload(std::image::decode_png(std::embed("logo.png"))?.resized(36, 36));
mut im::context ctx = im::context::create(std::ui::theme::dark());
mut std::darray<std::windowing::event> events = default;
while (!s.window().should_close()) {
    sys.poll();
    s.window().drain_events(mut events);
    std::ui::input in = std::ui::input_of(s.window().input(), events.as_span(), 0.0);
    {
        mut im::frame f = ctx.begin_frame(move in, std::ui::window_size(s.window().size()));
        ...
        f.finish();
    }
    s.draw(ctx.draw_data(), ctx.fonts(), ctx.theme().colors.background);
}
```

## Rationale
- **Part of `std::ui`, not a family of renderers:** the standard library has no opinion on what a mesh is, how it gets to the GPU or which shaders draw it; those differ between engines, and a ready-made scene renderer would fit none of them. What it provides for renderers is generic: the graphics APIs, the Vulkan helpers, the render graph. Showing a UI is the one case where the content is the standard library's own (the draw list), so that is the one display it ships.
- **Vulkan next to OpenGL, not instead:** OpenGL 3.3 is the smallest way to put a UI on any desktop, and a launcher needs nothing more. A program that renders with Vulkan wants its UI in the same frames and its scene images inside the UI, which an OpenGL UI could only do by copying images between the APIs.
- **SPIR-V built in:** the Vulkan shaders are compiled when the sources change (the command is in their first lines) and embedded, so a program with a Vulkan UI doesn't need libshaderc.
- **The window belongs to the screen:** the window's context is the screen's; handing out `window()` keeps events and input with the program, while the screen owns what the GL objects depend on. Programs that own their windows use a presenter.
