# UUIDs: `std::uuid`

A UUID is a 128-bit id that names something without a central counter: assets, saved entities, network objects, files written by several machines. `std::uuid` follows RFC 9562 and is part of the core library (no import beyond `std`).

## Rules

### The value
- `std::uuid` is a plain copy struct of two `u64`s, `high` and `low`: the first and last 8 bytes, big-endian. `default` is the nil UUID (all zeros).
- It is a `std::hash_map` and `std::tree_map` key: `==`, `<=>` (the order of the bytes, which is also the order of the text) and `hash()`.
- `std::archive` saves it as its two halves, like any struct.

### Making one
| Call | Version | Gives |
|---|---|---|
| `std::uuid::random()` | 4 | 122 random bits from the operating system (`getrandom`); panics if it has none |
| `std::uuid::time_ordered()` | 7 | The Unix time in milliseconds, then 74 random bits. Sorted, these follow the order they were made in, to the millisecond |
| `std::uuid::from_name(space, name)` | 5 | The SHA-1 of the space's bytes and the name. The same name in the same space always gives the same UUID |
| `std::uuid::from_bytes(span)` | any | The UUID of 16 bytes; `none` for another length |

The spaces of RFC 9562 are `space_dns()`, `space_url()`, `space_oid()` and `space_x500()`. A program can use any UUID as a space of its own.

### Text and bytes
- `to_text()` and f-strings (`{id}`) give the canonical form: 36 lowercase characters, `8-4-4-4-12` hex digits. `{id:X}` prints uppercase.
- `parse(text)` reads the canonical form in either case, the same inside `{}` or after `urn:uuid:`, and 32 hex digits without dashes. Anything else is `none`.
- `bytes()` gives the 16 bytes as a `std::array<u8, 16>`.
- `version()` reads the version (0 for nil); `is_nil()`.

## Example
```edax
std::uuid made = std::uuid::time_ordered();
std::uuid cube = std::uuid::from_name(std::uuid::space_url(), "engine:cube");   // the same in every run
std::println(f"{made} {cube}");
std::option<std::uuid> back = std::uuid::parse(made.to_text().as_str());
mut std::hash_map<std::uuid, std::string> names = default;
names.insert(cube, std::string::from("Cube"));
```

Tests: `tests/action/run/uuid.ed` (the name-based results are checked against Python's `uuid5`).

## Rationale
- **In the core library.** Ids appear in assets, ECS persistence, networking and tools. A type every module can name without an import keeps them all on one representation.
- **Two `u64`s.** Comparing, hashing and copying is two words. The fields are public, so packed formats can store them as they are.
- **Version 7 for new things.** Random ids scatter inserts across indices and file listings. Time-ordered ids keep the order things were made in and stay unique in practice.
- **Version 5 for named things.** Code-made things, such as an engine's built-in assets, get an id that never has to be stored, and saved references to them stay valid across runs.
