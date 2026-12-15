# Docking: `std::ui::dock`

A dockspace arranges a program's windows in splits and tab stacks around a central area of documents. The user rearranges them by dragging tabs; the arrangement is data that can be saved, compared and changed by code. Draft 35 §12 describes the plan; the roadmap calls this milestone M5. The module is built on [`std::ui::immediate`](immediate.md).

## Rules

### Windows are named, not placed
- **`space.window(name)`** returns a scope for the window's widgets, wherever the layout puts it.
  - The scope is closed (`open()` is false) when the window's tab isn't the one shown, and when the window is closed.
  - A window the layout doesn't know yet joins the first tab stack (none: a new stack right of everything).
- **`space.document(name)`** is the same for documents, which live in the central area.
- **Names are the ids of docked windows**, not call sites. That is why a layout can be saved and restored.
- Each docked window is a panel with its own layer, so widgets in it are hovered only when it is in front. Its scrolling and widget state belong to its name.

### The dockspace
- **`f.dockspace(name, mut ws)`** fills the frame. **`f.dockspace_in(name, mut ws, rect)`** fills a part of it, for example under a toolbar.
  - Both return a `dock::space`, which borrows the frame and the workspace until its `}`.
- **Tab stacks.**
  - A press on a tab shows it.
  - A tab's × closes the window, and so does the middle mouse button anywhere on the tab (as in browsers). The × shows on the active tab and on hovered ones.
  - The stack that holds the last-pressed window has its tab underlined.
- **Splits** are resized by dragging the divider between their parts. A double-click returns the divider to the share the layout was made with.
- **The central area** holds documents and stays when it is empty.
- **Floating stacks** are windows of their own, in front of everything docked. Dragging the empty part of their bar moves them, and a press brings them to the front.
- **Layers:** the dockspace's tab bars and dividers are layer order 1 and docked panels are order 2. Ordinary windows start at 16 (`ctx.next_order`), so docked windows are always behind them.

### Dragging a tab
- **A drag starts once a pressed tab moves 6 px.** The tab then follows the cursor, and drop targets appear:
  - five on the stack under the cursor: centre (join the stack), left, right, top and bottom (split it in half);
  - one on a floating stack (join it);
  - four on the dockspace's edges (a column or row of a quarter, beside everything).
  - The dockspace is the front-most one under the cursor that the window's rule allows: over a nested dockspace that forbids the window, the targets are those of the dockspace around it (the host's stack and its edges).
- **The hovered target shows a preview** of where the window will go.
- **Dropping on a target** moves the window.
- **Dropping elsewhere** makes it a floating window at the cursor. A floating window that is alone in its stack just moves there.
- **Dropping outside the program's window** (once `ws.set_window_origin` told the workspace where the window is) makes it a stack outside: see *Stacks outside the window*.
- **Dropping a window on its own stack, where it is the only window, changes nothing.**
- The tab rectangles of the last frame are kept (`ws.tab_of(name)`), so scripted input and tests can drag them.

### Closing and reopening
- **`layout.close(name)`** remembers where the window was:
  - the windows on the other side of the split it was in (or the other windows of its stack, with its tab position);
  - the side;
  - its share of the split;
  - or its floating rectangle.
- **`layout.reopen(name)`** puts it back beside the smallest part of the layout that still holds those windows. It splits that part on the same side with the same share, so closing and reopening restores the layout exactly.
  - When none of those windows is left, the window joins the first stack.
- **`w.window_menu(mut ws, start)`** shows a button for every closed window and a "Reset layout" button.

### The layout is data
- **A `dock::layout`** holds:
  - nodes: `split_x`, `split_y`, `tabs`, `central`;
  - floating stacks;
  - the closed windows' places.
- **Build one in code:**
  - `dock::tabs(["A", "B"])`, `dock::central()`, `dock::central_with(["Scene"])`;
  - `dock::split_x(ratio, first, second)` and `dock::split_y`, where `ratio` is the first part's share.
- **Change it by code:**
  - `dock_next_to(name, anchor, side, share)`, `dock_at_edge`, `float_window`;
  - `activate`, `remove`, `close`, `reopen`, `add`, `add_document`.
- **Ask it:** `find`, `contains`, `is_closed`, `windows()`, `central_node()`.
- **`to_text()` writes readable text** (one node per line, indented, names quoted), and `layout::from_text(text)` reads it back; none means the text isn't a layout. `same(other)` compares two layouts; `clone()` copies one.

```
edax-dock 1
split_x 0.2 0.2
  tabs 0 1 "Outliner"
  split_x 0.75 0.75
    split_y 0.7 0.7
      central 0 1 "Scene"
      tabs 0 2 "Console" "Frame time"
    tabs 0 2 "Inspector" "Theme"
end
```

### Workspaces
- **`dock::workspace::make(layout)`** keeps the layout in use (`current()`; `edit()` to change it), named layouts and what the dockspace remembers between frames.
- **Named layouts:**
  - `ws.save_as("Animation")` keeps the layout in use under a name.
  - `ws.switch_to("Layout")` keeps the current one under its name first, then switches.
  - `ws.reset(layout)` replaces the layout in use, for example from a "Reset layout" button.
- **Saving and loading:** the workspace is text, and std::filesystem puts it where the program wants (a file, a user folder, a mount of the editor's own table):
  - `ws.to_text()` gives the layout in use and the named layouts.
  - `dock::workspace::from_text(text)` reads them; none means the text is not a workspace.
  - `ws.changed()` says whether anything changed since it was made, read or last marked saved; `ws.mark_saved()` resets it after the program wrote it.
- **Hot reload:** a workspace kept in a plugin's state marked `@std::hot_reload_state` keeps its layout over a reload.

### Dockspaces inside windows
An editor window can hold a dockspace of its own, the way an asset editor has its own tool panels. Its windows are docked there, and they can be kept from leaving it.

```edax
mut dock::workspace ws = dock::workspace::make(dock::split_x(0.25, dock::tabs(["Content"]), dock::tabs(["Viewport", "Mesh editor"])));
ws.nest("mesh", "Mesh editor", dock::split_x(0.6, dock::tabs(["Mesh view"]), dock::tabs(["Mesh details"])));
ws.restrict("Mesh view", "mesh");          // docks only in the mesh editor (it can still float)
ws.restrict("Mesh details", "mesh");
// every frame, as before: one dockspace call, then every window by name
mut dock::space space = f.dockspace_in("main", mut ws, area);
{ mut im::scope w = space.window("Mesh view"); if (w.open()) { ... } }
```

- **Nesting:** `ws.nest(name, host, start)` declares a dockspace inside the window `host`. The dockspace call that shows `host` lays the nested dockspace out over the host's content, above it. A nested dockspace may hold others.
  - `start` is the first layout. A workspace read with `from_text` keeps the nested layout it had.
  - `ws.edit_nested(name)` gives the nested layout to change: a program adds a window it gained since a layout was saved where it belongs (`l.dock_next_to(window, anchor, side::left, 0.3)`), instead of starting the user's layout over.
  - `ws.remove_nested(name)` removes a nested dockspace (an asset editor closed) with what the workspace kept about it: this frame's stacks of it, a stack of it being moved or resized, the focus in it; the dockspaces nested after it move down one. It puts the main layout back in place first, so it is safe at any time; removing one from `ws.nested` by hand is not (the layout of the dockspace being laid out is swapped with the main one).
  - The nested dockspace is shown only while its host is. Its floating stacks hide with it.
- **One call, every window:** `space.window(name)` finds the window in whichever dockspace it is, so the program doesn't need to know where the user put it. `ws.space_of(name)` names that dockspace.
- **Rules:** `ws.restrict(window, space)` lets the window dock only in that dockspace (by name: the main one's or a nested one's). `""` lifts the rule.
  - While such a window is dragged, other dockspaces offer no drop targets.
  - Released elsewhere, it floats in its own dockspace.
  - Seen for the first time, it is added to its dockspace.
  - Rules are not saved: a program states them at start.
- **Windows without a rule** may go into any dockspace, except one inside themselves: a host can't be dropped into the dockspace it holds.
- **Drop targets:** while a tab is dragged, the targets are those of the dockspace under the cursor (the innermost one, or the one of the front-most stack). They are its stacks' five and its own four edges.

### Maximizing, and windows that open floating
- **`ws.toggle_maximized(window)`** makes the window's stack fill its dockspace. The other stacks are hidden until it is called again.
  - A double-click on a docked tab does the same.
  - `ws.maximized_in(space)` names the window filling a dockspace. It is saved with the layout.
- **`ws.set_open_floating(true)`** makes windows seen for the first time, and reopened ones, float in the middle of their dockspace instead of being docked. The default is false. It is not saved.
- **`ws.focused_window()`** is the window shown in the stack last pressed in: for a "maximize the focused window" key.
- **Closing and reopening across dockspaces:** `ws.close`, `ws.reopen` and `ws.closed_windows()` work in every dockspace. Named layouts (`save_as`, `switch_to`) keep the main dockspace only.

### Floating stacks: moving and resizing
- **The bar's empty part moves a floating stack.** Let go with the cursor outside the program's window, it goes outside (below).
- **Its edges and corners resize it**, 5 px into and out of it: thin layers above its content, so they are found before what is under them. A stack is at least 180 × 120. The edge lights up in the primary colour while the mouse is on it.
- Every floating stack is brought to the front by a press on it, its edges included.

### Stacks outside the window
A stack can leave the program's window and live in a window of its own on the desktop; the program makes that window, the workspace keeps the stack.
- **`ws.set_window_origin(origin)`**, every frame: where the dockspaces' window is on the desktop. Without it, stacks never leave.
- **A floating stack moved, or a tab dropped, with the cursor outside the window** becomes an *outside* stack (`floating_stack.outside`): `bounds` is then on the desktop. It stays in the layout of its dockspace, so its windows keep their rules, and it is saved as an `outside x y w h ...` line (an older edaxc can't read such a layout and starts from the program's own).
- **`ws.outside()`** lists them: a key, the desktop bounds, the windows, the one shown and the dockspace. Keys name stacks while the program runs; they are given on demand and not saved.
- **`frame.outside_dockspace(mut ws, key, window_at)`**, in the frame of the stack's own window (its own `immediate::context`), lays the stack out over the whole frame: its tab bar, a button at the bar's right end that docks it back, and its windows' content. `window_at` is where that window is on the desktop, taken from the cursor (`std::windowing::input_state`: `desktop_cursor() - cursor()`), which is exact even while the window is moved. `space.window(name)` then gives a scope for the stack's windows only; the others are closed there. Call it after the main window's frame. Tabs only switch in an outside stack.
- **The bar moves the stack** (its empty part, or a tab when the stack holds that one alone), so the window needs no title bar of its own. **A tab of a stack of several is torn off** once the cursor moves with the button down: it becomes an outside stack of its own that moves, driven by the window it was torn from (the new stack's window gets no input before the button is let go), and docks, floats or stays outside like any moving stack; a click without moving still switches tabs. While it moves, the main window shows the drop targets under the cursor (and the outside window draws them too, where it covers them):
  - let go on a target and the stack's shown window docks there (the others join it);
  - let go with the stack wholly inside the main window and off the targets, and it is a floating stack again, where it is; an outline in the primary colour shows that while moving;
  - anywhere else, it stays outside, where it was let go.
- **Its edges and corners resize it**, like a floating stack's.
- **`ws.outside_driven(key)`**: whether the workspace moves or resizes that stack right now. The program then sets its window's place and size from `ws.outside()`, and otherwise reports them with **`ws.set_outside_bounds(key, rect)`** (the window moved by the system). **`ws.dock_back(key)`** puts the windows back into their dockspace (docked, or floating when windows open floating); **`ws.close_outside(key)`** closes them. Reopened, they come back floating inside the window.

### Splits inside a window
- **`w.split_x(name, ratio, height)` and `split_y`** give two panes with a divider the mouse drags; a double-click resets it. They use the same divider painter as the dockspace.
- `s.first()` and `s.second()` return the panes' scopes, one after the other (each borrows the split until its `}`). `s.ratio()` is the first pane's share.

### Look
- The parts come from the skin (`ui::skin`) and can be replaced like every other painter:
  - `dock_tab` (`ui::dock_tab_part`)
  - `dock_bar` (the strip behind the tabs)
  - `dock_stack` (`ui::dock_stack_part`: a stack's background behind its tab bar and content; cards in the studio skin)
  - `divider` (`ui::divider_part`)
  - `drop_target` (`ui::drop_target_part`, with the preview of the result)

- **Tab titles:** `ws.set_title(name, title)` shows `title` on a window's tab (and on the dragged tab) in place of its name, which stays the window's key; `ws.title_of(name)` reads it. Titles aren't saved with the layout. Useful when several documents open the same panels: the names stay unique, the tabs read "Graph" or "View".
- **Tab icons:** `ws.set_icon(name, icon)` shows an icon before a window's title; `ws.icon_of(name)` reads it. Icons aren't saved with the layout.
- **Room before the tabs:** `ws.set_tab_inset(left)` keeps `left` pixels free at the start of the tab bars that begin at the main dockspace's top-left corner, for something the program draws over that corner (a logo that spans its title bar and the tab row). It isn't saved. Tabs in that bar get `dock_tab_part.inset = true`, so a painter can draw them differently (the editor leaves out their outline).
- **Sizes from the theme:** the tab bar is `controls.window.tab_height` high and the parts of a split are `controls.window.dock_gap` apart.

### Own windows and panes: what docking uses
`std::ui::immediate` gained two calls for this:

| Call | Does |
|---|---|
| `f.panel(id, rect, order)` | A window without a title bar: its own layer at `order`, the surface colour behind it, its content clipped and scrolled |
| `s.region(id, rect, space)` | A part of a window at `rect`, not placed in the flow, clipped and scrolled, with `space` around its content |

## Example
```edax
namespace dock = std::ui::dock;

dock::layout default_layout() {
    return dock::split_x(0.2, dock::tabs(["Outliner"]),
           dock::split_x(0.72, dock::split_y(0.64, dock::central_with(["Scene"]), dock::tabs(["Console", "Frame time"])),
                               dock::tabs(["Designer", "Player", "Windows"])));
}

std::filesystem::path layout_file = std::filesystem::path::from("editor.layout");
mut dock::workspace ws = dock::workspace::make(default_layout());
match (std::filesystem::read_text(layout_file)) {
    std::ok(text) => {
        match (dock::workspace::from_text(text.as_str())) {
            std::some(saved) => { ws = move saved; },
            std::none => {},
        }
    },
    std::error(_) => {},
}
dock::layout start = default_layout();
while (running) {
    {
        mut im::frame f = ctx.begin_frame(input, size);
        {
            mut dock::space space = f.dockspace("editor", mut ws);
            {
                mut im::scope scene = space.document("Scene");
                if (scene.open()) {
                    draw_scene(mut scene, car);
                }
            }
            {
                mut im::scope w = space.window("Designer");
                if (w.open()) {
                    _ = w.inspect("vehicle", mut car, designer_form);
                }
            }
            {
                mut im::scope w = space.window("Windows");
                if (w.open()) {
                    w.window_menu(mut ws, start);
                }
            }
        }
        f.finish();
    }
    if (ws.changed() && std::filesystem::write_text(layout_file, ws.to_text().as_str()).is_ok()) {
        ws.mark_saved();
    }
}
```
`example/editor` is the docked editor of the mockup. `--screenshot out.png` writes one frame, and `--screenshot out.png --drag` writes one while a tab is dragged over the scene's left target.

## Planned (not implemented yet)
- A menu bar (M7). For now, `window_menu` lives in a docked window.
- Shift to drop floating (today a drop on no target floats the window).
- Tab overflow menus, pinned tabs, closing with the middle button, and reordering tabs within a stack.
- Compile-time layouts (`compile_time dock::layout`). They need compile-time values as static data; layouts are built at run time, which costs a few small allocations once.
- Rules with several allowed dockspaces, or "anywhere but".

## Rationale
- **Names as ids.** A saved layout has to find its windows again in the next run, and call sites change with every edit of the code. A name is what the user sees on the tab anyway. This decides open question 1 for docked windows; other widgets keep call-site ids.
- **A layout is a tree in an array.** Nodes refer to their children by index, so a layout is plain data. It can be copied, compared, written as text and changed by code without pointers or ownership puzzles. Removed nodes are cleared and simply never reached again.
- **Remembering a closed window's place by its neighbours.** Node indices change when the tree changes, but the windows beside a closed one usually stay. The smallest part that still holds them is where it belongs.
- **Docked windows are panels, not windows with chrome.** The dockspace draws the tab bars, and each window's content is a clipped, scrolled panel with its own layer. Hovering and stacking then work as they do for ordinary windows.
