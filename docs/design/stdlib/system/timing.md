# Where a pass goes: `std::timing`

A program that runs in passes (frames) on several threads wants to know, cheaply and all the time, where each thread's pass went: what it worked on and what it waited for. `std::timing` keeps one small summary per thread.

`import std;` is enough; the module loads when a file names `std::timing`.

## Rules
```edax
mut std::timing::lane_timer timer = std::timing::lane_timer::make("Main");
timer.enter("update");
...
timer.leave();
timer.enter_wait("wait for the renderer");
...
timer.leave();
board->publish(timer.finish());              // once per pass
```
- **A lane** is one thread's newest pass: its `name`, its `parts` in the order they first came, how long the pass took (`ms`) and how many passes it has had. The parts add up to the pass; what no part names is the rest.
- **A part** has a name, its own time in ms (parts entered inside it are theirs) and whether the thread waited then.
- **`lane_timer`** measures one thread: `enter(part)` and `enter_wait(part)` open a part, `leave()` ends the one entered last (they nest), `finish()` returns the pass and starts the next.
- **`board`** holds the newest pass of every lane by name. It is shared (`std::shared_ptr`) and thread-safe: threads `publish`, a tool reads `lanes()`.
- **`working_ms(lane)`** and **`waiting_ms(lane)`** add up a lane's work and waits.
- **Lanes without a thread:** anything that has a time per pass can be a lane. A renderer publishes its GPU passes as one.

## Rationale
- **Beside `std::trace`, not instead of it:** tracing records every zone for a profiler and is switched on to look closely. This is a handful of numbers per pass that stays on, so a statistics overlay always has them.
- **Work and waits apart:** "the main thread took 16 ms" says nothing until it is known that 12 of them were waiting for the GPU.
