# Engine lesson 1: Scripts

A script is a class that the engine makes an object of for an entity and calls at the right moments. If you know Unity's `MonoBehaviour`, you know the shape. What is different is under the hood: reflection finds your classes and their fields while compiling, so there is no registration macro and no generated file.

**You will learn:** `@GLT::script::behaviour`, the hooks of `GLT::script::script`, `@editable` and `@persist`, the script context, and sleeping.

**You will build:** a buoy that bobs and a lighthouse that flashes (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py e1 --examples` checks them.

---

## 1. A script

```edax
@GLT::script::behaviour
class spinner : GLT::script::script {
    @GLT::script::editable{ .min = 0.0, .max = 6.0, .tooltip = "Turns a second" }
    f32 speed = 0.5;
    @GLT::script::persist
    f32 turned = 0.0;

    void on_update(mut GLT::script::context& ctx, f32 seconds) mut override {
        turned += speed * seconds;
        ctx.set_rotation(ctx.self, std::math::quat::rotation_y(std::math::deg(turned * 360.0)));
    }
}
```

The game's plugin calls `GLT::script::register_all(...)` once. It goes over every type with `@behaviour` that the program knows (`std::meta::types_with`, [std lesson 11](../../std/11-meta/README.md)), and the class appears in the Inspector under its name.

### Hooks

All have an empty default, so write only the ones you need:

| Hook | Called |
|---|---|
| `on_start(ctx)` | when the instance is made; after a hot reload too, then `ctx.reloaded` is true |
| `on_update(ctx, seconds)` | in every pass while the game runs |
| `on_contact(ctx, contact)` | when the entity begins or stops touching another |
| `on_message(ctx, message)` | when another script sent something ([lesson 2](../02-messages/README.md)) |
| `on_stop(ctx)` | when it goes: detached, disabled, the session's end, or before a reload |

The editor's own world runs no scripts. They run in Play and in the game.

## 2. Three kinds of field

| Field | Inspector | Saved with the entity | After a hot reload |
|---|---|---|---|
| `@GLT::script::editable` | shown, with its range and tooltip | yes | kept |
| `@GLT::script::persist` | no | no | kept |
| neither | no | no | the class's default again |

**Hot reload is the reason for the second kind.** While the editor runs, it builds your code again whenever a file changes, and swaps the plugin, also in the middle of Play. The old objects can't stay, because their code is gone. So the engine keeps the marked fields and gives them to the new objects. Mark what the player would notice: the fuel left, the angle of a lamp. Leave out what can be worked out again.

Examples: [`spinner.ed`](examples/spinner.ed), [`reload.ed`](examples/reload.ed).

## 3. The context

`ctx` is valid during the hook only, which the language guarantees: it is a view, so it can't be kept.

| | |
|---|---|
| `ctx.self`, `ctx.world` | the entity, and the whole [entity world](../../std/14-entities/README.md) |
| `ctx.elapsed` | simulated seconds since the session began: use it instead of adding up on your own |
| `ctx.position(e)`, `set_position`, `rotation`, `set_rotation` | in the world, whatever the parents are |
| `ctx.find(name)` | the first entity of that name |
| `ctx.sleep()`, `sleep_for(seconds)`, `ctx.wake(e)` | no `on_update` for a while; messages and contacts still arrive |
| `ctx.destroy(e)` | at the end of the pass |

A script that has nothing to do should sleep. A hundred lamps that wait cost nothing then.

---

## Unity → Gluttony at a glance

| Unity | Gluttony |
|---|---|
| `class Spin : MonoBehaviour` | `@GLT::script::behaviour class spin : GLT::script::script` |
| `[SerializeField]`, `[Range(0, 6)]` | `@GLT::script::editable{ .min = 0.0, .max = 6.0 }` |
| `void Update()` with `Time.deltaTime` | `on_update(ctx, seconds)` |
| `OnCollisionEnter`, `OnCollisionExit` | `on_contact`, with `contact.began` |
| `transform.position` | `ctx.position(ctx.self)` |
| a domain reload that loses private state | `@GLT::script::persist` |

---

## Your goal

Write the classes `buoy` and `lighthouse` in `exercise.ed` as its comments describe them, so that it prints:

```
2 script classes
   1 s  flash
   1 s  the buoy is at 3.0
   2 s  flash
   2 s  the buoy is at 2.0
   3 s  the buoy is at 1.0
   6 s  flash
   7 s  flash
the lamp goes out
```

<details>
<summary>Hint 1: <code>buoy</code></summary>

`on_start` remembers `ctx.position(ctx.self).y` in a `@GLT::script::persist` field, but only when `ctx.reloaded` is false: after a reload the buoy may be on top of a wave. `on_update` computes the height from `ctx.elapsed`, a `f64`, so `cast::round<f32>(ctx.elapsed)`.
</details>

<details>
<summary>Hint 2: <code>lighthouse</code></summary>

Count the flashes in a plain field. When the count has reached `flashes`, set it to 0, call `ctx.sleep_for(dark)` and return.
</details>

---

## Try this afterwards

1. Forget `@GLT::script::behaviour` on `buoy`.
2. Name the field in `main`'s `s.set(marker, "buoy", "height", ...)` wrongly.
3. Write `on_updated` instead of `on_update`, with `override`.

<details>
<summary>Answers</summary>

1. It builds, and the first line says `1 script classes`: nothing asked for the class, so nothing found it.
2. A panic with your name for it. In the editor this can't happen, since the Inspector only shows fields that exist.
3. `error[E3043]`: it is marked `override` but overrides nothing. In Unity a misspelled `Update` is a method that is never called.
</details>

## Recap

- A script is a class with `@behaviour`; reflection registers it.
- `@editable` is for people, `@persist` is for reloads, the rest starts again.
- The context is all a hook needs, and only for the hook.

Next: [engine lesson 2](../02-messages/README.md), scripts that talk to each other.
