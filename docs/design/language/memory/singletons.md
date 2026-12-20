# Singletons

A `singleton` is the one object of its kind in a program: a registry, a table of loaded libraries, a cache. Free functions use it by name, with no parameter, no `unsafe` and no lock, and the compiler still guarantees that nothing reads a field while something else writes it, also across threads.

## Rules

### Declaring
```edax
struct library_table {
    std::hash_map<std::string, std::plugin<api::module>> loaded = default;
    std::darray<std::string>                             order = default;
}

singleton library_table libraries;                              // made with default
singleton counters      stats = counters{ .limit = 64 };      // or with an initializer
```
- `singleton` is a contextual keyword, allowed only at module level. It can't be combined with `static`, `thread_local`, `compile_time` or `mut`. A singleton is always writable (the checker decides *when*, below).
- The initializer runs **at run time, before `main`**, so it may allocate, open files or call any function. Without one, the type's default is used. Singletons are the only run-time initialization before `main`: `static` and `compile_time` initializers are evaluated at compile time.
- **Order:** singletons are made in import order (a module after the modules it imports), and within a module in the order they are written. They are destroyed **after `main` returns, in the reverse order**. A shared library makes its singletons when it is loaded and destroys them when it is unloaded. Every singleton exists, also one no code names: its initializer and destructor run.
- `private singleton T name;` in a module's source keeps it to that module: only the module's functions reach it.
- A plugin has singletons of its own (below, "Plugins").

### Using: effects instead of locks
The compiler computes, for every function, which singleton **fields** it reads and which it writes (its *effects*). This includes everything it calls: transitively, through interface and virtual calls (the union of all implementations) and through lambdas. Nobody writes effects down.

A call is then checked like a use of those fields at that point. **A call may not write a field that a live reference (or view) reaches, and may not read one that a live `mut` reference reaches.** These are the same rules as for local variables (see [Ownership and references](ownership-and-references.md)), applied per field path:
```edax
void forget(std::str name) { libraries.loaded.remove(name); }       // writes libraries.loaded
std::str first() { return libraries.order[0].as_str(); }          // reads libraries.order

void report() {
    std::str name = first();            // borrows libraries.order
    forget(name);                       // ok: another field
    clear_all();                        // error: changes libraries.order (through reset_order) while 'name' borrows it
}
```
```
error[E5022]: 'clear_all' changes 'libraries.order', which 'name' borrows
  note: through clear_all -> reset_order
```
The note shows the chain of calls that leads to the conflicting write.

- **Free functions may return references and views into singleton fields** (`mut library_table& table()`, `std::str first()`). The result borrows that field like any other reference.
- Two fields are separate places, as with locals. Two indexes into one container are one place.

### Threads
A task or thread that runs a function holds that function's effects **until it is joined**:
```edax
{
    auto physics = pool.spawn([]() { step_bodies(); });     // writes world.bodies
    auto audio   = pool.spawn([]() { mix(); });             // writes mixer.voices
    auto both    = pool.spawn([]() { read_bodies(); });     // error: world.bodies is written by 'physics'
}                                                            // joined: all fields are free again
```
- `std::thread_pool::spawn` and `std::thread::spawn` both hold the effects in the returned task or handle until it is joined (by `join()` or by its destructor). Reads may overlap; a write may not overlap anything.
- A function given to something that runs it on another thread (a parameter constrained `std::sendable` or `std::shareable`) is checked for thread safety: **a field read there must be `std::shareable`, a field written there must be `std::sendable`** (error E4231 names the field and why).

### Code that runs later
A callable that is stored and called later runs where it is called, not where it was made:
- **Callable values** (`std::function`, `std::inline_function`, `std::fn_ptr`): calling a value of such a type may run any lambda that was made into **that type** anywhere in the program. So `bus.fire()`, which calls its stored `std::function<void()>` handlers, touches what every lambda made into a `std::function<void()>` touches. Making a lambda into a callable value runs nothing, so `bus.on([]() { ... })` touches nothing. Another signature keeps two sets of callbacks apart.
- **A lambda in a local** runs where the local is called: `auto later = []() { add_id(); }; later();`.
- **Type-erased storage** (raw pointers, the way `std::ecs::world` keeps its systems) says what runs where with two annotations: `@std::kept` on a parameter (the object keeps this callable and runs it later) and `@std::runs_kept` on the methods that run what objects of the type keep. `w.add_system(...)` touches nothing; `w.run("update")` touches what every system added to any `std::ecs::world` touches.
- Inside `unsafe` code, calls of callable values aren't followed: that is where types are erased, and the annotations (or a handle that holds the effects, like a thread pool task) say it instead.

```
error[E5022]: 'run' changes 'assets.hits', which 'again' holds as 'mut'
  note: through run -> the lambda -> tick
```

### Long-lived threads
A thread that runs for the whole program (a loop on its own thread) would hold its fields forever. Three patterns fit the language:

| Pattern | When | How |
|---|---|---|
| **Scoped tasks per pass** | Work that splits into passes (update, then draw) | One `std::thread_pool` made once; each pass spawns tasks and joins them. No OS thread is made per pass, so this is cheap |
| **Single owner + channel** | A subsystem with its own thread and its own state | The thread owns the state as a local; others send it commands with `std::channel<T>` |
| **Versions** | Many readers, rare whole-value updates (an asset table) | A singleton field of type `std::versioned<T>`: readers take `current()` (a `std::shared_ptr<T>`), a writer `publish`es a new value; old versions live while someone still reads them |

`std::versioned<T>` is shareable and `publish` is not a `mut` method, so readers and the writer never conflict in the checker. The cost is a short lock to swap one pointer and one reference count per reader.

### Values whose release waits: handles and retire queues
Some resources may not be destroyed when the program stops using them, because work that was already issued (for example to another device) still uses them. The std pieces for this are generic:

- **`std::handle_pool<T>`** keeps values reached by `std::handle<T>` (an index and a generation). A removed value's handle finds nothing (`get` returns `none`), even when its slot is reused. Handles are plain values: they can be stored, copied and sent anywhere.
- **`std::retire_queue<T>`** keeps values until a counter reaches a value: `retire(value, after)`, then `release(done)` destroys every value with `after <= done`. The owner of the counter (for example a timeline of submitted work) calls `release` when it learns how far the work got.
- **`@std::must_consume`** on a type makes the compiler reject destroying such a value implicitly (E5031): on every path it must be moved into a function that takes it, ended by a `move` method, or returned. Overwriting it, assigning over a place holding one (`list[0] = b`, use `std::replace` and consume the old value) or throwing a result away is an error too. Such a type is never a copy type. A type that represents "remove me from the device" can't be forgotten.
- **What holds one must be consumed too**, like sendable-ness this follows from the type: a struct or class with such a field, and an instance of a container or wrapper marked `@std::owns_values` with such an argument (`std::darray<gpu_buffer>`, `std::option<gpu_buffer>`, `std::unique_ptr<...>`, `std::hash_map<K, gpu_buffer>`, ...). `std::handle<gpu_buffer>` holds none (only an index), so handles copy freely. A type with a **written destructor** is the exception: the destructor is where what it holds ends (wait for the device, then release), so the type itself may be destroyed implicitly.
- **Taking them out:** `for (gpu_buffer b : list.drain())` (or `for (gpu_buffer b : move list)`) hands out each element as a value that must be consumed in its pass. std methods that would destroy held values refuse them at compile time (`clear`, `truncate`, `resize`, `retain` of a darray; `clear`, `get_or_insert` of maps). A module-level variable (also a singleton) can't hold one: it is destroyed implicitly after `main`.

```edax
@std::must_consume
class device_buffer {
    u64 id = 0;
    void destroy() move { }
}

void release(device_buffer b, mut std::retire_queue<device_buffer>& queue, u64 after) { queue.retire(move b, after); }

void f(bool done) {
    device_buffer b = device_buffer{ .id = 7 };
    if (done) { b.destroy(); }
}   // error[E5031]: 'b' goes out of scope without being consumed
```

### Plugins
A plugin's singletons are declared in the plugin's own files (its entry file and those in its folder). A singleton of a module outside it (one of the program's) is an error in the plugin: it would be a second copy, not the program's.
- They are made when the plugin first runs code (`create`), and destroyed when it is unloaded, after its entry object.
- They belong to the plugin's **one entry object**: the program reaches them only through it, so its borrow of `std::plugin<I>` orders every use. A second object of the same loaded library is `std::plugin_error::already_created`.
- Code the program may run without that object can't use them (E4233): `@std::plugin_export` functions, methods of other classes that implement the program's interfaces (objects the plugin hands out), and lambdas the program can get as callable values.
- The entry object may move to another thread, so the fields it uses must be `std::sendable`. When its interface is `std::shareable`, its non-`mut` methods may run on several threads at once: they only read, and only `std::shareable` fields.
- Hot reload carries the entry object's `@std::hot_reload_state` fields over, not singletons: the new build starts with its own.

### `std::shareable` interfaces
An interface that is used from several threads says so: `interface asset_source : std::shareable { ... }`. Then every implementation must be shareable (checked), and a `std::plugin<I>` of such an interface is shareable too. An interface without it is not thread safe, because nothing promises its implementations are.

## Rationale
- **Free functions without hidden state problems:** a global table is how most engines and tools are organized. Making it a class only to pass it around adds a parameter to every function and nothing else. A `static mut` needs `unsafe` everywhere. A singleton keeps the free functions and moves the check into the compiler.
- **Inferred effects:** effects written by hand would be an annotation on almost every function, and they would drift. The compiler already sees every body (the program is one module), so it computes them. Errors explain themselves with the call chain.
- **Field paths:** a system often needs two parts of the same table at once (one mutably). Checking fields, as for locals, keeps that legal.
- **No new thread per pass:** threads come from a pool made once. A pool task costs a queue push, so joining per pass is cheap, and scoped joins are what let the checker free the fields again.
- **Nothing domain-specific:** versions, handles and retire queues are general tools. A renderer uses them for buffers in flight, a database for pages, an editor for undo snapshots.
- **Callable values grouped by type:** knowing which lambda a stored value holds would need data-flow analysis across the program. Grouping by the callable's type is sound and cheap; its cost is an occasional false conflict between two unrelated sets of callbacks of one signature.
- **Limits:** code in C libraries (callbacks given to C) and in plugins (other binaries) isn't followed; std's own implementation is where held values end, so it isn't checked for `@std::must_consume`.
