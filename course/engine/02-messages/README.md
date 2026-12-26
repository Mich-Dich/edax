# Engine lesson 2: Scripts that talk

A boat touches a pier, the pier tells the office, the office pays. None of the three should need the others' source. Gluttony gives scripts four ways to reach each other, from loose to tight. The loose ones also work between Edax, C and C++ scripts.

**You will learn:** message types, `send` and `broadcast`, `on_contact`, methods that others call by name, `GLT::script::ref<T>`, and the board of an entity.

**You will build:** a harbour that pays for cargo until it is full (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py e2 --examples` checks them.

---

## 1. Messages

```edax
@GLT::script::message_type{ .name = "hit" }
struct hit { f32 damage = 0.0; std::ecs::entity by = std::ecs::entity::null(); }

ctx.send(other, hit{ .damage = 40.0, .by = ctx.self });      // to every script of that entity
ctx.broadcast(hit{ ... });                                   // to every script of the session

void on_message(mut GLT::script::context& ctx, GLT::script::message& m) mut override {
    if (m.as<hit>() is std::some(h)) { strength -= h.damage; }
}
```

- A message is **plain data**: numbers, bools, vectors, entities, and structs of them. A text or a list is a compile error at the `send`. That is what lets a C script read the same struct.
- It arrives **at the start of the next pass**. So no script is called while another one is in the middle of something, and it doesn't matter which of them runs first.
- `m.is("hit")` asks by name, `m.from` says who sent it.
- Give every message type at least one field.

## 2. Calls with an answer

```edax
@GLT::script::callable
void mend(mut GLT::script::context& ctx, mut GLT::script::call& c) mut {
    if (c.args_as<repair>() is std::some(r)) { ...; c.answer(repaired{ .hull = strength }); }
}

ctx.call(boat, "hull", "mend", repair{ .amount = 25.0 })     // std::option<message>: the reply
```

A call runs now and may answer. It names the script and the method as texts, so both are found when the game runs: `none` means that there was no such script, no such method, or no answer.

## 3. `ref<T>`: another script by its type

```edax
@GLT::script::editable
GLT::script::ref<hull> customer = default;

if (customer.get(mut ctx) is std::some(h)) { h.strength ... }
```

In the Inspector the field takes only entities that have the script `hull`. In code you get the script itself, with fields and methods checked by the compiler. It is the tightest tie: your file has to import the other class, and both have to be Edax.

## 4. The board

`ctx.set_value(e, "hull", value)` and `ctx.get_value<f64>(e, "hull")` read and write named values on an entity, for things that many want to look at and nobody wants to be told about, such as a health bar.

### Choosing one

| You want | Use |
|---|---|
| to say that something happened | `send`, `broadcast` |
| an answer, right now | `call` |
| to work closely with one Edax script | `ref<T>` |
| to show a number somewhere | the board |

Example: [`messages.ed`](examples/messages.ed).

---

## Your goal

`exercise.ed` has a boat, a pier and an office that pays 3 coins a crate until its room is full. The messages and `main` are written. Fill in the four methods, so that it prints:

```
4 crates landed for 12 coins
5 crates landed for 15 coins
6 crates landed for 3 coins
3 boats know the harbour is full
```

<details>
<summary>Hint 1: the boat and the pier</summary>

`on_contact` is called for both entities that touched, and also when they part: ask `c.began`. The pier's `on_message` first takes the `docked` out, with a `match` whose `std::none` arm returns.
</details>

<details>
<summary>Hint 2: <code>pay</code></summary>

It needs `@GLT::script::callable`. `b.crates.min(room - stored)` is what fits. Answer also when that is 0, or the pier can't tell a full harbour from a missing one.
</details>

---

## Try this afterwards

1. In `main`, run one pass instead of two after each `touch`. Which line changes?
2. Give `docked` a field `std::string cargo = default;`.
3. Call `"pays"` instead of `"pay"`.

<details>
<summary>Answers</summary>

1. The last: `0 boats know the harbour is full`. The third boat still lands in the extra pass after the loop, but the office's broadcast would need one more. Without the extra pass the third boat doesn't land either. Every message is one pass away.
2. The engine's own check, at your `send`: `a message is plain data`.
3. It builds, and every boat lands for 0 coins: the name is looked up while the game runs. That is the price of a call that works across languages.
</details>

## Recap

- Messages are plain structs known by name, delivered in the next pass.
- `call` asks and gets an answer, `ref<T>` gives the script itself, the board is for looking.

Next: [engine lesson 3](../03-input/README.md), input.
