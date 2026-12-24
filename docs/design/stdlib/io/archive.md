# Values as Bytes: `std::archive`

`std::archive` turns values into bytes and back, written with reflection: a type needs no code to be saved, and data outlives the code that wrote it. Saved games, editor files, network snapshots, and the entities of a world region ([`std::ecs`](../ecs/ecs.md) saves components with it) all use it.

For an object with functions that saves and loads with the same calls, by keys, into these bytes or into YAML, see [Serializers](serialize.md): `std::serialize::binary` writes what `std::archive::save` writes for a struct, and each reads the other's files.

## Rules

### Saving and loading
```edax
struct settings {
    f32                     volume = 1.0;
    std::string             player = default;
    std::darray<u32>        unlocked = default;
    std::option<checkpoint> last = std::none;
    @std::archive::skip u64 cache = 0;          // never saved; keeps its default when loaded
}

std::darray<u8> bytes = std::archive::save(s);
mut settings back = settings{};                 // what the bytes don't hold keeps this value
std::archive::load(bytes.as_span(), mut back)?;
```
| Function | Result |
|---|---|
| `std::archive::save(value)` | `std::darray<u8>` |
| `std::archive::load(bytes, mut into)` | `std::result<void, std::archive::error>`: `truncated` (the bytes end inside a value) or `malformed` (an unknown enum alternative, text that isn't UTF-8) |
| `std::archive::supports<T>()` | `compile_time bool`: whether `T` can be saved (for generic code that saves what it can) |
| `std::archive::fresh<T>()` | A value to load into: `T`'s defaults, pointers to defaults, empty options, an enum's first alternative (enums have no default) |
| `std::archive::name_hash(name)` | The 64-bit FNV-1a hash names are stored with (`compile_time run_time`) |

### What can be saved
| Type | Stored as |
|---|---|
| integers, floats, `char`, `bool` | their bytes, little-endian (`bool` one byte) |
| `std::string` (and `std::str`, `std::static_str` when saving) | length, then the UTF-8 bytes |
| enums | the hash of the alternative's name, then its payload: reordering alternatives doesn't break data |
| `std::option<T>` | a byte, then the value |
| `std::darray<T>`, `std::array<T, N>`, `std::span<T>` (saving) | the count, then the elements. An array loaded from more elements than it has drops the rest |
| `std::shared_ptr<T>`, `std::unique_ptr<T>` | the value they point to (sharing isn't kept) |
| `std::hash_map<K, V>`, `std::tree_map<K, V>` | the count, then keys and values |
| structs | the number of saved fields, then per field the hash of its name, its length and its bytes |
| types implementing `std::archive::archivable` | whatever their `save` writes |

**Structs are tolerant of change.** Fields are found by name when loading: a field added since the data was written keeps its default, a field that was removed is skipped (its length is stored), and fields may be reordered. A renamed field reads the old name too:
```edax
@std::archive::renamed{ .from = "volume" } f32 loudness = 1.0;
```
`@std::serialize::skip` and `@std::serialize::renamed` mean the same as `@std::archive::skip` and `@std::archive::renamed`, for every serializer; `std::archive` honours both pairs.

**What can't be saved is a compile error naming the field:** views, references and raw pointers have no bytes of their own, and a class's private fields are hidden from reflection.
```
error[E4210]: std::archive can't save the field 'p' of 'has_ptr': 'std::raw_ptr<u8>' has no bytes of its own (views, references, raw pointers, classes without std::archive::archivable); mark the field @std::archive::skip, or give its type std::archive::archivable
```

### Classes and custom formats
```edax
class counter : std::archive::archivable {
    void save(mut std::archive::writer& out) override { out.write_u32(n); }
    std::result<void, std::archive::error> load(mut std::archive::reader& in) mut override {
        n = in.read_u32()?;
        return std::ok();
    }

    u32 n = 0;
}
```
- `writer`: `write(value)` (anything above), `write_u8/u32/u64`, `write_bytes`, `write_text`; `begin_section()` / `end_section(at)` put a length in front of what is written in between, so a reader can skip it; `patch_u32(at, value)`; `length()`, `bytes()`, `finish()`.
- `reader` (a view of the bytes): `read(mut value)`, `read_u8/u32/u64`, `read_bytes(n)`, `read_text()` (checked to be UTF-8), `read_section()` (a reader of its own), `remaining()`, `at_end()`.

## Rationale
- **Reflection, not code per type.** A struct's fields are its format; the compiler writes the loop (`for compile_time` over `std::meta::fields`), so adding a field can't be forgotten in a save function.
- **Names, not positions.** Files are read by later builds, and by programs that know only part of the data (an editor without a plugin, a tool). Name hashes and lengths cost a few bytes per field and make every change except a type change safe.
- **The same name hash as the C++ Gluttony engine** (FNV-1a 64), so component names hash alike in both engines.
- **No silent gaps.** A field that can't be saved is a compile error, not a field that quietly comes back empty; skipping it is written at the field.

## How it is tested
`tests/action/run/archive_values.ed` (structs, a newer version of a struct with an added and a renamed field, enums with payloads, options, darrays, arrays, truncated data), `tests/action/run/archive_containers.ed` (maps, shared pointers, `char`, `f64`, an `archivable` class, options and arrays of enums, text that isn't UTF-8), `tests/action/check/archive_errors.ed`.
