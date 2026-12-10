# Sound in 3-D: `std::audio::listener`, `emitter`, `acoustics`

A voice with an **emitter** is placed in the world, relative to the mixer's **listener**:
- its distance turns it down;
- its direction pans it across the speakers;
- its speed and the listener's change its pitch (Doppler);
- the air takes its highs over distance;
- a cone turns it down behind its source.

What the world does on top (walls, doorways, rooms) arrives as **acoustics**, from zones, physics rays or a ray tracer. std does the sound; the engine knows the world.

## Rules

### Places
| Name | What it is |
|---|---|
| `mix.set_listener(listener{ position, orientation, velocity })` | Where the ears are. Positions are `std::math::vec3<f64>`, the orientation is a `std::math::quat<f64>`: -z forward, +y up, +x right, in meters, as in std::math |
| `voice_options{ .emitter = std::some(emitter{ ... }) }` | Makes the voice 3-D. `pan` is then the emitter's direction |
| `mix.set_emitter(v, emitter)` | Moves it (and makes a voice 3-D if it wasn't) |
| `emitter` | `position`, `velocity` (m/s), `direction` (where its cone points), `distance` (a `falloff`), `cone`, `spread` (degrees the source covers), `doppler` (a factor, 0 for none), `air` (a factor, 0 for none) |
| `falloff` | `curve`, `min_distance`, `max_distance`, `rolloff`, `points`. The curves:<br>• `inverse`: `min / (min + rolloff × (d - min))`, held beyond `max`<br>• `linear`: from 1 at `min` to 0 at `max`<br>• `custom`: 9 gains evenly from `min` to `max`<br>• `none` |
| `cone` | Full gain within `inner` degrees around the direction, `outer_gain` beyond `outer`, a straight line between the two |

- **Precision.** Positions are subtracted in `f64` before anything else, so a sound a million meters from the origin is placed exactly like one beside it (the test compares the two to the sample).
- **A 3-D voice is made mono first.** A stereo sound becomes the mean of its channels; a sound of more channels uses its first. It is then placed. For music that should stay stereo, play it without an emitter.
- **Panning by the device's channels (WAV order).**
  - 2 channels: equal power across the front. A sound behind is mirrored to the front.
  - 4 (quad), 6 (5.1) and 8 (7.1) channels: vector base amplitude panning between the two speakers around the sound, which keeps the power at 1. The LFE channel gets nothing.
  - `spread` blends toward the same power from every speaker.
  - A sound above or below the listener spreads by how far it is out of the horizontal plane: straight overhead, it comes from everywhere.
  - `speaker_gains(channels, azimuth, spread)` gives these gains directly.
- **Doppler.**
  - The factor is `(c + listener's speed toward the source) / (c - source's speed toward the listener)`, with each speed held under 0.9 c (`doppler_factor`).
  - `c` is `mixer_options.speed_of_sound` (343 m/s).
  - The factor is computed per block from the velocities given. It is not differentiated from positions, so a teleport doesn't whistle.
  - The pitch moves smoothly to it through the voice's resampling.
- **Air** takes about 0.05 dB a meter above 4 kHz and 0.005 dB a meter in the middle band, times `air`.
- **Virtual voices** rank 3-D voices by their placed level (distance, cone and occlusion), so the far ones go virtual first. A virtual 3-D voice still follows its emitter, and comes back when it gets closer.

### Acoustics: what the world does
`mix.set_acoustics(v, acoustics{ ... })`, as often as the world's code finds out (a few times a second is fine):

| Field | What it does |
|---|---|
| `bands` | The direct sound's gain below 250 Hz, up to 4 kHz and above: occlusion, transmission through a wall. A low and a high shelf set the outer bands relative to the middle one (measured: `[1, 0.5, 0.1]` gives 0 dB at 100 Hz and -20 dB at 10 kHz) |
| `apparent` | Where the direct sound seems to come from: the doorway instead of the wall |
| `extra_delay` | How much later the direct sound arrives: the way around |
| `sends` | Up to 4 buses (a reverb's) and the level the voice reaches each at: the room's share. Sends are at the voice's volume, without the distance gain (the room is around the listener), and enter the bus in the middle |
| `paths` | Up to 4 early reflections: a delay, a gain per band and the point they come from. They are copies of the voice's own sound, so they share its decoding and resampling |

- **Smoothing.** Every value moves smoothly over a block when it changes: gains and speaker gains are ramped sample by sample, and delays are read between samples.
- **Delays.** `extra_delay` and `paths` need a delay line. The mixer has `path_voices` of them (32), each holding `path_delay` seconds (0.25). A voice gets one with its first acoustics that need it, and gives it back when it ends; without a free line, the delays are left out.
- **None of this assumes how the values were found.** Zones, physics rays and GPU ray tracing all fill the same fields (Gluttony's audio roadmap, S7 and S8).

## Example
```edax
mix.set_listener(std::audio::listener{ .position = camera.position, .orientation = camera.rotation, .velocity = player.velocity });
std::audio::voice engine = mix.play(engine_loop, std::audio::voice_options{ .loop = true,
    .emitter = std::some(std::audio::emitter{ .position = car.position, .velocity = car.velocity,
        .distance = std::audio::falloff{ .min_distance = 3.0, .max_distance = 200.0 } }) });
// every frame
mix.set_emitter(engine, std::audio::emitter{ .position = car.position, .velocity = car.velocity });
// when the world's code (zones, rays) has news
mut std::audio::acoustics a = std::audio::acoustics{ .bands = [0.9, 0.4, 0.1], .apparent = std::some(doorway), .extra_delay = 0.004 };
a.sends[0] = std::audio::send{ .target = hall_reverb_bus, .level = 0.3 };
a.paths[0] = std::audio::sound_path{ .delay = 0.018, .bands = [0.3, 0.25, 0.1], .from = wall_point };
mix.set_acoustics(engine, a);
```
`example/audio.ed --mix` has a fly circling the listener: panned around, with Doppler from its speed and a cone. `tests/action/run/std_audio_spatial.ed` checks, offline:
- the curves and cones;
- the speaker gains of every layout, with unit power and spread;
- a source circling at 3 turns a second without a step between samples;
- Doppler within 1 % (source coming, going, the listener moving);
- the listener's orientation;
- occlusion and air per band;
- an apparent position with its delay, a path and a send, to the frame;
- f64 positions a million meters out.

Speed (release, one core): 100 emitters cost about 6 % of a core, moving (updated 60 times a second) or still alike.

## Rationale
- **Emitters on voices, not a second kind of voice.** Everything a voice does (looping, fades, virtual voices, buses, effects) works for 3-D voices too. The emitter only decides the gains, the pitch and the filters.
- **The world's effects as values, not callbacks.** The audio thread can't wait for raycasts. The engine computes occlusion, paths and sends at its own pace and sends numbers. The mixer smooths them, so a tracer that answers 4 times a second sounds continuous.
- **Shelves for occlusion, not three filtered bands summed.** Three bands from simple filters leak into each other (measured: -12 dB where -20 were asked). A low and a high shelf around a middle gain hit the bands' gains.
- **Velocities given, not guessed from positions.** Positions jump (teleports, respawns, a new camera). Guessed velocities would make those whistle.
- **Mono, then placed.** A point in the world has no left and right of its own. Stereo ambiences that should stay stereo are played without an emitter, or with a large `spread`.
- **HRTF (headphones) comes later (A9).** It needs a measured data set with a license that allows shipping it.
