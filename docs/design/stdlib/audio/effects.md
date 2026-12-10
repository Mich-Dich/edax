# Effects: `std::audio::effect`

An effect changes interleaved samples in place, a block at a time. Effects run in a mixer's bus chains (see [mixer](mixer.md)) or in a stream's own function. Every effect allocates in `prepare` only. Its `process` never waits and never allocates, so it is safe on the audio thread.

## Rules

### The interface
```edax
interface effect : std::sendable {
    void prepare(u32 rate, u32 channels, u32 frames) mut;           // allocates: not on the audio thread
    void process(std::span<mut f32> samples, block_info b) mut;     // in place, b.frames frames of b.channels
    void reset() mut;                                               // forgets tails and delay lines
    bool set(usize index, f32 value, u32 frames) mut;               // a control, over `frames` samples
    u32 latency() { return 0; }                                     // look-ahead frames
}
```
- **Controls** are fields of type `std::audio::parameter` marked `@std::audio::control{ .min, .max, .unit, .logarithmic }`. They are numbered in field order.
- `controls(effect)` lists them as `control_info` (name, unit, range, whether a slider should be logarithmic, current target), so a tool gets sliders without writing anything per effect.
- `control_index<E>(name)` is a control's number. It panics for a name the effect doesn't have.
- `set_control(mut effect, index, value, frames)` clamps `value` to the range and moves the control there over `frames` samples. Every effect's `set` is that one line. The fields are found by reflection.
- `parameter`: `of(start)`, `to(goal, frames)`, `next()` (this sample's value, then one step), `skip(frames)`, `moving()`. Controls that change a filter's coefficients are followed in steps of 16 frames.
- **A new effect** is a struct or class with `parameter` fields marked `@std::audio::control`, plus the five methods. It goes into a mixer like the built-in ones.

### In the box
| Effect | Controls | Notes |
|---|---|---|
| `gain` | `decibels` | |
| `panner` | `pan` (a balance), `width` (0 mono, 1 as is, 2 wider) | Stereo only; other channel counts pass unchanged |
| `biquad` | `frequency`, `q`, `decibels`; `shape` (`low_pass`, `high_pass`, `band_pass`, `notch`, `peak`, `low_shelf`, `high_shelf`, `all_pass`) | The Audio EQ Cookbook's filters, in transposed direct form II with `f64` state. `response(hertz, rate)` gives the gain at a frequency, for tests and for drawing the curve |
| `three_band` | `low`, `mid`, `high` (dB); `low_crossover`, `high_crossover` | Linkwitz-Riley crossovers, and the low band goes through the high crossover's all-pass. With equal gains the output is flat (within 0.05 dB, measured). This is what a wall or a door does to a sound |
| `delay` | `time`, `feedback`, `mix`, `damping` (a low pass in the feedback) | `longest` (2 s by default) sets the line's length. `time` is read between samples, so moving it bends the pitch like a tape delay |
| `chorus` | `speed`, `depth` and `center` (ms), `feedback`, `mix` | Each channel's movement is a quarter turn after the previous one's |
| `reverb` | `size`, `pre_delay`, `decay_low`, `decay_mid`, `decay_high`, `low_crossover`, `high_crossover`, `early`, `mix`, `width` | See below |
| `compressor` | `threshold`, `ratio`, `attack`, `release`, `knee`, `makeup` | A feed-forward compressor driven by the peak of all channels, which are turned down together. `curve(db)` gives the static curve |
| `limiter` | `ceiling`, `release` | See below |
| `distortion` | `drive`, `tone` (a low pass), `output`, `mix`; `shape` (`soft`: tanh, `hard`: clipped, `fold`) | Engines, radios (a band pass before it), broken speakers |
| `convolution` | `mix`, `decibels` | See below |

`mix` is always a crossfade: 0 is only the input, 1 is only the effect.

- **The reverb.**
  - Structure: early reflections (8 taps after `pre_delay`, alternating left and right), then a feedback delay network of 8 lines mixed by a Hadamard matrix.
  - Decay per band: each line has a low shelf and a high shelf whose gains make each band die away in its own `decay_*` time (to -60 dB). A measured room, or a room the program computed (A6), can drive it.
  - Measured with a Schroeder integral: asked for 2.5 / 1.0 / 0.4 s, it decays in 2.49 / 1.00 / 0.42 s.
  - `size` scales the lines' lengths. A change of size is heard as a jump, so set it before playing.
- **The limiter** looks 1.5 ms ahead (that is its `latency()`).
  - Each frame's gain is the smallest that any frame in the window needs. The gain lets go no faster than `release`, and it is averaged over the window.
  - So no sample ever goes over `ceiling`, and peaks are turned down before they arrive instead of being clipped.
  - A quiet sound passes unchanged, just later by the latency. On the master bus, the mix never clips.
- **Convolution** applies an impulse response (a `sound`) by partitioned FFT convolution on two levels.
  - The response's first 3968 frames run on the audio thread in blocks of 128 frames, which is the latency.
  - The rest runs in blocks of 2048 frames on a worker thread of the effect. Each block is handed over as soon as its input is in and is played one block later, so no audio block costs more than another.
  - When the worker hasn't started a block by the time it is needed, the audio thread computes it itself. That happens in offline renders, which run faster than the worker polls, so they give the same samples as playing does.
  - Channels: a mono response is used for every channel; otherwise channel c uses the response's channel c.
  - The response is resampled to the stream's rate in `prepare`.
  - To change the response while playing, replace the effect in the mixer, crossfaded.

### Costs
Measured in a release build for the baseline x86-64 CPU (SSE2), for 48 kHz stereo, as the extra cost of one effect on a mixer bus:
- Single effects:
  - biquad: about 0.03 %; limiter: 0.04 %; delay: 0.05 %;
  - chorus and distortion: about 0.08 %; compressor: 0.10 %;
  - three bands: 0.11 %; reverb: 0.15 %;
  - convolution with a 2 s stereo response: 1.7 % on the audio thread, the late part on its worker.
- A chain of five (peak EQ, compressor, chorus, delay, then a reverb or three bands) on each of ten buses, with the mixing: about 4.5 % (with the reverb) and 4.1 % (with three bands) of a core.

Where the time went:
- The reverb's 8 lines run as the lanes of one `f32x8`: their shelves, the Hadamard mix (three steps of shuffles) and the outputs. It reads the lines with gathers, in runs that no ring wraps inside, so they need no checks.
- Three bands run both channels of a stereo stream as the two lanes of `f64x2`.
- Delay, chorus, compressor and limiter work out what depends only on their controls once per step while those don't move.
- The chorus truncates instead of calling `floor`, which is a library call on the baseline CPU.

## Example
```edax
// a muffle for underwater, opened up over half a second when the player surfaces
mut std::audio::mixer mix = std::audio::mixer::open(audio, std::audio::stream_options{}, std::audio::mixer_options{})?;
std::audio::bus world = mix.add_bus(std::audio::bus::master());
std::audio::effect_id muffle = mix.add_effect(world,
    std::unique_ptr<std::audio::biquad>::make(std::audio::biquad::make(std::audio::filter_shape::low_pass, 600.0, 0.707, 0.0)));
_ = mix.add_effect(world, std::unique_ptr<std::audio::reverb>::make(std::audio::reverb::make(1.2, 0.2)));
_ = mix.add_effect(std::audio::bus::master(), std::unique_ptr<std::audio::limiter>::make(std::audio::limiter::make(-1.0)));
// later
mix.set_control(muffle, std::audio::control_index<std::audio::biquad>("frequency"), 20000.0, 0.5, std::none);

// in a stream's function of its own
mut std::audio::delay echo = std::audio::delay::make(0.3, 0.4, 0.3);
echo.prepare(48000, 2, 256);
// ... audio.open_output(options, [mut move echo](std::span<mut f32> s, std::audio::block_info b) { ...; echo.process(s, b); })
```
`tests/action/run/std_audio_effects.ed` checks every effect offline, with the heap banned, against measured curves:
- each biquad shape within 0.05 dB of its response;
- the three bands flat, and a wall's curve;
- the echoes' taps and the chorus's delay;
- the reverb's decay per band;
- the compressor on its static curve;
- the limiter's ceiling and its transparency;
- the distortion's harmonics;
- convolution against direct convolution;
- controls by reflection.

`std_audio_mixer.ed` checks effects in bus chains. `example/audio.ed --mix` uses a reverb, an echo, ducking and a limiter.

## Rationale
- **An interface, and the mixer holds `std::unique_ptr<effect>`.** Chains are built at run time (tools, data), so their effects can't all be one template type. The one indirect call per effect per block costs nothing next to the samples.
- **Controls as fields found by reflection.** An effect states its controls once, with their ranges, and gets setting by number, listing for tools and clamping for free. There is no table to keep in step with the fields.
- **Controls smoothed by the effect.** Only the effect knows what is cheap to move per sample (a gain) and what needs steps (filter coefficients).
- **`prepare` apart from `process`.** Effects allocate their delay lines on the game thread before they go to the audio thread. A mixer calls it for its own rate, channels and block.
- **The reverb's decay per band from shelves in the loop.** Splitting each line into three bands leaks between them (measured: 15 to 33 % off), while a low and a high shelf per line hold each band's decay time within 5 %. That makes the decay times numbers a program can trust, which matters for rooms computed by ray tracing (A6).
- **Two levels of convolution partitions, not one.** With one partition size, the cost per sample grows with the response's length over the block. Large blocks for the tail make a 2 s response about 7 times cheaper, at a latency of 128 frames.
- **The tail on a worker, one block ahead.** Computing a 2048-frame block right when its input is complete would make one audio block in every 2048 frames far more expensive than the rest. Handing it to a worker and playing it a block later moves that work off the audio thread. The price is a longer first level (3968 frames instead of 1920), which costs little at 128-frame blocks. The audio thread never waits for the worker unless the worker is in the middle of the block that is due, which only an overloaded machine or an offline render causes.
