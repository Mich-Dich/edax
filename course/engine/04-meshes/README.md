# Engine lesson 4: Meshes from code

Twenty jetties of different lengths are twenty models, or one function. In Gluttony a **generator** is a struct whose fields are the parameters and whose `build` makes the geometry. An artist sets the fields in the editor and sees the mesh change. The game sets them too, for a jetty as long as this bay needs it.

**You will learn:** `@GLT::procmesh::generator`, parameters, the build context with its seed and its limits, and the basics of `std::modeling`.

**You will build:** a jetty of planks and posts (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py e4 --examples` checks them.

---

## 1. A generator

```edax
@GLT::procmesh::generator{ .name = "crate", .description = "A wooden crate" }
struct crate {
    @GLT::procmesh::parameter{ .min = 0.2, .max = 3.0, .tooltip = "Its edge (m)" }
    f32 size = 1.0;
    bool lid = true;

    std::modeling::geometry build(mut GLT::procmesh::context& ctx) { ... }
}
```

Every field is a parameter. `@parameter` adds a range and a tooltip, nothing more. An asset (`.gpmesh`) names the generator and the values that differ from the defaults:

```yaml
generator: crate
seed: 7
parameters:
  size: 1.5
```

## 2. Geometry

`std::modeling::geometry` is points, faces and named attributes on them. It is made to be worked on; the engine turns it into triangles for the GPU at the end.

| | |
|---|---|
| `std::modeling::box(size)`, `grid`, `tube`, `cone`, `circle` | shapes around the origin |
| `std::modeling::transform(mut g, matrix, group)` | moves, turns and scales; `""` means all of it |
| `g.append(other)` | puts another geometry into this one |
| `std::modeling::group_by_normal(mut g, "top", up, degrees)` | names the faces that look that way |
| `std::modeling::delete_primitives(mut g, "top")` | removes a group |
| `g.point_count()`, `g.primitive_count()`, `g.bounds()` | |

The pattern of nearly every generator: make a part at the origin, move it to its place, append it.

## 3. The context

- **Random numbers come from the seed.** `ctx.random("planks")` is a stream with a name. The same seed gives the same mesh on every machine and in every build. Because each use has a stream of its own, adding a second one later doesn't change the first.
- **Loops ask for permission.** `if (!ctx.check(1)) { return g; }` counts a step. It says false when the build has gone over its limit, or when the editor doesn't need it any more because a slider has moved on. A parameter typed as 1000000 then costs a moment, not the editor.
- **`ctx.fail("why")`** is for parameters that make no sense. The editor shows the text.
- `ctx.mark("posts")` notes the time since the last mark, for the build's timings.

Example: [`crate.ed`](examples/crate.ed).

---

## Your goal

Write the `build` of `jetty` in `exercise.ed` as the comments describe it, so that it prints:

```
plain: 18 blocks, from -3.0 to 0.0 m, 5.9 m long
long, with posts to hold on to: 36 blocks, from -3.0 to 1.0 m, 12.0 m long
too short: jetty: a jetty of 0.5 m is no jetty
the same seed, the same planks: true; another seed: false
```

<details>
<summary>Hint 1: heights</summary>

`block` takes the middle. A plank whose top is at 0 and that is 0.1 thick has its middle at `y = -0.05`. A post that is `tall` high and ends at `top` has its middle at `top - tall * 0.5`.
</details>

<details>
<summary>Hint 2: the planks' widths</summary>

Take the stream once, before the loop: `mut std::math::random wear = ctx.random("planks");`, then `width + wear.range(-0.1, 0.1)` for each plank. Inside the loop, every plank would get the first number of a new stream.
</details>

---

## Try this afterwards

1. Move `ctx.random("planks")` into the loop. Which of the printed lines notices?
2. Set the length to 1000000 in `main`.
3. Group the planks' top faces with `group_by_normal` and count them.

<details>
<summary>Answers</summary>

1. None of them, and that is why it is worth knowing: all planks are equally wide now, but still different from seed to seed.
2. The build stops at its limit: `jetty: stopped after 10.0 s (the limit is 10.0 s)`. Without `ctx.check` it would go on until the memory is full.
3. One a plank, plus one a post: a post's top looks up as well. Give the planks a group of their own before you append the posts.
</details>

## Recap

- A generator is a struct: fields are parameters, `build` makes the geometry.
- Seeds and named streams make results repeatable; `ctx.check` keeps a build interruptible.

Next: [engine lesson 5](../05-plugin/README.md), a plugin.
