# Std lesson 15: Events and state machines

Two small tools for "something happened" and "now we are in another state". Both are usually written by hand in C++, with the same bugs each time: a listener that is gone but still called, a handler that changes the list it is called from, a boolean per state that contradicts the next one. `std::event` and `std::fsm` have them solved once.

**You will learn:** `std::event::bus` with priorities, `stop` and follow-ups, `std::event::router` with inboxes, posters and requests, and `std::fsm::tracker`.

**You will build:** a lighthouse that reacts to fog (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py s15 --examples` checks them.

---

## 1. Push or pull

| | `std::event::bus<C>` | `std::event::router` |
|---|---|---|
| Delivery | calls the handlers at once | puts a copy into each subscriber's inbox |
| Reacting code runs | inside `send` | when the subscriber drains its inbox |
| Handlers can | change the event, stop it, post a follow-up | only read their own copy |
| Threads, plugins | one thread, one program | any thread, across plugins |
| Use for | rules in one place: armour before hull | parts that shouldn't know each other |

Any type that isn't a view can be an event, and only the exact type is delivered.

## 2. The bus

```edax
mut std::event::bus<boat> events = std::event::bus<boat>::make(std::event::bus_options{});
std::event::subscription armor = events.subscribe<hit>(std::event::subscribe_options{ .priority = 100 },
    [](mut hit& e, mut std::event::dispatch<boat>& d) -> std::event::flow { ... });
events.send(mut b, hit{ .damage = 80 });
```

- Handlers are stored, so they can't capture references (lesson 7). What they work on is the **context** `C`, which the sender passes and `d.context()` gives.
- A higher priority runs first. `flow::stop` ends the event, `flow::pass` hands it on.
- `d.post(sinking{})` is a follow-up: it is delivered after every handler of the current event, never in the middle.
- **The subscription is the handler's life.** Destroying it unsubscribes. Dropping it by accident means the handler never runs, so keep it, or give it up with `keep()`.

Example: [`bus.ed`](examples/bus.ed).

## 3. The router

```edax
mut std::event::inbox<loaded> files = events.subscribe<loaded>(std::event::inbox_options{});
std::event::poster out = events.poster();       // a value: clone it, move it into a thread
_ = out.post(loaded{ ... });                    // any thread, never waits
events.deliver();                               // the owner decides on the moment
for (loaded l : files) { ... }                  // the subscriber decides on its own
```

Two moments, both chosen: `deliver` at one point of the pass, and the drain where the subscriber is ready. Nothing reacts in the middle of other work, and the order of a pass doesn't depend on timing.

- An inbox has a capacity (1024). When it is full, newer events are dropped and counted in `dropped()`: a subscriber that sleeps can't block the others.
- **Requests.** "The window was resized" is a fact that any number may hear. "Save the game" is a task for exactly one. Mark its type `@std::event::request`: then `subscribe` is a compile error, and `claim` gives the one inbox, or an error when somebody has it. A request that nobody claimed is counted in `unclaimed()` and logged.

Examples: [`router.ed`](examples/router.ed), [`err_events.ed`](examples/err_events.ed).

## 4. State machines

```edax
enum winch : u8 { idle, hauling, jammed }
mut std::fsm::tracker<winch> w = std::fsm::tracker<winch>::make(winch::idle);

w.update(seconds);
match (w.current) {
    winch::idle => { if (load > 0.0) { w.go(winch::hauling); } },
    ...
}
if (w.entered(winch::jammed)) { ... }
```

The tracker holds the state, the one before, and the seconds spent in it. The rules stay in your `match`, where the compiler checks that no state was forgotten. `entered(s)` and `left(s)` are true in the step of the change only, which is where sounds and events belong.

When the states come from a file instead of an enum (an animation graph, say), `std::fsm::machine` runs transitions made of data, see [`docs/design/stdlib/fsm/fsm.md`](../../../docs/design/stdlib/fsm/fsm.md).

Example: [`states.ed`](examples/states.ed).

---

## In the engine

Plugins of Gluttony never call each other: they post on the engine's router. `plugin_reload_requested` and `quit_requested` in [`core/src/plugin_system/i_plugin.edh`](https://github.com/Mich-Dich/Gluttony/blob/main/core/src/plugin_system/i_plugin.edh) are requests that the engine claims and answers between two passes, when no plugin's code is running. An inbox also survives a hot reload cleanly: the router holds no code of the subscriber.

Example: [`engine_reload_requests.ed`](examples/engine_reload_requests.ed).

---

## C++ → Edax at a glance

| C++ | Edax |
|---|---|
| `boost::signals2::signal` + `scoped_connection` | `std::event::bus<C>` + `subscription` |
| `entt::dispatcher` with `enqueue`/`update` | `std::event::router` with `post`/`deliver` |
| a mutex around a queue of `std::variant` | an inbox for each type |
| a listener that is destroyed but still registered | the inbox or subscription unsubscribes itself |
| `if (isOpen && !isOpening && wasClosed)` | `std::fsm::tracker<door>` |

---

## Your goal

`exercise.ed` reports how far one can see, twice a second. `watch` turns the reports into requests, `lighthouse` answers them with a lamp that needs a second to warm up, and the ships hear about the lamp. Fill in the two `update` methods, so that it prints:

```
2.5 s: the ships see the lamp on
3.5 s: the ships see the lamp off
0 requests went nowhere, the lamp is off
```

<details>
<summary>Hint 1: two limits</summary>

What is wanted depends on what was wanted: `if (wanted) { r.metres < 2000 } else { r.metres < 1000 }`. With one limit for both, fog at the limit would switch the lamp on and off all night. This is called hysteresis.
</details>

<details>
<summary>Hint 2: the order in <code>lighthouse::update</code></summary>

First `state.update(seconds)`, so the time counts and the last change is forgotten. Then the requests, then `if (state.current == lamp::warming && state.time >= 1.0)`, and last the news with `state.entered(...)`.
</details>

---

## Try this afterwards

1. Write `events.subscribe<lamp_requested>(...)` for the ships.
2. Make a second lighthouse on the same router.
3. Remove the lighthouse and run the watch alone. What does `unclaimed()` say?
4. Post the reports from a thread of their own, with a `poster`. What else has to change?

<details>
<summary>Answers</summary>

1. `error[E4210]: 'lamp_requested' is a @std::event::request: exactly one inbox takes it, with claim<lamp_requested>()`.
2. A panic from the `expect` in `make`: `claim` returns an error, because the first one has the inbox. In a real program you would decide what the second does.
3. `2 requests went nowhere`: on, and later off.
4. Nothing in the subscribers. That is the point of the router: posting works from any thread, and `deliver` stays on the one that owns it.
</details>

## Recap

- A bus calls handlers now, in priority order, with a context. A router copies into inboxes, for threads and plugins.
- Facts are subscribed to, requests are claimed.
- `fsm::tracker` keeps state, time and change. The rules are your `match`.

Next: [std lesson 16](../16-serialize/README.md), serializers.
