# Assets: `std::asset`

`std::asset` keeps a program's content as files: meshes, textures, materials, sounds, levels, and the kinds a game or a plugin adds. A **kind** is an Edax type, a **handler** turns its files into values and back, **factories** turn files of other formats into assets, and a **registry** knows the kinds, keeps the catalog of the content and the loaded assets, and hands out references. The engine decides which kinds exist and how they are used; the rules for files, ids, references, loading, saving and unloading are here.

Loaded for programs that name `std::asset`, with [`std::archive`](archive.md), which it saves values with.

## Rules

### Kinds
```edax
@std::asset::kind{ .name = "game.weapon", .extension = "gweapon", .version = 1 }
struct weapon {
    f32                        damage = 10.0;
    std::asset::ref<sound>     shot = default;
}

mut std::asset::registry assets = std::asset::registry::make(std::filesystem::path::from("content"), true)?;
assets.register_kind<weapon>();
```
- `@std::asset::kind` makes a type a kind:
  - `name` is the kind's key in files, hashed with `std::archive::name_hash`. Give a name that stays (`"game.weapon"`), not the type's.
  - `extension` is the extension of its files, without the dot.
  - `version` is the version of its data. It is written into every file; a file of a newer version isn't loaded (`newer_version`).
- `std::asset::key_of<T>()` is the key (`compile_time`). A type without the annotation is a compile error wherever it is used as a kind.
- Kinds are registered **at run time**, by the program or a plugin. Registering a kind again replaces its handler (a plugin loaded again), and the loaded assets of the kind are read again with it. Another type registered under a kind name that is taken is a panic naming the kind (two plugins disagree about what the files hold).
- `kinds()` lists the registered kinds and `kind_named(name)` finds one.

### Handlers
A kind has one handler. `register_kind<T>()` gives it the default one, `std::asset::archived<T>`, which keeps the value in the chunk `"value"`, saved with `std::archive`. Data written by older code still loads: fields added later keep their defaults, removed ones are skipped. `register_kind_with<T>(handler)` takes the program's own handler: any value with these two methods (the template is checked when it is instantiated):
```edax
std::result<T, std::asset::failure> load(mut std::asset::reader& in, mut std::asset::load_context& ctx) mut;
std::result<void, std::asset::failure> save(T& value, mut std::asset::writer& out) mut;
```
- A handler is a value of its own (it may keep state: caches, counters). The registry keeps it on the heap until the kind goes.
- `writer`:
  - `write(name, value)` writes a chunk saved with `std::archive`.
  - `write_bytes(name, bytes)` writes a chunk as it is: vertices, pixels.
  - `depend_on(ref)` names an asset this one needs.
  - `set_name(name)` sets the name tools show.
- `reader`:
  - `read(name, mut into)` reads a chunk back (`not_found` without it, `corrupt` when it isn't that type).
  - `bytes(name)` gives a chunk's bytes, none without it.
  - `has`, `names()`, `chunks()` and `header()` describe the file.
- `load_context`:
  - `header()` and `path()` of the file being read.
  - `resolve(mut ref)` loads (or finds) the asset a reference points to and binds the reference. The asset being loaded then **depends** on it and is read again when that one changes.

### Files
Every asset file has the same container:
- the magic `EDAS` and the container version;
- a **header**, an archived `std::asset::header`;
- the **chunks** by name.

The header holds:
- `id`, `kind` (the key), `kind_name` and `kind_version`;
- `name` (the file's stem when none was given);
- `source`, `source_hash` and `import_options`: where it was imported from, with what;
- `dependencies`: id, path and kind of each.

The header can be read without the chunks: `reader::parse_header(bytes)`, which the catalog uses.
- Only these files are assets. A picture or a model in another format is **imported** into one (below); the registry lists the other files under the root as `strays()`.
- Saves are atomic: the bytes go to `<path>.tmp`, then a rename replaces the file. A failed save never leaves half a file.

### Ids, the catalog and references
- An asset's id is a **`std::uuid`** (see [UUIDs](../core/uuid.md)): a time-ordered UUID (version 7) made with the asset, kept by every save and every move. Sorted, ids follow the order the assets were made in. A resident asset's id is a name-based UUID instead (below).
- The **catalog** holds every asset file under the root, loaded or not:
  - `catalog()` lists the entries: id, path, kind, name, whether it is loaded;
  - `path_of(id)` finds an asset's file;
  - `refresh()` scans the root again.
  - `make` scans the root. A file with another file's id (a copy made in a file manager) gets an id of its own, written into its header.
- **`std::asset::ref<T>`** is how code, components, world files and other assets point to an asset. It holds the id and the path the asset was last seen at, and, once loaded or resolved, a **share** of the asset that keeps it loaded.
  - `clone()` is another share.
  - It is saved as the id and the path (`std::archive::archivable`). Read back, it is **unresolved** until `registry.resolve(mut r)` (by id, else by path) or a handler's `ctx.resolve`.
  - `ref<T>::to(id, path)` makes an unresolved one.
  - `is_bound()` and `is_none()`.
- `get(r)` gives `T&` while the reference is bound and its asset loaded, none otherwise (a kind that went, an asset unloaded through its kind).

### Loading, adding and saving
| Call | Does |
|---|---|
| `load<T>(path)` | The asset at the content-relative path, loaded once; later calls share it. `wrong_kind`, `not_found`, `not_an_asset`, `unknown_kind`, `newer_version`, `corrupt`, `cycle` |
| `load_id<T>(id)` | The asset with that id, wherever its file is (the root is scanned again once when the catalog doesn't know it) |
| `resolve(mut r)` | Binds a reference read back from a file |
| `get(r)` / `get_mut(r)` | The value; `get_mut` marks the asset **edited** |
| `replace(r, value)` | Puts `value` in place of the asset: marks it **edited** and reports a change `reloaded`, so what was made of it is made again (a mesh editor applying an optimization) |
| `add(value, path, name)` | A new asset of the program: an id, a path, edited, not written yet (`exists` when the path is taken) |
| `save(id)` | Writes the asset with its handler; it is no longer edited |
| `save_copy(id, path)` | Writes a copy with an id of its own (not loaded) |
| `save_edited()` | Saves every edited asset; the failures |
| `move(from, to)` | Moves a file or a directory of the content; loaded assets, references, the catalog and the strays follow |
| `remove(path)` | Deletes a file or a directory of the content with everything in it, assets and other files alike. Loaded assets of it are unloaded (an `unloaded` change): references to them find nothing from then on. The root itself and paths with `..` are refused |
| `provide(value, path, name)` | A resident asset (below) |
| `header_of(id)`, `is_loaded(id)`, `is_edited(id)` | About loaded assets |

### Resident assets
Some assets come from code rather than files: an engine's built-in cube, its fallback material, a texture made at startup. `provide(value, path, name)` makes one:
- `path` names it outside the content, such as `"engine:cube"`. `load<T>("engine:cube")` finds it like a file asset.
- Its id is `std::asset::resident_id(path)`, a name-based UUID (version 5). It is the same in every run and on every machine, so a reference to it can be saved in a file and resolved later.
- It stays loaded without references, until `forget_code` drops its kind. `get_mut` changes it without marking it edited.
- It has no file: `save` fails with `resident`, `save_copy` writes a file asset made from it, and it is listed by `residents()`, not `catalog()`.
- Providing the same path again replaces the value: a `reloaded` change, and its dependents are read again (a plugin loaded again provides its assets again).

Errors are `std::asset::failure`: a `std::asset::error` and a detail (usually the path). `to_text()` reads like "not found: weapons/rifle.gweapon".

### Importing
```edax
struct png_factory : std::asset::factory {
    std::darray<std::asset::binding> bindings() override;             // { "png", "glt.texture" }, ...
    std::darray<u8> default_options(std::str kind) override;           // an option_set, as bytes
    std::result<void, std::asset::failure> import(std::filesystem::path& source, std::str kind,
                                                  std::span<u8> options, mut std::asset::writer& out) mut override;
}
assets.register_factory(png_factory{});
std::uuid rock = assets.import(source, "glt.texture", "textures/rock.gtex", std::none)?;
```
- A factory reads a source file and writes the asset's chunks, as the kind's handler reads them, into a writer. The registry writes the header.
- `imports_for(source)` lists the ways a file can be imported, by its extension: kind and factory. `default_options(way)` gives the options that way imports with when none are given (where an import dialog starts).
- `bindings()` lists every extension the registered factories import and as which kind, in the order they were registered: what an import dialog offers as its filters.
- `import(source, kind, to, options)` writes the asset at `to` and returns its id. With options none, the factory's `default_options(kind)` are used. A factory's options are archived bytes; a factory whose options tools should show and edit uses an `std::asset::option_set`.
- **Option sets** describe themselves: each `option_field` has a key (`name`), a `label`, a `description`, a `group` and a value (`option_value`: `flag`, `number` with `min`/`max`, `text`, or `choice` among `choices`). `default_options` builds one with `add_flag`, `add_number`, `add_text`, `add_choice` (after `set_group`) and returns `to_bytes()`; `import` reads `option_set::from_bytes(options)` and asks `flag(name, fallback)`, `number`, `text`, `choice`, so options missing from older bytes take the factory's defaults. Tools edit values with `set` (numbers kept in range, choices among the alternatives), copy them over with `take_values` and compare with `same_values` (an import dialog's own options of one file against the options for all).
- The source's path, its hash and the options are kept in the header, so a re-import can see whether the source changed and use the same options.
- Imported again to the same place, the asset **keeps its id** (references stay valid), and a loaded asset there is read again.

### Importing on a worker thread
A large model takes seconds to import; a tool keeps drawing meanwhile by splitting the import in three:
```edax
mut std::asset::import_job job = assets.begin_import(source, "glt.mesh", "mesh/rock.gmesh", std::none)?;
std::shared_ptr<std::mutex<std::asset::import_progress>> progress = job.progress();   // watched by the UI
// on a worker thread:
job.run();                                   // reads the source and runs the factory
// back on the registry's thread:
std::uuid rock = assets.finish_import(move job)?;   // writes the file, reloads it, fails with the job's failure
```
- `begin_import` checks the kind, the factory, the source and the target and takes the options (the defaults when none); `import` is the three steps in a row.
- **Progress:** a factory calls `out.report(fraction, step)` on its writer ("Reading the file", "Building levels of detail"); the job's `progress()` cell holds the latest `import_progress{fraction, step}`. Reports cost nothing when the writer reports to no job.
- **Looking before importing:** a factory may implement `inspect(source, kind)` and return `source_fact`s (label, value, group, `notable` for one worth pointing out: no tangents, a model in centimeters). The default returns none.
- **`factory_ref`** (`registry.factory_of(way)`) lets another thread call a factory's `inspect` and `import`. Each factory sits behind a mutex: a call waits while another thread uses it, so a factory never runs on two threads at once. `bindings()` are asked once at registration, so listing the ways to import never waits.

### Lifetime, hot reload and changes
- **References keep assets loaded.** `update()` unloads the assets nothing keeps: no reference shares them, and no group or edit holds them.
- **Groups:** `keep(id, group)` keeps an asset loaded while the group exists, references or not; `release_group(group)` lets them all go at once (a level's assets).
- **Edits:** an edited asset (`get_mut`, `add`) stays loaded until it is saved, so no edit is lost to unloading.
- **Hot reload:** a registry made with `watch` reloads in `update()` the files changed on disk, then the assets that depend on them. The handler's `load` runs again and the value is replaced in place: references keep working. The registry's own writes don't reload anything.
- `take_changes()` returns what was `loaded`, `reloaded` or `unloaded` since the last call: id and kind. It is for code that keeps copies, such as a renderer's GPU buffers.
- `dependencies(id)` and `dependents(id)` are the graph of the loaded assets: what their handlers resolved and what their saved files name.

### Plugins
Kinds, handlers and factories run code of whoever registered them. **`forget_code(owns)`** (`bool(std::raw_ptr<u8>)`, `std::plugin<I>::owns_code`), called before a plugin is unloaded, works like `std::ecs::world::forget_code`:
- it drops the kinds and factories the plugin registered, and unloads their assets (their values are destroyed by the plugin's code while it is still there);
- references to those assets stay: unbound, with their id and path. `get` gives none, and `resolve` loads them again once the kind is registered again;
- a factory a worker thread is using is waited for, then dropped on the registry's thread while its code is still loaded. Jobs and `factory_ref`s kept afterwards fail with `no_factory`.

### Threads
A registry is used from one thread (the program's main loop); its handlers run on it. Factories run on it too, except an `import_job`'s `run()` and calls through a `factory_ref`, which may be on any thread (one at a time per factory).

## Example
```edax
@std::asset::kind{ .name = "game.wave", .extension = "gwave" }
struct wave {
    u32               rate = 0;
    std::darray<u8>   samples = default;
}

struct wave_handler {
    std::result<wave, std::asset::failure> load(mut std::asset::reader& in, mut std::asset::load_context& ctx) mut {
        mut wave w = wave{};
        in.read("rate", mut w.rate)?;
        w.samples = std::darray<u8>::from(in.bytes("samples").expect("samples"));
        return std::ok(move w);
    }

    std::result<void, std::asset::failure> save(wave& value, mut std::asset::writer& out) mut {
        out.write("rate", value.rate);
        out.write_bytes("samples", value.samples.as_span());   // raw: no per-byte encoding
        return std::ok();
    }
}

mut std::asset::registry assets = std::asset::registry::make(std::filesystem::path::from("content"), true)?;
assets.register_kind_with<wave>(wave_handler{});
std::asset::ref<wave> hit = assets.load<wave>("sounds/hit.gwave")?;
u32 rate = assets.get(hit).expect("loaded").rate;
```
Tests: `tests/action/run/asset_registry.ed`, `tests/action/run/asset_import_jobs.ed` (a job run on a worker thread with its progress, a source inspected through a `factory_ref`, failures kept for `finish_import`) and `tests/action/build/asset_plugins.ed` (a kind and a factory registered by a plugin, forgotten before it is unloaded, and registered again).

## Rationale
- **Kinds are types with a name.** The C++ engine reserved id ranges and handed out type ids at run time; a hashed name needs no coordination between plugins, stays the same across runs, and is what the file stores. Two types with one name are a mistake the registry reports when the second registers.
- **The default handler is reflection.** Most kinds are plain data. `std::archive` already saves them field by field and reads old data, so they need no handler code. Handlers are written where bytes matter: vertices, pixels, compressed data.
- **Typed references.** `ref<T>` and `get` replace a base class plus casts, and a reference is what files store. It loads lazily and survives its kind going away (a plugin unloaded), because it holds the id and the path rather than a pointer.
- **One container, imports for everything else.** A shipped game reads only its own format: no PNG or glTF decoder at run time, one header to scan for the catalog, one way to keep ids, dependencies and import settings.
- **References and groups.** Unloading when the last reference goes needs no bookkeeping in game code. Groups unload a level at once without tracking each reference. Edits are never unloaded before they are saved.
- **UUIDs as ids.** The ids are standard UUIDs, so tools, databases and other languages read them as they are. Time-ordered ones keep catalogs and diffs in creation order. Name-based ones give code-made assets an id without storing one.
- **Deferred unloading.** Dropping a reference only drops a share; `update()` does the unloading on the registry's thread. Destructors never call into the registry, and handlers never run inside another call by surprise.
