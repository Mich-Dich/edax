# Program settings: `std::settings`

The settings of a whole program in one registry: every part of the program registers a struct of its settings, tools show and edit them, and one file keeps them.

`import std;` is enough; the module loads when a file names `std::settings`. It builds on [`std::config`](config.md) for the file and on `std::ui` for the editing.

## Rules

### Registering and reading
```edax
@std::settings::page{ .title = "Renderer", .window = "game" }
struct render_settings { @std::ui::unit{ .text = "m" } f32 draw_distance = 2000.0; bool shadows = true; }

mut std::settings::registry settings = std::settings::registry::make();
settings.load(path);                                            // the file the values are kept in
std::settings::add<render_settings>(mut settings);              // once, when the part starts
render_settings now = settings.get<render_settings>();          // any time
```
- **`@std::settings::page`** on the struct gives its `title` (default: the type's name as a label), a `note`, and the `window` it shows in: a name the program chooses when it has more than one settings window.
- **`get<T>()`** is the current value; the defaults until T is registered.
- **`version<T>()`** grows with every change (0: not registered). A part that caches something reads again when it grows.
- **`set<T>(value)`** sets the value and saves.

### The file
- One line per kept field: `<type>.<field> = <value>`. Kept are bools, numbers, enums without payloads, strings and `std::math::color` (`#RRGGBBAA`); other fields keep their defaults.
- Lines of types nobody registered (a part that isn't running), comments and the order of the file stay.
- A value registered after `load` takes its lines from the file.

### For settings windows
- **`entries()`** lists what is registered: title, note, window, and each kept field as a `field_about` (name, label, tooltip, group, how it is edited: toggle, slider, number, choice, text, colour; range; an enum's alternatives).
- **`draw(i, scope)`** draws entry `i` with `std::ui`'s `inspect_fields`; an edit is kept and saved at once.
- **`field_text(i, field)`** and **`set_field_text(i, field, text)`** read and set one field as the file writes it, for a tool that draws its own rows.

### What a machine can't do
```edax
settings.set_unavailable<render_settings>("ray_traced_shadows", "this GPU has no ray tracing");
```
- **`set_unavailable<T>(field, why)`** says that a kept field can't be used on this machine and why (`""`: it can again). `field_about.unavailable` carries the reason, and a settings window shows the field switched off with it.
- The kept value is not touched and nothing is written: the file may be shared with a machine that can, and that one's choice stays. `get<T>()` still returns the kept value, so the code that reads the setting leaves the feature off itself (it is the one that knows the hardware).
- `version<T>()` grows, so a window that caches its rows draws them again.

### Code that goes away
`forget_code(owns)` drops the entries whose functions live in code that is being unloaded (a plugin): `owns` gets a pointer into the entry's code and says whether it belongs to it.

## Rationale
- **Unavailable is not a value:** a setting that needs hardware is still the user's choice for the machines that have it. Writing `false` on the machine that doesn't would switch it off for all of them, so the registry keeps the reason next to the field instead of changing the value.
- **One registry, many owners:** a settings window should not know every part of the program, and a part should not know the window. The struct is the contract between them.
- **Values as archive bytes, text in the file:** the registry holds values of types it doesn't know. The file stays readable because each entry brings the functions that turn its value into lines and back.
