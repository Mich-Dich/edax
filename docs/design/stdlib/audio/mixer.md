# Many sounds at once: `std::audio::mixer`

A mixer plays **voices**: each one plays a `sound` (shared, never copied) at a volume, pan and pitch, once or looping, into a **bus**. Buses form a tree under the master bus. The mixer is the game thread's side. Its calls become commands that the audio thread's side, a `mixer_renderer`, applies at its next block, so nothing ever waits for the other thread.

## Rules

### Making a mixer
| Name | What it is |
|---|---|
| `mixer::open(audio, stream_options, mixer_options)` | A mixer playing on a stream of its own. The stream's rate, channels and block replace the options'. `std::result<mixer, error>` |
| `mixer::make(mixer_options)` | A mixer and its `mixer_renderer`, for a stream the program owns or an offline stream. The program calls `renderer.render(samples, b)` from the stream's function. That function may add its own sound afterwards |
| `mixer_options` | `rate`, `channels`; `voices` (256: real and virtual together); `real_voices` (64: mixed at once); `buses` (32, the master bus included); `per_sound` (0: no limit); `block` (1024: frames mixed at a time); `commands` (4096: commands between two blocks); `effects` (8 per bus); `events` (1024 control changes waiting for their frame); `speed_of_sound`, `path_voices`, `path_delay` (3-D voices, see [Sound in 3-D](spatial.md)); `streams` (8 at once), `stream_ahead` (1 s decoded ahead) |
| `mix.output()` | The stream, with `open` (`frames_played`, `underruns`, ...) |
| `mix.time()` | Frames mixed so far, as of the last block: the clock `voice_options.at` counts in |

### Voices
| Name | What it does |
|---|---|
| `mix.play(sound, voice_options)` | Starts a voice and returns its `voice`. The voice holds one more owner of the `std::shared_ptr<sound>`. Gives `voice::null()` when every voice is taken, for an empty sound and for a bus that doesn't exist |
| `voice_options` | `bus`, `volume` (a factor), `pan` (-1 to 1), `pitch` (a speed: 2 is an octave up), `loop`, `from` (the first frame), `delay` (seconds), `at` (a frame of `time()`, to the sample), `fade_in` (seconds), `priority`, `emitter` (placed in 3-D: [Sound in 3-D](spatial.md)) |
| `mix.stop(v, fade)`, `stop_all(fade)` | Fade out over `fade` seconds, then end |
| `mix.set_volume(v, volume, fade)` | Moves the volume over `fade` seconds |
| `mix.stop_at(v, fade, at)`, `set_volume_at(v, volume, fade, at)` | The same from frame `at` of `time()`. In the block holding `at`, the gain moves from where it was to where the fade is at the block's end |
| `mix.set_pan(v, pan)`, `set_pitch(v, pitch)` | Over 5 ms |
| `mix.set_paused(v, paused)` | Fades out over 5 ms and holds the voice where it is; resuming continues from there |
| `mix.playing(v)`, `playing_count()` | As of the last update |

- **A `voice` may be kept anywhere.** Once its voice has ended, calls with it do nothing, even when its slot plays another voice (the slot has a new generation).
- **Nothing clicks.** Every change of volume, pan, pitch, fade, pause, bus volume, mute or solo takes 5 ms at least. Within a block the gains move linearly, sample by sample. A voice starts at its full volume (unless `fade_in`), so that its attack stays sharp.
- **Sounds play at any rate.** A sound's rate and its `pitch` set its speed. Samples between frames are interpolated with Catmull-Rom (4 points), which is exact on straight lines. At pitch 1 and the mixer's rate, samples are copied as they are.
- **Channels:** a mono sound is panned at constant power (-3 dB in the centre). With a stereo sound, `pan` is a balance. In a mono mixer, a stereo sound is the mean of its two channels. Sounds of more than two channels go channel for channel, and their pan is ignored.
- **Loops:** between the sound's loop points (`sound.loop`, from WAV `smpl` chunks and Vorbis and FLAC comments), or the whole sound without them. The loop is seamless: the interpolation reads across the loop point.

### Streaming and music
| Name | What it does |
|---|---|
| `mix.stream(decoder, voice_options)` | Plays a `decoder` (see [Sound](audio.md)) as it is read. The worker reads it `stream_ahead` seconds ahead into a ring, converted to the mixer's channels (mono with an emitter) and resampled to its rate, so the audio thread only copies. Memory stays the same however long the file is: its bytes, and a second of samples |
| `mix.stream_ready(v)` | Whether the stream has its second ahead, or its end. Start or schedule music once it is. A stream that falls behind plays silence for what is missing, counted in `stats().starved` |
| `mix.crossfade(previous, next, voice_options, seconds)` | Streams `next`, fading in as `previous` fades out over `seconds`, both from `options.at` (or now) |
| `tempo{ bpm, beats_per_bar, start, rate }` | A beat grid in the mixer's frames: `beat(n)`, `next_beat(frame)`, `next_bar(frame)`, `frames_per_beat()`. Beats are rounded to the nearest frame from the grid's start, so they never drift |

- **Loops without a gap.** With `options.loop`, the worker reads to the loop's end (the file's loop points, or its end), seeks to its start and reads on. The resampler sees one continuous signal, so the seam is as smooth as the music. The decoders already cut the encoder's delay and padding (MP3's LAME frame, Vorbis's granules).
- `from` seeks first. `pitch` is fixed at 1, because the worker resamples to the mixer's rate. Everything else works as for any voice: buses, effects, virtual voices (which keep their place by taking the frames and dropping them), 3-D.
- **Changes of music on the beat.** `crossfade(..., .at = std::some(tempo.next_bar(mix.time() + margin)))`: the new piece starts on that frame, to the sample.
- **Layers** (adaptive music): several streams started with the same `at` stay together to the frame. Their volumes change with `set_volume` or `set_volume_at`, and they fade in and out together.
- **The worker** is a thread of the mixer, started with the first stream and stopped by the mixer's destructor. Decoding and seeking never happen on the audio thread.

### Virtual voices and limits
- Past `real_voices`, the voices that matter least are **virtual**: they keep their time but aren't mixed. "Least" means the lowest `priority`, then the quietest: the volume × the fade × the buses' volumes up to the master bus.
- A virtual voice becomes real again, fading in over one block, as soon as it ranks among the real ones. A real voice that becomes virtual fades out over one block.
- `per_sound` voices of one sound at once: playing one more stops the oldest of them (20 ms fade). That avoids 40 identical footsteps.
- `mix.stats()`: `mixed` and `virtualized` in the last block, and `dropped` commands (more than `commands` between two blocks, or more than `events` control changes waiting).

### Buses
| Name | What it does |
|---|---|
| `mix.add_bus(parent)` | A new bus mixed into `parent`; `bus::master()` when no more fit |
| `mix.set_bus_volume(b, volume, fade)` | Applies to everything mixed into the bus, buses under it too |
| `mix.set_mute(b, muted)` | The bus and everything under it are silent |
| `mix.set_solo(b, soloed)` | While any bus is soloed, only voices playing into a soloed bus, or a bus under one, are heard |
| `mix.level(b)` | `meter`: `peak` (the largest sample since the previous update) and `rms` (of the last block), measured after the bus's volume |
| `mix.set_ducking(b, ducking)`, `clear_ducking(b)` | The bus gets `depth` dB quieter while its `key` bus is above `threshold`. The key's level is its RMS after its volume. It goes down over `attack` and comes back over `release`. This is how music goes under dialogue |

### Effect chains
Each bus has a chain of up to `effects` effects (see [Effects](effects.md)). The chain runs in order over everything mixed into the bus, before the bus's volume. A limiter at the end of the master bus's chain keeps the mix from clipping.

| Name | What it does |
|---|---|
| `mix.add_effect(b, std::unique_ptr<effect>)` | Prepares the effect for the mixer's rate, channels and block, and puts it at the end of the chain. Gives an `effect_id` (`effect_id::null()` when the chain is full) |
| `mix.set_control(id, index, value, seconds, at)` | Moves control `index` (`control_index<E>("name")`) over `seconds` (5 ms at least). It starts at once, or at frame `at` of `time()`, to the sample: the bus's block is cut there |
| `mix.set_bypass(id, bypassed)` | Fades the effect out over 5 ms and stops running it. Back on, it is reset first, so it starts without old tails |
| `mix.replace_effect(id, e, crossfade)` | Puts `e` in the effect's place. Both effects run during the crossfade: a new impulse response, another room |
| `mix.remove_effect(id)` | Fades the effect out over 5 ms. The next `add_effect` can take its place |

Effects never end on the audio thread. A removed or replaced effect goes back to the mixer through a ring and is destroyed by `update()`, like sounds. The test checks this with the heap banned.

### Threads
- The audio thread never waits, allocates or frees.
  - Commands go to it through a `ring`.
  - Ended voices and their sounds come back through another ring. The mixer lets them go in `update()`, which every other call makes first, so a sound's last owner is always on the game thread.
  - Meters come back through a third ring.
  - Everything is allocated in `make`.
- `render` runs under the heap ban in debug builds (`std::no_allocations`, through the stream). The test renders under it too.
- The mixer and the renderer may each go to another thread (`std::sendable`). Each one is used by one thread at a time.

## Example
```edax
mut std::audio::mixer mix = std::audio::mixer::open(audio, std::audio::stream_options{},
    std::audio::mixer_options{ .per_sound = 4 })?;
std::audio::bus music = mix.add_bus(std::audio::bus::master());
std::audio::bus effects = mix.add_bus(std::audio::bus::master());
std::shared_ptr<std::audio::sound> theme = std::shared_ptr<std::audio::sound>::make(std::audio::decode(theme_bytes)?);
std::shared_ptr<std::audio::sound> step = std::shared_ptr<std::audio::sound>::make(std::audio::decode(step_bytes)?);

std::audio::voice song = mix.play(theme, std::audio::voice_options{ .bus = music, .loop = true, .fade_in = 2.0 });
u64 beat = mix.time() + 4800;                                   // 100 ms from now, to the sample
for (u64 k : 0..8) {
    _ = mix.play(step, std::audio::voice_options{ .bus = effects, .pan = -0.3, .at = std::some(beat + k * 24000) });
}
mix.set_bus_volume(music, 0.3, 0.5);                            // duck the music for dialogue
std::audio::meter m = mix.level(effects);
mix.stop(song, 3.0);
```
`example/audio.ed --mix` plays a groove scheduled this way, with the buses' meters printed:
- a pluck, a hi-hat and a pad, made in code, on three buses;
- a reverb on the melody and an echo on the hi-hat (faded out at a beat with `set_control`);
- the music ducked under the melody;
- a limiter on the master bus. `--mix --file` puts a file on the music bus. `tests/action/run/std_audio_mixer.ed` checks the mixer offline under the heap ban:
- voices summed and started to the sample;
- pitch and other rates;
- loops, stops, fades and pauses;
- 1000 volume changes a second without a step;
- virtual voices and the per-sound limit;
- buses, mute, solo and meters;
- stale voices, and sounds let go on the mixer's side;
- effect chains: a control moved at an exact frame, bypass, a crossfaded replacement, removal (and the effect destroyed on the mixer's side);
- ducking, and a limiter on the master bus against 20 loud voices.

`std_audio_streams.ed` checks streaming:
- a looping WAV streamed for 3 s, to the sample across its seam;
- an MP3 at 44.1 kHz streamed at 48 kHz, like the one-shot resampler;
- a stream made mono for an emitter;
- the tempo grid;
- a crossfade landing on a bar to the sample;
- layers changed at a frame.

Streaming 11 minutes of a 10-minute QOA file (looping once) takes 6 s in a release build, at the same memory after the first minute and after the eleventh.

Speed (release, one core): 200 voices, half of them pitched, mixed to 48 kHz stereo take about 6 % of a core.

## Rationale
- **Two halves, not one locked object.** The game thread and the audio thread never share a lock. The game thread's half keeps what the game needs to know (which voices are playing, their sounds' identity, the buses' tree, solo and mute) and sends only what changes. The audio thread's half owns everything it reads.
- **The mixer computes mute and solo.** Solo depends on the whole tree. The mixer turns it into one gain per bus for its own voices (`direct`) and sends that, so the audio thread does no tree walks.
- **`at` in the mixer's frames.** Music and rhythm need sample-accurate starts. The mixer's clock is the only one both threads agree on, and a command applied at the next block can still start mid-block.
- **Sounds shared through `std::shared_ptr`.** A voice owns its sound while it plays, so freeing a sound that is playing can't crash. The sound goes back to the game thread to be freed: the audio thread only ever decrements a count that can't reach zero there.
- **Handles with generations instead of callbacks.** A game keeps voice ids in components and scripts. A stale one does nothing instead of changing whatever plays in its slot now.
- **Virtual voices by priority, then loudness.** A distant explosion counts less than the dialogue. Virtual voices keep their time, so a looping ambience comes back in the right place.
- **Catmull-Rom, not the windowed sinc of `resampler`.** Pitch changes all the time in games (engines, Doppler), and 4 points per sample keep 200 voices cheap. For music at another rate, resample it once beforehand with `resample(..., best)`.
- **Ducking in the mixer, not as an effect.** It needs another bus's level, which an effect doesn't see. The mixer has every bus's level of the last block at hand.
- **Control changes at a frame cut the bus's block.** Effects see ordinary shorter blocks, so sample-accurate automation needs nothing from them.
- **Streams resampled by the worker, not by the voice.** The worker can use the windowed-sinc resampler (`good`), which is too slow per voice on the audio thread, and the audio thread only copies. The price is a fixed pitch, which music doesn't need.
- **Readiness as a question, not a wait.** A game asks `stream_ready` and starts music on a later beat. The mixer never blocks the game thread. The `std::ui` meter widget and Gluttony's audio plugin build on this.
