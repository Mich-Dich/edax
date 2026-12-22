# Node graphs: `std::graph`

Graphs of nodes as a program's own little language: a file format, expressions in settings, a library that says which nodes a kind of graph has, runners, and an editor for tools. A kind of graph (scripts, procedural meshes, materials, dialogues) only brings its nodes.

`import std;` is enough; the modules load when a file names `std::graph::`. The editor (`std::graph::editor`) loads only when it is named, and brings `std::ui`.

## Rules

### The file: `std::graph::document`
```
parameter speed { type = f32; value = 4; min = 0; max = 20; }
variable built { type = bool; value = false; }
node 1 on_start at (0, 0) {
}
node 2 say at (240, 0) called "greeting" {
    text = "hello";
}
step 1 -> 2;                // the white step line
link 3 -> 2.0;              // output 0 of 3 into input 0 of 2
link 3.1 -> 2.length;       // output 1 of 3 into the setting `length` of 2
comment 4 at (-20, -60) size (780, 200) color #00000080 holds (1, 2) "The start";
```
- **`read_document(text)`** gives the document or a `std::text::problem` with its line; **`write_document(doc)`** writes it again. A file written, read and written again is the same text.
- A document holds `nodes`, `links`, `steps`, `comments`, `parameters`, `variables` and `blocks` (settings only one kind of graph reads, such as `script { ... }`).
- The document knows nothing of what nodes do. Types are the texts they are written as (`f32`, `vec3<f32>`, `entity`).

### Settings and expressions: `std::graph::value`, `evaluate`
- A setting's text is a plain value (`1.5`, `(0, 1, 0)`, `"oak"`, `true`) or an expression: `$speed * 2`, `min($a, 3)`, `@detail`.
- **`evaluate(text, lookup)`** works it out; `lookup(name, detail)` gives the value of `$name` or `@name`. **`read_expression`** and **`evaluate_read`** read once and run often.
- A `value` is a number, a vector of numbers, a text, a list, a map or a handle.

### The nodes of a kind of graph: `std::graph::library`
- A `node_kind` has a name, title, category, inputs, outputs, settings (`setting_spec`: type, default, bounds, choices, files), and whether it stands on the step line (`step_in`, `step_outs`).
- **`settings_of<T>()`** makes the settings of a node from the fields of a struct, with what `@std::ui::range`, `step`, `unit`, `tooltip` and `hidden` say.
- **`check(doc, lib)`** lists what is wrong in a graph (`finding`): unknown kinds, a second node of a unique kind, settings a kind hasn't got, links and steps from or into pins that aren't there or don't fit.
- **`add_value_types(lib)`** adds the types every library has: bool, the numbers, string and "any".

### Running
- **By the step line** (`std::graph::flow`): `flow_state::start(doc, set)`, then the host runs nodes one at a time; `run_flow_node` runs the flow nodes (`add_flow_nodes`: the categories Flow, Values and Variables), the host its own through a `node_call` (inputs, outputs, settings).
- **A whole graph at once** (`std::graph::runtime`): `waves(count, edges)` gives the order as waves of independent nodes (or the node on a cycle), `mix` and `key_of_text` make the keys a `result_cache` knows results by, `budget` counts node runs against a limit, so a loop that never ends stops.

### The editor: `std::graph::editor`
```edax
std::graph::editor::look look = settings.get<std::graph::editor::look>();
changed = std::graph::editor::canvas_panel(mut panel, mut doc, lib, mut canvas, look, look_version, input) || changed;
changed = std::graph::editor::details_panel(mut side, mut doc, lib, mut canvas, extra, mut files, 1.0) || changed;
changed = std::graph::editor::members_panel(mut side, mut doc, lib, mut canvas, 1.0) || changed;
```
- The library decides everything the editor offers: the add menu, the colours of pins, which links fit, the control of each setting.
- `canvas` keeps the view, the selection, the undo steps (`remember`, `undo`) and the requests of the tool's keys (`copy_request`, `paste_request`, `undo_request`, ...).
- `look` is one settings page ("Graphs") for every graph editor of a tool: link shapes, grid, snapping, theme.
- A kind's editor adds notes, icons and menu entries per node through the canvas (`title_notes`, `body_notes`, `icons`, `menu_extras`).

## Rationale
- **One file format and one editor for every kind of graph.** A new kind of graph is a library of nodes and a runner, not a parser and an editor.
- **Settings are texts.** A plain value and an expression look the same to the file and the editor; the runner decides when to work them out.
- **The editor is a module of its own.** A program that only runs graphs doesn't load `std::ui`.
