# Engine lesson 3: Input

`if (key_down(W))` in a script works until someone wants another key, or a menu opens and Space both confirms and jumps. Gluttony puts two things between the key and your code, as Unreal's enhanced input does. An **action** is what the player does ("drive"). A **mapping context** says which keys do it right now.

**You will learn:** input actions and their value types, mapping contexts with modifiers and triggers, priorities, and reading actions in a script.

**You will build:** a boat's helm and its key mapping (`exercise.ed` and `exercise.gmapping`).

Examples are in [`examples/`](examples); `python3 course/check.py e3 --examples` checks them.

---

## 1. Actions

An action is a value and has a path, like any asset: `boat/drive.gaction`.

| `value_type` | Is |
|---|---|
| `digital` | on or off |
| `axis1`, `axis2`, `axis3` | one, two or three numbers |

`accumulation::add` sums what its keys give, so W and D together are a diagonal. `highest` takes the strongest.

## 2. Mapping contexts

```
map "Back" {
    key = s;
    action = "boat/drive.gaction";
    modifier = swizzle(order = yxz);
    modifier = negate;
}
```

A key alone gives 1 on x. **Modifiers** change that value, from top to bottom: `swizzle(order = yxz)` puts it on y, `negate` turns it around, so S is (0, -1). Four keys push one action, each its own way, and your code reads one vector.

**Triggers** decide when an action fires: `pressed`, `released`, `hold(seconds = 0.5)`, `tap`, `pulse`, `chord`. Without one it fires as long as the key is down. `hold(seconds = 0.5, once = true)` fires one time.

A mapping with a name ("Back") is the player's to change in the settings.

In the editor you make both kinds of file in windows of their own (Content › New). Here they are texts, so you can see what is in them.

## 3. Contexts have priorities

A player has the contexts that a script turned on:

```edax
mut GLT::input::players& players = ctx.world.resource_mut<GLT::input::players>();
players.add_context(0, "boat.gmapping", 0);
players.add_context(0, "menu.gmapping", 10);         // above the boat: it takes the keys it maps
```

While the menu's context is on, Space confirms and the horn stays silent, and neither script knows about the other. Turn a context on in `on_start` and off in `on_stop`.

## 4. Reading actions

| | |
|---|---|
| `players.value(who, "boat/drive.gaction")` | the value, zero when nothing pushes it |
| `players.triggered(who, path)` | it fires in this pass |
| `players.happened(who, path, GLT::input::action_event::started)` | one of started, ongoing, triggered, completed, canceled |

`who` is the player, 0 for the first. `GLT::input::player_of(ctx.world, ctx.self)` finds the one that controls an entity.

Example: [`actions.ed`](examples/actions.ed) with [`boat.gmapping`](examples/boat.gmapping).

---

## Your goal

The helm goes ahead with W, and that is all. Complete the mapping in `exercise.gmapping` and the script in `exercise.ed`, so that it prints:

```
ahead: (8.0, 0.0)
  toot
turned: (8.0, 4.0)
  anchor down
at anchor: (8.0, 4.0)
```

<details>
<summary>Hint 1: the mapping</summary>

D is a plain key, A the same with `negate`. Space has `trigger = pressed;`. For the anchor, F with `trigger = hold(seconds = 0.5, once = true);`: without `once` it fires again in every pass, and the anchor goes up and down like a yo-yo.
</details>

<details>
<summary>Hint 2: the script</summary>

`drive.x` is the rudder, `drive.y` the throttle. `heading += drive.x * 90.0 * seconds;`. The horn and the anchor are `players.triggered(0, ...)`.
</details>

---

## Try this afterwards

1. Misspell a modifier: `modifier = swizle(order = yxz);`.
2. Play W and S together for ten passes.
3. Change `accumulate` of the drive action to `highest` and hold W and D.

<details>
<summary>Answers</summary>

1. The mapping isn't read, and the program tells you the line: `'swizle' is no modifier (negate, swizzle, scale, dead_zone)`.
2. The boat stays where it is: the two add up to zero.
3. Still a diagonal: `highest` compares each axis on its own, and W and D push different ones.
</details>

## Recap

- Scripts read actions, contexts map keys, players can change them.
- Modifiers shape a value, triggers decide on the moment, priorities decide who gets a key.

Next: [engine lesson 4](../04-meshes/README.md), meshes from code.
