# Retained widgets (`std::ui::retained`)

`std::ui::immediate` asks what is on screen every frame: right for tools. A game's menus, HUD and loading screens are better **kept**: built once, changed when something happens, animated by themselves, edited in a designer. `std::ui::retained` is that. It draws into the same `std::ui::draw_list` and uses the same theme, fonts and input as the rest of `std::ui`, and knows nothing of any engine.

```edax
namespace ui = std::ui;
namespace kept = std::ui::retained;

mut kept::tree menu = kept::tree::parse(file_text)?;                 // or menu.add(parent, kept::widget{ ... })
kept::design look = kept::design::standard(ui::theme::dark());       // or kept::design::parse(file_text)?
menu.set_image("logo", texture);

// every frame
menu.set_text("player", "Mich");                                     // shown where a text says {player}
menu.update(in, area, mut fonts, look);                              // layout, pointer, keyboard, animations
for (kept::event& happened : menu.take_events()) { ... }            // clicked, hovered, animation_finished
menu.draw(mut list, mut fonts, look);
```

## Rules

### One kind of box
- **Every widget is a box** with a look (fill, border, shadow, glow), a text, an image and children it lays out. A button with an icon and a label is one widget; a card with a title is one widget.
- **Kinds differ in behaviour only:** `panel` (nothing more), `button` (pointer and keyboard), `progress` (a bar filled by a share; below 0 it runs), `spinner`.
- There are no containers for padding, centring, sizes or overlays: those are fields of every widget, so trees stay shallow.

### Where a widget goes
- Its parent gives it a **slot**: the parent's content box (or the part `anchor` names) in a `free` parent, a cell in a `row`, `column` or `grid`.
- `width` and `height` (`240px`, `fit`, `fill`, `fill 2`, `50%`), `align_x` and `align_y` place it in the slot; `offset` moves it; `margin` keeps room around it.
- A widget's own text and image come first in a row or column, and lie under its children otherwise.
- `update` takes the area the tree is laid out in: the whole window, or a view in a tool.

### How it looks
- A **design** is a `std::ui::theme` (palette, text sizes, radii, shadows) and **looks** by name. A look has a box for each state (`normal`, `hovered`, `pressed`, `focused`, `disabled`), the seconds a change of state takes, and what widgets that wear it start from (text role, padding, gap, least size).
- Widgets name a look and colours by their **role** in the palette (`fill = primary 0.5;`), so one design restyles every tree. A widget's own inks go on top of its look.
- `design::standard(theme)` has `screen`, `panel`, `card`, `button`, `button.primary`, `button.quiet`, `progress`, `tag`.

### What it shows
- **Values:** `tree.set_text(name, text)` and `set_number`. A text shows one as `{name}`; a progress bar fills by one (`value = "share";`); a widget is shown by one (`visible_when = "error";`).
- **Images** are textures of whoever draws: `tree.set_image(name, texture)`; `tree.images_wanted()` lists the names.
- **Animations** move a widget's opacity, offset, scale or glow: `animate = appear opacity from 0 to 1 over 0.4 out_cubic;`, once, in a `loop` or `back_and_forth`, by themselves when the widget is shown or `on_call` (`tree.play`).

### What happened
- A tree never calls into the program. **Events** wait until `take_events()`: `hovered`, `unhovered`, `pressed`, `released`, `clicked`, `focused`, `unfocused`, `shown`, `hidden`, `animation_finished`.
- Each carries the widget's name and its `action`, a word the program chooses (`action = "start_game";`), so code reacts to actions and not to places in the tree.
- Tab and shift+tab move the keyboard between buttons, enter and space click. `tree.has_pointer()` says whether a click belongs to the tree.

### Files
Text blocks (`std::text::read_blocks`), the order is the drawing order, a parent before its children:

```
widget screen {
    look = "screen";
    width = fill;
    height = fill;
    flow = column;
    padding = 20;
}
widget play {
    in = screen;
    kind = button;
    look = "button.primary";
    text = "Play";
    action = "start_game";
}
```

```
palette {
    mode = dark;
    accent = #FF8A3D;          // the whole palette from one colour
    background = #101216;      // then any role by itself
}
theme {
    radius = 6;
}
look "button.danger" {
    fill = danger;
    text = on_primary;
    hovered_fill = danger 0.8;
    pressed_scale = 0.95;
    transition = 0.2;
}
```

`tree.write()` and `design.write()` give the files back; a tree writes only what differs from a widget's defaults, whole numbers without a fraction (`gap = 14;`) and names without quotes where they are one word. A wrong file is a `std::text::problem` with its line. Comments are not kept.

### A widget file in a widget
- A widget can name a file: `file = "ui/health_bar.gwidget";`. That file's widgets become its children: a piece made once and used in many screens.
- **A tree reads no files.** `tree.unplaced()` lists the widgets whose file is not what they are filled with (named and never filled, named anew, or no longer named); the program reads the file as a tree of its own and calls `tree.place(widget, part)`. What an earlier `place()` put there goes first, so an empty tree empties the widget.
- The copies are named `<widget's name>/<their name>`, are laid out, drawn and found like any widget, and belong to their file: `tree.is_placed(id)` is true for them and `write()` leaves them out.
- `tree.forget_placed()` lists every widget with a file as unplaced again: for when the files changed.

### For tools
What a designer needs and a game does not:

| | |
|---|---|
| `tree.widget_at(point)` | The topmost shown widget under a point (any kind, not only buttons): what a click picks |
| `tree.pose(id, hover, press, focus)`, `unpose(id)` | Holds a widget in a state whatever the pointer does: a look's states side by side |
| `tree.rename(id, name)` | Another name; false when it is another widget's. Names are not changed through `change()` |
| `tree.design_changed()` | The design given to `update()` was edited: lay out again |
| `design.set_text_scale(scale)`, `design.text_scale` | Every text size times `scale`; written to the file as `text_scale` |
| `draw_list::add_scaled(other, scale, offset)` (`std::ui`) | A list drawn smaller or larger inside the clip of another: a screen laid out at 1920 x 1080 shown in a panel |

## Not in yet
Text input, slider, toggle, scroll areas and lists; focus that moves by direction (gamepads); values of its own for a placed file; rotation; a blur of what is behind a box.

The module is loaded when a program names `std::ui::retained`. Test: `tests/action/run/std_ui_retained.ed`.
