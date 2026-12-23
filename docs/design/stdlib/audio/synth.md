# Sound from parameters: `std::audio::synth`

Engines, wind and UI sounds made from numbers instead of files: oscillators, noise and envelopes, and three generators built from them. A generator plays in a mixer like a sound, and its controls change while it plays. It can also render a `sound` once, at load.

## Rules

### The pieces
| Name | What it is |
|---|---|
| `oscillator::make(waveform)`, `o.next(hertz, rate)` | A waveform at any frequency, one sample at a time: `sine`, `square` (`pulse_width`), `saw` and `triangle`. Square and saw are band-limited with PolyBLEP: a 4.3 kHz square has more than 20 dB less aliasing than a naive one (measured). A triangle's harmonics fall fast enough without. Also `white_noise` and `pink_noise` |
| `noise::make(seed)`, `n.white()`, `n.pink()` | Uniform white noise in -1..1 (xorshift32), and pink noise falling 3 dB an octave (Paul Kellett's filter; measured 12 dB over four octaves). The same seed gives the same noise |
| `envelope::make(attack, decay, sustain, release)`, `e.gate(on)`, `e.next(rate)`, `e.apply(samples, rate)`, `e.done()` | ADSR with straight segments. `release` is the time from full to silence, so from a lower level it takes less |

### Generators
```edax
interface generator : std::sendable {
    void prepare(u32 rate, u32 frames) mut;                     // allocates: not on the audio thread
    u32 channels();                                             // 1 or 2
    bool generate(std::span<mut f32> samples, block_info b) mut; // false once it has ended
    bool set(usize index, f32 value, u32 frames) mut;           // a control, over `frames` samples
}
```
Controls are `parameter` fields marked `@std::audio::control`, as for effects ([Effects](effects.md)): `controls(g)` lists them, and `control_index<engine>("rpm")` numbers them.

| Generator | Controls | Sound |
|---|---|---|
| `synth_voice::make(waveform, frequency)` | `frequency`, `detune` (cents, adding a second oscillator), `cutoff` and `resonance` (a low pass), `volume`, `gate` (0 releases the note) | A note shaped by `loudness` (an `envelope`). With `length` > 0 it is a one-shot: the gate goes off by itself after that many seconds. It ends when the release has faded |
| `engine::make(cylinders)` | `rpm`, `load`, `roughness`, `volume` | A firing per cylinder every two turns (4 cylinders at 3000 rpm: 100 Hz, measured), each firing a decaying pulse. A little crankshaft hum, irregular firings with roughness. Brighter and louder under load and at speed. Mono. It never ends by itself |
| `wind::make(strength, seed)` | `strength`, `gustiness`, `volume` | Pink noise through a band pass whose pitch and loudness follow slow random gusts. Stereo, its two sides independent (correlation under 0.3). It never ends by itself |

- `mix.play_generator(std::unique_ptr<generator>, voice_options)` plays one as a voice: buses, effects, fades, virtual voices and 3-D all apply. A 3-D generator is made mono by averaging its channels.
- `mix.set_generator(v, index, value, seconds)` moves a control while it plays.
- A generator ends when `generate` says so, or when the voice is stopped. It is then destroyed on the mixer's side, like sounds and effects.
- `render(g, rate, seconds)` makes a `sound` at once, for sounds made at load.
- A program's own generator is any type with the interface.

## Example
```edax
mut std::audio::engine motor = std::audio::engine::make(6);
std::audio::voice car = mix.play_generator(std::unique_ptr<std::audio::engine>::make(move motor),
    std::audio::voice_options{ .emitter = std::some(std::audio::emitter{ .position = position }) });
usize rpm = std::audio::control_index<std::audio::engine>("rpm");
// every frame, from the physics
mix.set_generator(car, rpm, wheel_speed * gear_ratio * 60.0, 0.05);

mut std::audio::synth_voice click = std::audio::synth_voice::make(std::audio::waveform::square, 1800.0);
click.length = 0.03;
click.loudness = std::audio::envelope::make(0.001, 0.02, 0.3, 0.02);
std::audio::sound ui_click = std::audio::render(move click, 48000, 0.06);
```
`example/audio.ed --synth` plays an engine revving in front of the listener, wind, and a melody of synth notes. `tests/action/run/std_audio_synth.ed` checks:
- the oscillators' pitch and the square's aliasing;
- white and pink noise;
- an envelope's times;
- a blip rendered;
- a synth voice that ends by itself in a mixer;
- the engine's firing rate following its rpm;
- wind's stereo and strength.

## Rationale
- **Generators as an interface, like effects.** A mixer holds them type-erased. Games bring their own (a laser, a heartbeat) by implementing four methods.
- **PolyBLEP, not wavetables.** Band-limited enough for game sounds at a few operations a sample, and no tables to build per frequency.
- **Simple models, controlled by game values.** An engine from rpm and load, wind from a strength. The game's physics drives them directly. Detailed physical models can come later as more generators.
