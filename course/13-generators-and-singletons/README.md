# Lesson 13: Generators, resumable functions, singletons

Three features that a game leans on all the time. A **generator** is a function that hands out one value at a time, a **resumable function** is one that can wait in the middle, and a **singleton** is the one object of its kind that every function reaches by name. C++ has all three in some form: hand-written iterators, coroutines, and the global with an accessor. Edax keeps the convenience and checks the part that usually goes wrong.

Generators and resumable functions are marked experimental in the design docs: they work, but details may still change.

**You will learn:** `generator<T>` and `yield`, streams and `std::sequence<T>`, boxes for recursion, `resumable<T>`, `await` and `poll`, `singleton` and the effects the compiler tracks for it.

**You will build:** a storm that is told by functions that wait (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py 13 --examples` checks them.

---

## 1. Generators

```edax
generator<u32> evens(u32 limit) {
    for (u32 i : 0..limit) {
        if (i % 2 == 0) { yield i; }
    }
}

for (u32 n : evens(10)) { ... }
mut auto numbers = evens(100);          // nothing has run yet
numbers.next()                          // std::some(0)
```

- `generator<T>` as the return type makes the function a generator. `yield value;` hands out a value and stops there until the next one is asked for. The end of the function (or `return;`) ends the sequence.
- Calling it runs nothing. The result is a value that holds the function's state, its parameters and the locals that live across a `yield`, **inline**: no heap allocation, unlike a C++ coroutine that the optimizer didn't get rid of.
- Its type has no name, like a lambda's: keep it in an `auto`, or pass it on as `mut std::sequence<T>&`, the interface of everything that is read one value at a time.
- `yield` belongs to the generator's own body, not to a lambda inside it.
- A generator with a reference parameter borrows, so it is a view (lesson 2) and can't outlive what it walks through.

**Recursion needs a box.** A generator that calls itself would have to contain itself:

```
error[E4261]: generator 'countdown' calls itself
  = note: put the call's value on the heap: 'std::boxed_generator<T>::make(...)'
```

`std::boxed_generator<T>::make(walk(child))` puts the inner one on the heap, where you can see the allocation. The same box lets you keep generators of different functions in one list.

Examples: [`generators.ed`](examples/generators.ed), [`err_recursion.ed`](examples/err_recursion.ed).

## 2. Resumable functions

```edax
resumable<u32> open_gate(...) {
    std::println("the winch starts");
    u32 half = await tick{ .at = 2, ... };       // stops here until it is ready
    ...
    return full;
}

mut auto gate = open_gate(...);
if (gate.poll(mut waker) is std::some(at)) { ... }       // none: it still waits
```

- `resumable<T>` as the return type allows `await` in the body. What can be awaited is anything with `std::option<U> poll(mut std::waker& w) mut`: `none` means "not yet". A resumable is one itself, so they can await each other.
- **Nothing runs by itself.** There is no hidden scheduler and no thread. Your loop polls, once a pass for example, and the function goes on from where it stopped.
- What isn't ready calls `w.wake()`. The poller can ask `w.take_wakes()` how often that happened.
- Polling again after it has finished panics. Destroying it while it waits is fine: what it holds is dropped.
- `std::boxed_awaitable<T>::make(f())` puts one on the heap, for a list of running tasks of different functions.

`await` outside a resumable function is `error[E4262]: 'await' is only allowed in a resumable function`.

Compare it with the alternative, a state machine written by hand: an enum, a `match`, and every local that matters moved into a struct. The resumable is that machine, made by the compiler from code that reads from top to bottom.

Examples: [`resumables.ed`](examples/resumables.ed), [`err_await.ed`](examples/err_await.ed).

## 3. Singletons

```edax
struct material_table { std::darray<std::string> names = default; u32 limit = 8; }

private singleton material_table materials = material_table{ .limit = 2 };

bool add_material(std::str name) { ... materials.names.push(...); ... }
```

- A `singleton` is declared at file or namespace level and made at run time **before `main`**, so its initializer may allocate or call any function. It is destroyed after `main`, in reverse order. The order of creation is the import order: a module comes after the modules it imports, which ends C++'s "static initialization order fiasco".
- With `private`, only the module's functions reach it. That is the usual form: the header shows functions, the state stays in the `.ed`.
- No `unsafe`, no lock, no `instance()`.

**The compiler knows who touches what.** For every function it works out which fields of which singletons it reads and writes, including everything it calls. A call is then checked like a use of those fields at that place:

```
error[E5022]: 'reload_everything' changes 'materials.names', which 'first' borrows
  = note: through reload_everything -> reload
```

`first` is a view into `materials.names`, and the call would clear that list two functions further down. In C++ this compiles and crashes later. Another field would have been fine: the check works by field.

The same holds across threads. A thread that runs a function holds the function's effects until it is joined, so two threads that write one field don't compile. When threads really share one, the singleton is a `std::mutex<T>`.

A singleton is a decision about design, too. A function that uses one has an input that its signature doesn't show. Keep them for what the program truly has one of: a registry, a log, the loading screen's data.

Examples: [`singletons.ed`](examples/singletons.ed), [`err_singletons.ed`](examples/err_singletons.ed).

---

## In the engine

"What is being loaded right now" is told from everywhere: the renderer, the world, a plugin. [`core/src/loading/report.ed`](https://github.com/Mich-Dich/Gluttony/blob/main/core/src/loading/report.ed) keeps it in one private singleton behind free functions, `loading::step(name, detail)` and `loading::progress(done, total, text)`, and nobody has to be handed a loading screen. The engine's whole state, in [`core/src/application.ed`](https://github.com/Mich-Dich/Gluttony/blob/main/core/src/application.ed), is built the same way, and plugins share it because they link the program that owns it.

Example: [`engine_loading_board.ed`](examples/engine_loading_board.ed).

---

## C++ → Edax at a glance

| C++ | Edax |
|---|---|
| an iterator class with `begin()`/`end()` | a `generator<T>` |
| `std::generator<T>`, `co_yield x;` | `generator<T>`, `yield x;` |
| `co_await x`, `co_return x` | `await x`, `return x;` |
| the coroutine frame on the heap | the state inline; `std::boxed_awaitable<T>` when you want the heap |
| `promise_type`, `await_suspend`, ... | one method: `poll(mut std::waker& w) mut` |
| a function-local static with `instance()` | `singleton T name;` |
| "who changes this while I hold a reference?" | `error[E5022]`, with the chain of calls |

---

## Your goal

`exercise.ed` has a game clock and a journal in one singleton. Write the gusts of a storm as a generator, the storm and a lighthouse as resumable functions, and the loop that polls them, so that the program prints:

```
gusts: 30 40 50 60 30
 0.0 s  the lamp is lit
 1.0 s  the lamp turns
 2.0 s  gust 30
 2.0 s  the lamp turns
 3.0 s  the lamp turns
 3.5 s  gust 40
 4.5 s  gust 50
 5.0 s  gust 60
 5.0 s  gust 30
done at 5.5 s, results 63
```

<details>
<summary>Hint 1: <code>gusts</code></summary>

Keep the pause in a `mut f64 pause = 2.0;` outside the loop and make it half a second shorter after each gust. The echo is a second `yield` in the same turn of the loop, with `.pause` left at its default.
</details>

<details>
<summary>Hint 2: <code>alarm</code> and waiting</summary>

`if (game.seconds >= until) { return std::some(game.seconds); }`, else `w.wake();` and `std::none`. In the resumables, `_ = await after(g.pause);` waits and drops the value.
</details>

<details>
<summary>Hint 3: the loop</summary>

Walk `tasks` by index, because a finished one is removed: on `std::some(r)` add `r` and `tasks.remove(i)`, on `std::none` go on with `i += 1`. After all of them, move the clock.
</details>

---

## Try this afterwards

1. Call `storm(4);` in `main` as a statement of its own. What does it print?
2. In `main`, write `f64 at = await after(1.0);`.
3. Poll a task once more after it returned `some`.
4. In `main`, take `std::str first = game.journal[0].as_str();` after the loop, call `say("the end")`, then print `first`.

<details>
<summary>Answers</summary>

1. Nothing. Calling a resumable only makes its state; no line of its body runs until it is polled.
2. `error[E4262]`: `main` is not resumable. Somebody has to poll, and in this program that is `main` itself.
3. A panic: the task was polled after it finished. That is why the loop removes it.
4. `error[E5022]`: `say` changes `game.journal`, which `first` borrows. `push` may move the whole list.
</details>

## Recap

- `yield` makes a stream from a loop; its state lives in the value, and recursion needs a visible box.
- `await` waits without blocking a thread. Your own loop polls.
- `singleton` is state by name, made before `main` in import order, with every conflicting use found at compile time.

That's the language course. Next comes the [standard-library track](../std/README.md), then the [engine track](../engine/README.md). The full reference is [`docs/design/`](../../docs/design/README.md), and [`ERRORS.md`](../ERRORS.md) collects the errors you met along the way.
