# Events

An **event** is a value that says something happened (or, for a request, asks for something). The code that sends it doesn't know who reacts. `std::event` has two dispatchers, split by where the reacting code lives:

| You need | Use | Who runs the reacting code |
|---|---|---|
| Handlers inside one program, in priority order, able to stop an event or post follow-ups | `std::event::bus<C>` (push) | The bus, on the sending thread, with the context `C` the sender passes |
| Events between threads, or between a program and its plugins | `std::event::router` (pull) | Each subscriber, when it drains its own `std::event::inbox<E>` |

`import std;` is enough; the module loads when a file names `std::event`.

## Rules

### Events
- **Any type that isn't a view** is an event: a struct, an enum, a number. An event may be kept for later (a queue, a follow-up, an inbox), so a view is an error at `send`, `enqueue`, `post` and `subscribe`: "an event may be kept for later, so it can't borrow; 'std::str' is a view".
- **Exact type only.** A family of events is a payload enum: subscribe to it and `match`.
- Events that go through a router reach every inbox of their type, maybe on another thread: they must be **`std::sendable`** and **copyable** (a copy type or `std::cloneable`). Both are compile errors at the call otherwise.

### The bus: `std::event::bus<C>`
```edax
mut std::event::bus<world> events = std::event::bus<world>::make(std::event::bus_options{});
std::event::subscription armor = events.subscribe<damage>(std::event::subscribe_options{ .priority = 100 },
    [](mut damage& e, mut std::event::dispatch<world>& d) -> std::event::flow {
        e.amount = std::saturating_sub(e.amount, d.context().armor);
        return std::event::flow::pass;
    });
_ = events.send(mut w, damage{ .amount = 30 });
```

| Call | Does |
|---|---|
| `bus<C>::make(options)` | A bus; `options.max_cascade` (10000): follow-ups per `send` before it panics (an event loop) |
| `subscribe<E>([options,] handler)` | `handler(mut E&, mut dispatch<C>&) -> flow` for every `E` from now on. Returns a `subscription`. `handler` is any callable of that shape (a lambda, a `std::function`); the bus keeps it behind one function table, so a send costs one indirect call per handler |
| `send<E>(mut ctx, event)` | Delivers now: handlers in priority order (higher first, equal ones in subscription order) until one returns `flow::stop`; then the follow-ups. Returns `stop` if a handler stopped it |
| `enqueue<E>(event)`, `dispatch_queued(mut ctx)` | Keeps the event; later sends everything kept, in order, each with its follow-ups. Returns how many |
| `subscriber_count<E>()` | Handlers still subscribed |
| `d.context()` | The context the sender passed: what handlers change. Handlers are stored, so they can't capture references; their state comes through here |
| `d.post(event)` | A follow-up: delivered after every handler of the current event ran (breadth first), before `send` returns |
| `d.unsubscribe_self()` | The running handler is removed after it returns |
| `subscribe_options{ .priority, .once }` | `once`: removed after its first call |

- **`std::event::subscription`**: destroying it unsubscribes, `cancel() move` does it now, `keep() move` gives it up (the handler stays as long as the bus). The subscription and the bus share only a flag, so either may be destroyed first.
- A bus is not part of its context: `state.events.send(mut state, e)` borrows `state` twice. Keep the bus beside its context.
- A bus stays on the thread that made it. Other threads and plugins use a router.

### The router: `std::event::router`
```edax
mut std::event::router events = std::event::router::make();
mut std::event::inbox<loaded> files = events.subscribe<loaded>(std::event::inbox_options{});   // the subscriber keeps it
std::event::poster to_main = events.poster();                    // a value: store it, clone it, move it to a thread

_ = to_main.post(loaded{ .bytes = 4 });                          // any thread, never waits
_ = events.deliver();                                            // on the router's thread, at a chosen point
for (loaded l : files) { ... }                                   // the subscriber drains its inbox when it chooses
```

| Call | Does |
|---|---|
| `router::make()` | A router |
| `subscribe<E>(inbox_options)` | An inbox for every `E` delivered from now on |
| `claim<E>(inbox_options)` | The one inbox of a `@std::event::request` type: `error(claim_error::claimed)` when another inbox has it, `error(claim_error::incompatible)` for another layout of `E` |
| `post<E>(event)`, `poster()` | Queue an event; a poster does the same from any thread (`post` returns `error(event)` once the router is gone) |
| `deliver()` | Hands everything queued to the inboxes of its type (copies for all but the last). Returns how many events |
| `subscriber_count<E>()`, `unclaimed()`, `rejected()` | Inboxes that still exist; requests delivered while nobody claimed them; events and inboxes refused for another layout |
| `inbox_options{ .capacity }` (1024) | Events kept until drained. A full inbox drops newer events and counts them (`inbox.dropped()`): a subscriber that doesn't drain never blocks the router |
| `inbox.next()` | The next event or `none` when there is none right now: `for (E e : inbox)` drains what arrived |
| `inbox.is_connected()` | False when the router refused it (another layout of `E`) |

- **Requests** (`@std::event::request` on the type): "do this", not "this happened". Exactly one inbox takes it, with `claim`; `subscribe` on a request type (and `claim` on another type) is a compile error. A request delivered while nobody claimed it is counted and logged as an error.
- **Destroying an inbox unsubscribes**: the router drops its end at the next `deliver`. What the inbox still holds is dropped with the subscriber's own code.
- **Identity**: an event type is known by its fully qualified name and its layout (`std::meta::type_id`, `std::meta::layout_hash`). A part of the program built against another layout of the type is refused (counted in `rejected()`), never misread.
- **Order**: events from one poster arrive in that poster's order. There is no order between posters.

### Plugins
The router is made for a program and its plugins (see [Dynamic libraries and plugins](../system/dynamic-libraries.md)):
- **It stores no subscriber code**: only the sending ends of inboxes. A plugin's inbox lives in the plugin's state and is drained by the plugin's code, so unloading a plugin leaves nothing of it in the router.
- **Queued events are copied and dropped with their poster's code.** Call `deliver()` before a poster's code goes away (before a plugin is unloaded or replaced); destroying the router delivers what is left.
- A plugin may define event types of its own; another part listens to them by importing the module that declares them.
- The router's own tables are `std::hash_map`s that a plugin's code (its copy of std) and the program's code both use. That works because every binary of a process hashes with the same seed (see [Core utilities](../core/utilities.md)).

## Rationale
- **Push inside a program, pull across plugins:** a pushed handler is code the dispatcher stores. Inside one program that is fine and allows priorities, `stop` and follow-ups. Across a plugin boundary it would leave plugin code in the program, and a handler couldn't reach its plugin's state (stored lambdas can't capture references). An inbox moves the data instead: the subscriber handles it with ordinary code and its own `this`.
- **One delivery point:** `deliver` is called where the program chooses (the start of a pass), so nothing reacts in the middle of other work, and the order of a pass doesn't depend on timing.
- **The context parameter on a bus:** what a handler can change is written in the bus's type instead of hidden in captures.
- **Follow-ups instead of nested sends:** a handler never sees a half-delivered event, and a loop is a clear panic instead of a stack overflow.
- **Requests are marked:** a notification may have no listener; a request that nobody takes is a bug, and two that take it is worse. `claim` and the count of unclaimed requests make both visible.

## Planned (not implemented yet)
From the draft ([32-events](../../drafts/32-events.md)): static delivery (`@std::event::on`, `deliver(mut target, e)`), `std::event::signal<E, C>`, `std::event::broadcast<E>` with inboxes per thread, a bus without a context (`bus<void>`), `bus.inbound()` (use a router), `describe()` and tracing, `@std::must_use` on `subscribe`, a `when_full` choice other than dropping the newest event.
