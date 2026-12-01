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
- **The window belongs to the screen:** the window's context is the screen's; handing out `window()` keeps events and input with the program, while the screen owns what the GL objects depend on. Programs that own their windows use a presenter.
