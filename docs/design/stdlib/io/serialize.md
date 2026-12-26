# Serializers: `std::serialize`

A serializer is an object with functions. The same calls save values into a file or load them from it; which way is said once, when the object is made. It writes its file when it is closed or goes out of scope. Two serializers have the same functions: `std::serialize::yaml` (text a person can read and edit) and `std::serialize::binary` (the bytes of [`std::archive`](archive.md)).

## Rules

### One function for both ways
```edax
import std;
import std::serialize;
import std::serialize::yaml;

struct window_settings {
    u32                         width = 1280;
    u32                         height = 720;
    bool                        vsync = true;
    @std::serialize::skip u64   frames_drawn = 0;       // never saved
}

void settings_file(std::filesystem::path& file, std::serialize::direction way, mut window_settings& window, mut f32& volume) {
    mut std::serialize::yaml settings = std::serialize::yaml::open(file, way);
    settings.object(mut window);                // the struct's fields, by reflection
    settings.entry("volume", mut volume);       // one value, by its key
}                                               // saving: the file is written here
```
```yaml
window_settings:
  width: 1600
  height: 900
  vsync: true
volume: 0.8
```
A value is found by its key, so a file may have its values in any order, and a value the file doesn't have keeps what it was: a program gives its values their defaults and loads over them.

### Making one
| | `std::serialize::yaml` | `std::serialize::binary` |
|---|---|---|
| Save into a file | `yaml::save(file)` | `binary::save(file)` |
| Load a file (read at once) | `yaml::load(file)` | `binary::load(file)` |
| Either, by a `std::serialize::direction` (`save`, `load`) | `yaml::open(file, way)` | `binary::open(file, way)` |
| Without a file | `yaml::save_text()`, `yaml::load_text(text)` | `binary::save_bytes()`, `binary::load_bytes(bytes)` |

### Its functions
| Function | What it does |
|---|---|
| `entry(key, mut value)` | One value under `key`. Any type the format knows (below): a number, a text, a list, a whole struct. |
| `entry_unless(key, mut value, usual)` | An `entry` that is left out of the file while the value is `usual`; loading without it keeps what the value was, as for an `entry`. |
| `object(mut value)` | A struct under its type's name without namespaces (`std::serialize::name_of<T>()`: `game::window_settings` is `window_settings`). Several structs, one call each. |
| `fields(mut value)` | A struct's fields as entries of their own at this place: a file that is one struct. |
| `section(name, inside)` | `inside(mut serializer&)` gets the same serializer; its calls stand under `name`. Loading a section the file doesn't have, `inside` still runs and finds nothing. |
| `list(key, mut items, each)` | A list with an item for each of a `std::darray`: `each(mut serializer&, mut item&)` saves or loads one item with its own calls. Loading, `items` becomes what the file has (each made with its defaults, then `each`). A list that needs no calls of its own is an `entry`. |
| `saving()` | Whether it saves: for the rare call that only one way needs. |
| `has(key)` | Loading: whether there is a value under `key` here. |
| `comment(mut text)` | The comment at this place: the one the file starts with, or the one above the section or list item that is open. Lines without their `#`. A binary file has none. |
| `keys()` | Loading YAML: the keys there are here, for files that hold more than the program knows by name. |
| `problem(key, message)` | Adds a problem of the program's own, with the line of `key`. |
| `problems()` | What went wrong so far, as `std::text::problem` (a line and a message; the line is the file's for YAML, 0 otherwise). |
| `text()` / `bytes()` | What was saved so far. |
| `close()` | Writes the file (saving) and returns the first problem. A serializer that goes out of scope without it is closed there. |

```edax
file.section("input", [mut &game](mut std::serialize::yaml& inside) {
    inside.list("keys", mut game.keys, [](mut std::serialize::yaml& one, mut key_binding& binding) {
        one.entry("action", mut binding.action);
        one.entry("key", mut binding.key);
    });
});
```

### What is saved of a struct
Every field, found by reflection. Two annotations change that, for both serializers and for `std::archive`:

| Annotation | Meaning |
|---|---|
| `@std::serialize::skip` | The field is not saved and keeps its value when loaded. |
| `@std::serialize::renamed{ .from = "old" }` | What was saved while the field was called `old` is read into it too. |

`@std::archive::skip` and `@std::archive::renamed` mean the same and stay valid. When two files need different fields of one struct, or a struct has no annotations to give, the fields are written with one `entry` each: the calls are the format.

### Problems never stop a load
Loading reads what it can. What can't be read (a file that isn't there, YAML that isn't valid, a word where a number is expected, bytes that end too early) leaves its value as it was and adds a problem. `close()` returns the first, `problems()` all.
```
line 7: window_settings.shadows: 'ultra' is no game::quality
```

### YAML: what a value becomes
| Type | Written as |
|---|---|
| `bool`, integers, floats | `true`, `12`, `0.5` (`.nan`, `.inf`, `-.inf`) |
| `std::string`, `char`, `std::filesystem::path` | a text; in double quotes when it would be read as something else (`"12"`, `"true"`, `""`, `"a: b"`), over lines of its own after a `|` when it has several |
| enums | the alternative's name; an alternative with a value is a map of one (`image: icons/rope.png`) |
| `std::option<T>` | `null`, or the value |
| `std::darray<T>`, `std::array<T, N>`, `std::span<T>` | a list: on one line while its items are plain values and it fits in 100 characters (`[ctrl, shift]`), else one `- item` per line |
| `std::hash_map<K, V>`, `std::tree_map<K, V>` | a map, sorted by its keys |
| `std::shared_ptr<T>`, `std::unique_ptr<T>` | the value they point to |
| structs | a map of their fields; on one line when it is up to four numbers (`position: {x: 40.0, y: 60.5}`) |
| `std::yaml::node` | itself |
| types implementing `std::yaml::convertible` | what their `to_yaml` returns |

Anything else (views, references, raw pointers, classes without `std::yaml::convertible`) is a compile error that names the field.

### YAML: what is read
Maps (`key: value`, nested by indentation), lists (`- item`, also of maps, also with their dashes under the key), lists and maps on one line (`[1, 2]`, `{x: 1, y: 2}`, which may go on over lines), plain values, texts in double quotes (`\n`, `\t`, `\r`, `\"`, `\\`, `\0`, `\xHH`, `\uHHHH`) and single quotes (`''` is a quote), texts over several lines (`|` keeps the lines, `>` joins them; `-` and `+` after it), `~` and `null`, comments (those above a key or an item are kept), a `---` at the start. One document a text.

Not read, each a problem with its line: anchors (`&`), aliases (`*`), tags (`!`), tabs as indentation, a key twice in one map.

### YAML without a serializer: `std::yaml`
| | |
|---|---|
| `std::yaml::node` | A node of the tree: `kind` (`nothing`, `scalar`, `list`, `map`), `text`, `quoted`, `keeps_quotes`, `flow` (on one line), `comment`, `keys`, `items`, `line`. `node::of_scalar`, `of_text`, `of_quoted` (always in quotes, for files that tell a text from a word by them), `of_list`, `of_map`; `find(key)`, `set(key, value)`, `add(item)`. |
| `std::yaml::parse(text)` | `std::result<std::yaml::node, std::text::problem>` |
| `std::yaml::write(node)` | The text, two spaces in per level; `parse` reads it back as the same tree. |
| `std::yaml::node_of(value)` | A value's node, by reflection. |
| `std::yaml::read(node, mut into, what, mut problems)` | A node into a value; `what` names it in problems. |
| `std::yaml::is_plain(text)` | Whether a text can stand without quotes and is read back as it is. |
| `std::yaml::supports<T>()` | `compile_time bool` |

### Binary: the bytes are `std::archive`'s
What a `std::serialize::binary` saves is what `std::archive::save` writes for a struct whose fields are the entries: the number of entries, then for each the hash of its key, its length and its bytes. A section is a field that is a struct, a list a field that is a `std::darray` of structs. So:

- `std::archive::load` reads a serializer's file into a struct with the same names, and a serializer reads what `std::archive::save` wrote.
- `fields(mut value)` writes the bytes of `std::archive::save(value)` exactly.
- Existing files and code that use `std::archive` are unchanged.

The bytes hold no types. A number is checked by its size (`volume: the bytes are no u32 ([8] bytes, not [4])`); other values saved as one type and loaded as another are a problem only when the bytes don't fit.

## Rationale
- **An object, not two functions.** A save function and a load function drift apart: a field added to one and forgotten in the other. One function that is given the serializer can't.
- **The object writes when it ends.** The file is complete when the serializer goes out of scope; nothing has to remember a last call. `close()` is for who wants the result.
- **Reflection first, calls where it doesn't fit.** A struct's fields are its format, so adding a field can't be forgotten. Where a file needs other fields, or another shape, the calls say it, and both can be mixed in one file.
- **One pair of annotations for every format.** What isn't saved is a property of the field, not of the format: `@std::serialize::skip` counts for YAML, for bytes and for `std::archive`.
- **Loading is tolerant.** Files outlive the code that wrote them and are edited by hand: keys in any order, missing keys, old names. A problem is reported with its line and costs one value, not the file.
- **A part of YAML, said exactly.** What the writer writes and what a person types by hand is read. What isn't read is a problem with its line, never a silent guess.
- **Binary built on `std::archive`**, so there is one byte format, not two.
