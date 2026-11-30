# Ready-made Renderers: `std::render`

A renderer is a window and the code that draws into it. Writing one means a window system, a graphics API, shaders, buffers and a frame loop; a launcher, a tool or a small game shouldn't have to. `std::render` collects renderers that are ready to use, each a module of its own.

## Rules

### The family
| Module | Draws | API |
|---|---|---|
| `std::render::minimal` | std::ui's draw lists: UIs, launchers, tools | OpenGL 3.3 core |

More renderers join as modules next to it (a 2D sprite renderer, a forward 3D renderer). Each has the same shape, so a program changes renderer by changing a module name:

- a class `renderer` with `static open(mut sys, std::render::window_options)` returning `std::result<renderer, std::render::error>`;
- `window()`: the window it draws into, for events, input, size, closing and the title bar's actions (`begin_move`, `maximize`);
- `upload(picture)` and `release(texture)` for pictures;
- `draw(...)`: one whole frame (clear, draw, present), with what that renderer draws as arguments; `draw_and_capture(...)` also returns the frame's pixels.
- a class `painter`: the same drawing without owning a window, for programs whose windows are made elsewhere (an engine's window system). `painter::make(mut win)` makes the GL objects in that window's context; `draw` and `draw_and_capture` take the window as their first argument. `renderer` is a window plus a painter.

The module `std::render` holds what they share:

| Item | Holds |
|---|---|
| `window_options` | `title`, `width`, `height`, `resizable`, `decorated` (false: the program draws its own title bar), `samples` (multisampling), `vsync` |
| `error` | `no_window(text)`: the window system's message; `no_graphics(text)`: the driver's |

A renderer is made of the parts a program can also use directly (`std::windowing`, `std::graphics::opengl`, `std::ui::opengl`): a program that outgrows one writes its own from the same parts.

### `std::render::minimal`
- `open` makes the window (OpenGL 3.3 core, `minimal::api`) and the GL objects of `std::ui::opengl` in its context, and sets the swap interval from `vsync`.
- `draw(list, fonts, background)` clears to `background`, draws the list with the glyphs of `fonts` (an `im::context`'s `draw_data()` and `fonts()`) and presents.
- `upload(picture)` makes a texture for `draw_list.image()`; textures have linear filtering and no mipmaps, so a picture drawn much smaller than its file is better made smaller first (`picture.resized(w, h)`).

## Example
```edax
namespace im = std::ui::immediate;

mut std::windowing::system sys = std::windowing::system::start()?;
mut std::render::minimal::renderer r = std::render::minimal::renderer::open(mut sys,
    std::render::window_options{ .title = "Gluttony launcher", .width = 1280, .height = 800, .decorated = false })?;
std::ui::texture logo = r.upload(std::image::decode_png(std::embed("logo.png"))?.resized(36, 36));
mut im::context ctx = im::context::create(std::ui::theme::dark());
mut std::darray<std::windowing::event> events = default;
while (!r.window().should_close()) {
    sys.poll();
    r.window().drain_events(mut events);
    std::ui::input in = std::ui::input_of(r.window().input(), events.as_span(), 0.0);
    {
        mut im::frame f = ctx.begin_frame(move in, std::ui::window_size(r.window().size()));
        ...
        f.finish();
    }
    r.draw(ctx.draw_data(), ctx.fonts(), ctx.theme().colors.background);
}
```

## Rationale
- **A family, not a class hierarchy:** renderers differ in what they draw (a UI list, sprites, a scene), so their `draw` differs; what they share is how they start and the window. Modules with the same shape keep each one simple and make the next one a new module, not a change to the old ones.
- **The window belongs to the renderer:** the window's context is the renderer's; handing out `window()` keeps events and input with the program while the renderer owns what the GL objects depend on.
