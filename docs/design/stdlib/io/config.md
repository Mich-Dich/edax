# Settings files: `std::config`

A settings file a person can read and edit: one `key = value` per line.

```
# the window
width = 1600
title = My program
vsync = true
```

`import std;` is enough; the module loads when a file names `std::config`.

## Rules

### A file: `std::config::file`
```edax
mut std::config::file settings = std::config::file::load(path).value_or(std::config::file{});
u32 width = settings.get_as<u32>("width", 1280);
settings.set("width", "1920");
settings.save(path)?;
```
- **Lines:** a line that starts with `#` or `//` is a comment. Keys and values are trimmed; a value is everything after the first `=`.
- **A file written back looks like the one read:** comments, empty lines and the order stay. `set` changes a value where its line is, or adds the key at the end. A key written twice counts once, with its last value.
- **`load(path)`** is none when the file can't be read: a missing settings file is not an error, the caller uses its defaults. **`parse(text)`** reads a text.
- **`find(key)`** is the value or none, **`get(key, fallback)`** the value or the fallback, **`has(key)`** whether it is there, **`count()`** the number of keys.
- **`get_as<T>(key, fallback)`** reads a number, a bool or an enum; the fallback when the key is missing or its value doesn't read.
- **`remove(key)`** takes a line out.
- **`save(path)`** makes the folder first.

### A struct as the lines
```edax
struct window_settings { u32 width = 1280; std::string title = default; bool vsync = false; }
window_settings w = settings.read<window_settings>("");
settings.write(w, "");
```
- **Kept fields:** bools, numbers, `std::string`, enums without payloads (by the alternative's name) and absolute paths. Other fields are left alone. `std::config::kept<V>()` says whether a type is kept.
- **`read<T>(prefix)`** makes a T from the keys `<prefix><field>`; a missing key keeps the field's default.
- **`read_fields<T>(into, prefix)`** does the same into a value and returns what didn't read (`width: [wide] doesn't read as a u32`), so the program can log it.
- **`write(value, prefix)`** sets the keys from the value.
- **`text_of<V>(value)`** and **`read_into<V>(target, text)`** are the conversions of one value.

### Without a file object

| Function | Result |
|---|---|
| `value_in(text, key)` | The value of a key in a settings text |
| `value_of(path, key)` | The value of a key in a file; `""` when the file or the key isn't there |
| `set_value(path, key, value)` | Sets one key in a file, every other line as it was |
| `list(value, separator)` | A value that lists things: its parts, trimmed, the empty ones left out |

## Rationale
- **The simplest format that works:** settings are names and values. A person can write `width = 1600` without a manual, and a program can change one line without touching the rest.
- **Comments survive:** people annotate their settings. A program that rewrites the file and loses them teaches people not to edit it.
- **Reflection for structs:** a settings struct already names its fields and their defaults; writing the same names again as keys is where typos come from.
