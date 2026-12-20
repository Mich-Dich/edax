# Generators and Resumable Functions

> **Experimental:** generators, resumable functions and fibers are implemented but still change; code that uses them may need updates.

> **Implemented:** generators (rule 1) with `std::sequence<T>` and `std::boxed_generator<T>`; resumable functions
> (rule 2) with `std::awaitable<U>` and `std::boxed_awaitable<T>`; fibers (rule 3) with `std::raw::stack_switch` and `std::fiber`.
> Both are compiled from the mid-level IR
> ([EIR](../../../compiler/eir.md#generators), [resumable functions](../../../compiler/eir.md#resumable-functions)).

A **generator** produces a sequence of values, one per `yield`, and keeps its state between them. A **resumable function** can stop at an `await` and continue later. Both are ordinary values with a size known at compile time: they never allocate unless the program says so.

## Rules

### 1. Generators
```edax
generator<u32> evens(u32 limit) {
    for (u32 i : 0..limit) {
        if (i % 2 == 0) {
            yield i;
        }
    }
}

for (u32 n : evens(10)) {
    std::println(f"{n}");
}
```
- `generator<T>` as the return type makes the function a generator. `yield value;` hands out one value; reaching the end (or `return;`) ends the sequence.
- Calling it runs nothing: it returns a **value of an unnamed type** that holds the function's state (its parameters and the locals alive across a `yield`) inline. Like a lambda, it is stored with `auto` or passed to a template.
- The value is a stream: `next() mut` returns `std::option<T>`, and `for` walks it. It is a `std::sequence<T>`, the
  interface of anything read one value at a time:
  ```edax
  template<type T>
  interface sequence {
      std::option<T> next() mut;
  }
  ```
  so `mut std::sequence<u32>& s = g;` and a template taking `mut std::sequence<T>&` accept it (T is deduced).
- A generator with reference parameters or view captures is a **view** (see [Ownership](../memory/ownership-and-references.md)): it can't outlive what it borrows.
- `std::boxed_generator<T>::make(g)` erases the type and puts the state on the heap (one visible allocation), for storing generators of different functions in one container. The box is itself a `std::sequence<T>`; it takes any sequence of T, not only generators.
- A generator that calls itself needs a box: its state would contain itself. The error says so (E4261; a cycle through
  other generators is found when the program is compiled). A call whose value goes straight into a box is fine:
  ```edax
  generator<u32> walk(node& n) {
      yield n.value;
      for (node& c : n.children) {
          for (u32 v : std::boxed_generator<u32>::make(walk(c))) { yield v; }
      }
  }
  ```
- `yield` is a statement of the generator's own body (E4260 elsewhere, also in a lambda inside it). `return;` ends the
  sequence early; a generator returns no value.
- The value holds only what lives across a `yield` (with the parameters and the named variables), so a generator over a
  range is a few integers. A generator whose state holds the address of its own part (a loop over a list it made) can be
  moved before its first `next()` and after it has ended, not in between: resuming it somewhere else panics
  ("was moved after it started"), so a stale address is never followed.
- Its body is compiled from EIR: a construct EIR doesn't cover yet is reported there (E6001, naming it).

### 2. Resumable functions
```edax
resumable<texture> load_texture(std::filesystem::path p, mut io::reader& r) {
    std::darray<u8> bytes = await r.read_all(p);       // stops here until the read is done
    return texture::decode(bytes);
}
```
- `resumable<T>` as the return type, and `await x` where `x` implements `std::awaitable<U>`:
  ```edax
  interface awaitable<U> {
      std::option<U> poll(mut std::waker& w) mut;     // none: not ready; call w.wake() when it is
  }
  ```
- Like a generator, calling it returns a value holding its state inline, and it does nothing until polled. A `resumable<T>` value is itself an `awaitable<T>`.
- **No built-in executor.** The game loop, a thread pool or a script scheduler polls resumables. Nothing runs that the program didn't call.
- `await` is allowed only in resumable functions (E4262 elsewhere, also in a lambda inside one). It takes a
  `std::awaitable<U>` (a reference to one too, polled through its table), a resumable, and any other value with
  `std::option<U> poll(mut std::waker& w) mut` (as `for` takes any stream with `next()`). A place is polled where it is
  (it must be mutable); a temporary belongs to the `await` and is dropped after it. Its value is the payload of the
  first `some`.
- `std::boxed_awaitable<T>::make(r)` puts a resumable's state (or any awaitable of T) on the heap: a list of tasks of
  different functions, or a resumable function that awaits a call of itself
  (`u64 x = await std::boxed_awaitable<u64>::make(fib(n - 1));`).
- `std::waker` is a counter for now: what isn't ready calls `w.wake()`, and the poller asks `w.take_wakes()` how often
  that happened since it last looked. A scheduler with sleeping tasks will want a waker that carries a callback.
- The resumable value has `poll(mut std::waker& w) mut`, giving `std::option<T>` (it is a `std::awaitable<T>`): `none` while it waits, `some` of its
  result once it returns. Polling it again after that panics ("was polled after it finished"); destroying it while it
  waits drops what it holds, as for a generator. A resumable that calls itself is E4261.
- Locals that live across an `await` follow the same rules as captures of a stored lambda: a reference held across an `await` makes the resumable a view.

### 3. Fibers
Fibers (stackful tasks for job systems) are library code on one intrinsic:
- `std::raw::stack_switch(mut from, to)` (`unsafe`) saves the registers into `from` (a `std::raw::fiber_context`) and continues on `to`'s stack. `std::raw::stack_start(top, entry, argument)` makes the context of a fresh stack that runs `entry(argument)` when switched to; `entry` never returns. Stacks come from `std::fiber_stack`, with a guard page. The compiler adds the switch as a few lines of assembly (x86-64, AArch64, RISC-V 64) to programs that use it.
- Functions that may switch fibers are marked `@std::may_switch_fiber`; the compiler doesn't keep a `thread_local` address in a register across a call to them: a function that calls one gets each thread_local's address again at every use. The library's waits are marked (`std::fiber::suspend`, `resume`).
- `std::fiber` is the library on top (see [Threads](../../stdlib/concurrency/threads.md)).

## Rationale
- **State inline, size known:** C++ coroutines allocate their frame on the heap unless the optimizer removes it. In Edax the frame is part of the value, like a lambda's captures, so the cost is visible and usually zero.
- **Borrow rules for frames:** a generator that borrows is a view, so a frame can't outlive what it points to. That is the classic dangling-coroutine bug of C++.
- **No executor in the language:** engines schedule work their own way (per frame, per job system, per script). A built-in runtime would be a hidden cost and a second way to do it.
- **Generators replace iterator classes:** most hand-written iterators are a loop with a cursor. A generator is that loop, written once.
