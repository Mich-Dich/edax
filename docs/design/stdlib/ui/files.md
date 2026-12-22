# Picking a file of a folder: `std::ui::files`

A field that picks a file out of a folder, for every tool with a folder of files to choose from: the assets of a project, the samples of a synth, the levels of a mod.

`import std;` is enough; the module loads when a file names `std::ui::files`.

## Rules
```edax
mut std::ui::files::folder_view view = std::ui::files::folder_view{ .root = project.join("content") };
std::darray<std::ui::files::choice> offered = std::ui::files::choices(mut view, "png jpg");
if (std::ui::files::pick(mut row, "Icon", mut icon_path, offered.as_span(), "None", mut view, "png jpg").changed) { ... }
```
- **`pick`** is a combo whose list opens with a search field on top. `none` is the empty choice listed first (`""`: there is none). A value that isn't offered (a missing file) is listed as it is.
- **`choices(view, extensions)`** are the folder's files with one of the extensions (split by spaces), relative to the root and sorted; **`list`** gives the paths alone. They are read again only when other extensions are asked for.
- **`choice`** has a `value` (what is stored) and a `label` (what is shown), so a program can offer things that aren't files next to them.
- **Drag and drop:** the tool's file browser sets `dragged` and `cursor` while a file is dragged, and `dropped` and `dropped_at` when it is let go. A field under the cursor shows a frame when the file fits its extensions, takes it when it is dropped and sets `taken`.
- **`fits(path, extensions)`** says whether a path ends with one of the extensions.
- `folder_view` is a `@std::ecs::resource`, so a tool can keep it in its world.

## Rationale
- **The view is kept by the tool.** The field needs the folder, the search text and the drag state every frame; one value holds them for every field.
- **Choices, not only files.** Built-in things ("engine:sky") are offered in the same list.
