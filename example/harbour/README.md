# Harbour: a small game project for Gluttony

A project folder as the launcher and the editor of [Gluttony](https://github.com/Mich-Dich/Gluttony) know it, with game code in Edax. It is what the [engine track](../../course/engine/README.md) of the course leads to: the same buoy, lighthouse and jetty, in the form a game has.

| Path | What it is |
|---|---|
| `project.edp` | the name and the plugins the project runs |
| `content/mesh/jetty.gpmesh` | an asset: the generator `jetty` with its seed and parameters |
| `code/build.ed` | builds `code/src` into one plugin, `build/plugin/game.so` |
| `code/src/plugin.ed` | the plugin's entry: registers every script class and mesh generator |
| `code/src/scripts.edh` | imports every module of `src/` (the editor writes it) |
| `code/src/buoy`, `lighthouse` | two scripts |
| `code/src/jetty` | a mesh generator |

`plugin.ed` and `build.ed` are the files the editor makes with a project's first script.

## Building it

The code needs the engine's headers. With the two repositories next to each other nothing has to be said, otherwise pass the folder:

```
build/compiler/edaxc build --root=example/harbour/code
build/compiler/edaxc build --root=example/harbour/code -Dengine=/path/to/Gluttony/core
```

The editor does this by itself: it builds the code when it opens the project and again after every change, and reloads the plugin while the game runs.

## Opening it

Start the engine with the absolute path of the project, or add `project.edp` in the launcher:

```
Gluttony/build/engine/debug/engine "$PWD/example/harbour/project.edp"
```

The project has no world yet, so you begin with an empty one. Things to try:

1. Double-click `mesh/jetty.gpmesh` in Content. Its window shows the jetty beside its parameters: make it longer.
2. Add an entity with a sphere, then Scripts › Add script › `buoy`. Press Play: it bobs.
3. Add `lighthouse` to an entity with a spot light under it.
4. Change `6.0` in `code/src/lighthouse.ed` to `12.0` and save while Play runs. The code is built and reloaded, and the lamp turns twice as fast from the same angle, because `angle` is a `@GLT::script::persist` field.
