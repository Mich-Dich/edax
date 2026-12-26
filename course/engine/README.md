# The engine track: writing a game for Gluttony

The third track of the course. [Gluttony](https://github.com/Mich-Dich/Gluttony) is a game engine written in Edax, and a game for it is Edax too: scripts on entities, input actions, meshes made by code, and plugins when a script isn't enough. These five lessons use the engine's **real modules**, the same ones a game links, so what you write here can go into a project as it is.

It assumes the language course up to lesson 9 and the std lessons on [reflection](../std/11-meta/README.md), [entity worlds](../std/14-entities/README.md) and [events](../std/15-events/README.md).

## Setting up

Put the engine's repository next to this one:

```
workspace/
  edax/
  Gluttony/
```

or say where it is with `--engine=<folder>` or the environment variable `GLT_ENGINE`. Then:

```
python3 course/check.py e1              # check your engine lesson 1
python3 course/check.py e1 --examples   # the lesson's examples
```

The first build of a lesson takes a few seconds: it compiles the parts of the engine that the program uses. To run one program yourself:

```
build/compiler/edaxc run --root=course/engine --out-dir=build/course/spinner -Dprogram=01-scripts/examples/spinner.ed app
```

Give each program an output folder of its own, as `check.py` does.

## The stage

The lessons run without a window, a graphics card or the editor. [`module/stage.edh`](module/stage.edh) is a small stand-in for the engine's loop: it makes a session's world, attaches scripts as the Inspector would, says that two things touched, holds keys down, and runs passes. Everything else is the engine's own code. In a real game you never see the stage: the engine does its part.

## Lessons

| # | Lesson | You build |
|---|---|---|
| e1 | [Scripts](01-scripts/README.md): `@GLT::script::behaviour`, hooks, editable and persistent fields, sleeping | a buoy and a lighthouse |
| e2 | [Scripts that talk](02-messages/README.md): messages, contacts, calls by name, `ref<T>`, the board | a harbour that pays for cargo |
| e3 | [Input](03-input/README.md): actions, mapping contexts, modifiers and triggers | a boat's helm |
| e4 | [Meshes from code](04-meshes/README.md): generators, parameters, seeds, `std::modeling` | a jetty |
| e5 | [A plugin](05-plugin/README.md): `plugin_info`, the session hooks, components and resources, the build | the boats' fuel |

After them, [`example/harbour`](../../example/harbour/README.md) is a whole project with these scripts and the jetty in it, ready to open in the editor.
