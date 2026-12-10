# State machines

A **state machine** is a value that is in one of a few states and changes state by rules. `std::fsm` has two, split by where the states come from:

| The states come from | Use | Decisions |
|---|---|---|
| Data: an asset, a file, a tool (an animation graph, an AI's behaviour, a door) | `std::fsm::machine` | Its transitions, checked on an array of values |
| Code: an enum of the program | `std::fsm::tracker<S>` | The program's own `match` |

`import std;` is enough; the module loads when a file names `std::fsm`.

## Rules

### A machine made from data: `std::fsm::machine`
```edax
mut std::darray<std::fsm::transition> ts = default;
mut std::fsm::transition push = std::fsm::transition{ .from = 0, .to = 1, .consumes = std::darray<u32>::from([0]) };
push.conditions.push(std::fsm::condition{ .value = 0 });                     // value 0 is set
ts.push(move push);
ts.push(std::fsm::transition{ .from = 1, .to = 2, .exit_time = 1.0 });       // when state 1 has run through
std::fsm::machine door = std::fsm::machine::make(3, 1, move ts).expect("valid");
```
- **States and values are indices.** A machine has `state_count()` states and reads `value_count()` values: numbers, flags (0 or 1) and triggers (set until a transition consumes them) alike. Names belong to the data the machine was made from; the program binds them once (below).
- **A transition** goes `from` a state (or from any state but its target, `from = -1`) `to` another when every **condition** holds (`is_set`, `is_not_set`, `greater`, `less`, `at_least`, `at_most` against `than`). It may also wait for an **exit time** (the state's progress, 0 to 1) or an **event** of the step. `consumes` lists the values set to 0 when it is taken; `duration` is the user's (how long a blend takes).
- **`make` checks** every state and value a transition names, and refuses a machine without states.
- **Order is priority.** The transitions from the state are tried in the order given, then the ones from any state.
- **Two moments of a step.** `choose_now(state, values)` is for before the state moves: only transitions without an exit time and without an event, so a change of values takes effect in the same step. `choose(state, values, step, events)` is for after: all transitions, with the state's progress before and after (`std::fsm::step`) and the events of the step. `reached(at, step)` is the exit-time rule: a looping state must cross `at` in the step (also around its end); a one-shot state only has to be at or past it.
- **`take(t, values)`** returns the state transition `t` leads to and clears the values it consumes.
- **A machine is read-only once made** (`std::sendable`, `std::shareable`): one machine serves every runner and every thread. A runner is just the current state's index and its progress, kept by the user.

### A machine in code: `std::fsm::tracker<S>`
```edax
enum door : u8 { closed, opening, open }
mut std::fsm::tracker<door> d = std::fsm::tracker<door>::make(door::closed);
d.update(dt);                                          // every step: time in the state, `changed` cleared
match (d.current) {
    door::closed => if (pushed) { d.go(door::opening); },
    door::opening => if (d.time > 1.0) { d.go(door::open); },
    door::open => {},
}
if (d.entered(door::open)) { play_creak(); }
```
- `S` is a payload-free enum. The tracker keeps `current`, `previous`, `time` (seconds in `current`) and `changed` (entered in this step); `entered(s)` and `left(s)` ask about this step.
- The decisions are the program's own code: a `match` is checked for every state by the compiler.

### Names bound to enums
- `std::fsm::bind_names<S>(names)` gives, for each name of a data machine (its states, values or events), the alternative of `S` with that name, or none.
- `std::fsm::indices_of<S>(names)` gives, for each alternative of `S` in declaration order, its index in `names`, or -1.
- Both run once, where data and program meet (when an asset is loaded); after that only indices and enums are used, nothing is looked up by name.

## Rationale
- **Data machines are indices** because they are run many times (every creature, every frame) and shared between threads: no strings, no allocation in a step, nothing mutable in the machine.
- **Two moments** because transitions on values should not wait a step, and transitions on exit times and events can only be decided once the state moved.
- **The tracker doesn't hold rules.** Rules in code are code: a `match` over an enum is checked for every state, and closures stored as rules would hide them.
- **Binding by name once** keeps tools free to name things and the program free of names: a renamed state is reported where the data is loaded, not found wrong while the game runs.
