# Std lesson 16: Serializers

A save function and a load function start as twins and drift apart: a field is added to one and forgotten in the other. `std::serialize` has only one function. You write what a file consists of once, and an object that knows its direction either saves or loads with the same calls. For a struct, reflection finds the fields, so there is nothing to forget at all.

**You will learn:** `std::serialize::yaml` and `std::serialize::binary`, `object`, `entry`, `section` and `list`, the annotations `skip` and `renamed`, and what happens to files that are old, edited by hand, or broken.

**You will build:** a boat's file, as text and as bytes (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py s16 --examples` checks them. Import the modules you use: `import std::serialize;` and `import std::serialize::yaml;`.

---

## 1. One function for both ways

```edax
void settings(mut std::serialize::yaml& file, mut view_settings& view, mut f32& volume) {
    file.object(mut view);                                     // a struct, by reflection, under its type's name
    file.section("sound", [mut &volume](mut std::serialize::yaml& inside) {
        inside.entry("volume", mut volume);                    // one value under its key
    });
}
```

| Make one | YAML | Binary |
|---|---|---|
| for a file | `yaml::save(file)`, `yaml::load(file)`, `yaml::open(file, way)` | the same on `binary` |
| in memory | `save_text()`, `load_text(text)` | `save_bytes()`, `load_bytes(bytes)` |

- Everything is passed `mut`, also when saving: it is the same call.
- **A saving serializer writes its file when it goes out of scope** (RAII). `close()` does it now and returns the first problem.
- `fields(mut value)` writes a struct's fields right here instead of under a name.
- `list(key, mut items, each)` is for a list whose items need calls of their own. A list of plain values or structs is one `entry`.
- `entry_unless(key, mut value, usual)` leaves a value out while it is the usual one. Give `usual` the field's own default, because that is what loading starts from.
- `saving()` is for the rare line that only one direction needs.

Example: [`yaml.ed`](examples/yaml.ed).

## 2. The saved fields of a struct

Every field, unless an annotation says otherwise:

| Annotation | Means |
|---|---|
| `@std::serialize::skip` | never in a file: counters, handles, caches |
| `@std::serialize::renamed{ .from = "gamma" }` | older files call it `gamma` |

They count for both formats. A type that has no meaning in a file, such as a raw pointer, is a compile error that names the field.

Example: [`err_types.ed`](examples/err_types.ed).

## 3. Loading is tolerant

Files outlive the program that wrote them, and people edit them. So a value is found **by its key**: the order doesn't matter, what a file doesn't have keeps its value, and what the program doesn't know is ignored. A value that can't be read keeps what it was and becomes a problem with its line:

```
line 3: view_settings.shadows: 'ultra' is no quality
```

`problems()` has all of them. A load never stops at the first one: a typo in one setting shouldn't reset the others. What a file *must* have is yours to say, with `file.problem(key, message)`.

Example: [`problems.ed`](examples/problems.ed).

## 4. Text or bytes

| | YAML | Binary |
|---|---|---|
| For | settings, descriptions, anything a person reads or a repository compares | large data: worlds, meshes, saved games |
| Keys | as text | as hashes |
| Types | checked when read | sizes checked only |

A function written as a template over the serializer, `template<type S> void boat_file(mut S& file, ...)`, serves both.

YAML here means the part of it people really write: maps, lists, one-line lists and maps, quotes, comments, texts over several lines. Anchors, aliases and tags are refused with their line, not guessed.

Example: [`binary.ed`](examples/binary.ed).

---

## In the engine

What people make in Gluttony's editor is text: input mappings, prefab graphs, recipes for procedural meshes. A `.gpmesh` names a generator, a seed and the generator's parameters. The parameters' names are known only to the generator, so [`core/src/procmesh/recipe.ed`](https://github.com/Mich-Dich/Gluttony/blob/main/core/src/procmesh/recipe.ed) asks the file for its `keys()`. Worlds, with their thousands of entities, are binary.

Example: [`engine_procedural_asset.ed`](examples/engine_procedural_asset.ed).

---

## C++ → Edax at a glance

| C++ | Edax |
|---|---|
| `NLOHMANN_DEFINE_TYPE_INTRUSIVE(...)` with every field listed | nothing: reflection |
| cereal's `template<class Archive> void serialize(Archive& ar)` | `template<type S> void boat_file(mut S& file, ...)` |
| yaml-cpp's `node["width"].as<int>()` (throws) | `file.entry("width", mut width)` (a problem with its line) |
| versions of a format, with `if (version > 3)` | keys, defaults, `renamed` |

---

## Your goal

`exercise.ed` saves a boat with its sails, reads it back from bytes, and reads a file that an older version wrote. Complete the annotations and `boat_file`, so that it prints:

```
boat:
  name: Ada
  hull: deep
  length: 11.5
sails:
  - name: main
    area: 32.0
    reefed: true
  - name: jib
    area: 14.5
from bytes: Ada, 11.5 m, 2 sails, speed 0
from the old file: Old Tom, round, 7.5 m, 0 sails
  line 2: boat.hull: 'square' is no hull_shape
```

<details>
<summary>Hint 1: the two annotations</summary>

`@std::serialize::renamed{ .from = "len" }` in front of `length`, `@std::serialize::skip` in front of `speed`.
</details>

<details>
<summary>Hint 2: the sails</summary>

`file.list("sails", mut sails, [](mut S& one, mut sail& s) { ... });` with an `entry` for the name and the area, and `one.entry_unless("reefed", mut s.reefed, false);`.
</details>

---

## Try this afterwards

1. Replace the `list` with `file.entry("sails", mut sails);`. What is different in the text?
2. Remove the `renamed` annotation and read the old file again.
3. Give `sail` a field `std::raw_ptr<u8> cloth = default;` and save the sails with `entry`.
4. Add a line `  colour: red` to the old file.

<details>
<summary>Answers</summary>

1. Every sail has all of its fields, so `reefed: false` is written for the jib. Reading gives the same boats.
2. The boat is 8 m long again, its default. `len` is a key nobody asks for, and that is no problem.
3. A compile error that names the field `cloth` of `sail` and what to do about it.
4. Nothing happens: a program ignores what it doesn't know, so an older program can read a newer file.
</details>

## Recap

- One function describes a file; the serializer knows the direction and writes when it goes out of scope.
- Structs by reflection, `skip` and `renamed` for the exceptions, calls where a file has its own shape.
- Loading never fails as a whole: values keep their defaults, problems have lines.

That was the standard library. The [engine track](../../engine/README.md) puts it to work: scripts, input, meshes and plugins for a real game engine.
