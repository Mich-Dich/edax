# Styled: `std::ui::styled`

A ready look for immediate-mode UIs, the one the Gluttony launcher uses: technical rather than soft. Labels are capitals in the mono face, corners are cut at 45 degrees, areas are separated by hairlines, what is active glows, and empty space shows a dot grid. Programs that should look alike (a launcher and the engine's editor) share it, and so does whatever reads the same style file.

## Rules

### One value, set once
The whole look is one value, `std::ui::styled::settings`:

| Field | Type | Default | Holds |
|---|---|---|---|
| `accent` | `std::ui::color` | `#19E01F` | What is chosen, active or primary |
| `mode` | `shade` | `dark` | `dark`, `oled` (black surfaces) or `light` |
| `corners` | `std::ui::corner_style` | `cut` | `cut`, `square` or `rounded` |
| `density` | `f32` | 1.0 | 0.8 compact, 1 normal, 1.2 comfortable |
| `glow` | `f32` | 0.35 | 0 none, 0.35 subtle, 0.7 full |
| `backdrop` | `std::ui::backdrop_style` | `dots` | `none`, `dots` or `grid` |
| `colors` | `color_set` | the shade's | `base`, `chrome`, `panel`, `sunken`, `line`, `line_strong`, `text`, `muted`, `faint`, `warn`, `danger` |

- `settings.theme()` turns it into a `std::ui::theme`: the colours go to their roles (`base` → `background`, `chrome` → `chrome`, `panel` → `surface`, `line_strong` → `border`, ...), the accent to `primary`, and `corners`, `glow` and `backdrop` to the theme's `shape` tokens.
- `styled::apply(mut ctx, look)` makes it the context's look: the theme **fades** to it (`ctx.set_theme`) and the skin is set. `apply_now` does the same at once, for the start. Changing the look at run time is changing the value and calling `apply` again.
- `look.with_shade(m)` is the same look in another shade with that shade's colours (`color_set::defaults(m)`).
- `settings.caret` (`caret_style`) is how text cursors show: `blink`, `fade` or `steady`; saved as `caret = blink|fade|steady`.
- `look.to_text()` writes it as `key = value` lines, `settings::parse(text)` reads them back; a missing or wrong value keeps its default, missing colours are the shade's. A program keeps it in a file of its own choosing and several programs can read the same file.
  ```
  accent = #19E01F
  brightness = dark
  corners = cut
  density = 1.00
  glow = 0.35
  backdrop = dots
  color.base = #0E1112
  ...
  ```

### Everything else reads the theme
The functions take no style argument: widgets read `scope.theme()`, shapes read `painter.tokens`, and the skin's painters read the theme they are given. So one `apply` changes all of them, and while the theme fades they fade with it. `styled::tokens::of(theme)` gives the theme's colours by the short names (`t.accent`, `t.panel`, `t.faint`) for drawing by hand.

| Kind | Functions |
|---|---|
| Text styles | `caps(color)` (letter-spaced mono capitals: write the text with `std::ui::upper`), `mono(size, color)`, `display(size, color)` (the semibold face), `body(size, color)` |
| Shapes (on a `painter`) | `box(r, fill, cut)` and `outline(r, color, cut, width)` in the theme's corners; `glow(r, color, strength)` (scaled by the theme's glow); `backdrop(r)`; `tag(at, text, tone)` and `tag_width`; `dot(center, color)`; `segments(at, count, lit, width, height)` |
| Widgets (in a `scope`) | `button(icon, label, variant, width)` and `button_at(r, ...)` (`primary`/`success` filled, `danger` red, the rest outlined); `page_header(marker, title, note)`; `section(number, title)`; `text_field(label, content, hint)`; `options(labels, chosen)` (a segmented row); `toggle(label, on)`; `line`, `text`, `gap` |
| The skin | `make_skin()`: std's fields, popups, list items, toggles, scroll bars, cards and tooltips in the look |
| Files | `hex_text(color)`, `parse_hex(text)`, `name_of(...)`, `shade_at(index)`/`index_of(shade)` for a row of options dark, OLED, light |

### Fonts
The look uses the theme's three faces: `regular` for body text, `semibold` for titles and `mono` for labels and data. The library doesn't ship them: the launcher loads Inter, Chakra Petch and JetBrains Mono (`std::ui::fonts::from_faces`); any regular, display and monospaced face works.

## Example
```edax
namespace ui = std::ui;
namespace im = std::ui::immediate;
namespace styled = std::ui::styled;

mut styled::settings look = match (std::filesystem::read_text(style_file)) {
    std::ok(text) => styled::settings::parse(text.as_str()),
    std::error(_) => styled::settings{},
};
mut im::context ctx = im::context::create(look.theme());
styled::apply_now(mut ctx, look);
...
{
    mut im::scope page = frame.window("Settings");
    styled::page_header(mut page, "// 06 · settings", "Appearance", "");
    styled::section(mut page, "01", "look");
    mut usize shade = styled::index_of(look.mode);
    if (styled::options(mut page, ["dark", "oled", "light"], mut shade)) {
        look = look.with_shade(styled::shade_at(shade));
        styled::apply(mut ctx, look);                           // fades
        _ = std::filesystem::write_text(style_file, look.to_text().as_str());
    }
    if (styled::button(mut page, ui::icon::play, "Launch", ui::variant::primary, 0.0)) { ... }
}
```

## Rationale
- **A look on top of the theme, not beside it:** the corners, the glow and the backdrop are tokens of `std::ui::theme` (`shape`), so the theme stays the one place a look lives: `set_theme` fades it, `theme::mix` mixes it, std's own widgets and the styled ones agree.
- **No style parameter:** passing the look to every call is what made it hard to change; reading it from the theme makes "change the setting" the only step.
- **A file format in the library:** two programs that should look alike need to read the same settings; `to_text`/`parse` make that a value both understand, wherever they keep it.
