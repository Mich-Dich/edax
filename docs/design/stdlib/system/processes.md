# Processes

`std::process` starts other programs: a launcher starts the engine, a tool runs `git`. Loaded when a program names `std::process`. Linux (`posix_spawn`).

| Type | What it is |
|---|---|
| `command` | A program to start: name, arguments, working directory, where its output goes. A consuming builder: `spawn()`, `run()`, `replace()` |
| `child` | A started program: its id, `try_wait`, `wait`, `terminate`, `kill` |
| `exit_status` | How a program ended: `exited` and `code`, or the `signal` that ended it; `success()` |
| `completed` | What `run()` returns: the status and the captured `stdout` and `stderr` |
| `stream` | Where an output stream goes: `inherit`, `discard`, `capture` |
| `error` | `not_found`, `permission_denied`, `no_working_dir`, `other(errno)` |

## Rules

### Starting a program
```edax
mut std::process::child game = std::process::command::make("./engine")
    .arg("--log-level").arg("debug")
    .working_dir("/home/me/projects/vk_ray")
    .stdout(std::process::stream::discard)
    .spawn()?;
```
- A name without `/` is looked up in `PATH`; with one, it is a path (relative to the parent's working directory, not to `working_dir`).
- The child gets the parent's environment.
- `spawn()` returns at once. Output streams default to `inherit`; `capture` is only for `run()` and is discarded by `spawn()`.
- A missing working directory is `error::no_working_dir`, checked before the program starts.

### Running to the end
```edax
std::process::completed head = std::process::command::make("git").arg("rev-parse").arg("HEAD").working_dir(wiki).run()?;
if (head.status.success()) { std::println(head.stdout.as_str().trim()); }
```
`run()` waits for the program and captures both streams by default (read together, so a program that fills one pipe doesn't hang).

### Replacing the program
`command.replace()` runs the program in place of the current one (exec): the same process id, terminal and parent, so a shell that waits for the program goes on waiting. What was printed is flushed first. It returns only when it failed, with the error. A program that restarts itself after a rebuild uses it:
```edax
std::process::error e = std::process::command::make(exe.as_str()).arg("--page").arg("settings").replace();
```

### A child's lifetime
- `try_wait()` doesn't block: `none` while the program runs, its status once it ended (the same status on later calls).
- `wait()` blocks until it ends.
- `terminate()` sends SIGTERM, `kill()` SIGKILL; both return false when the program had already ended.
- **Destroying a `child` doesn't stop the program and doesn't wait for it**: a launcher's game outlives the launcher. A program that starts many children should `try_wait()` them now and then, so finished ones don't stay as zombies until it exits.

## Examples
`tests/action/run/std_process.ed`.
