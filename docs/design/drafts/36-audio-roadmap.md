# Roadmap: `std::audio`

> **Status:** A0 to A3 done (see the table below); the design page of what exists is [Sound](../stdlib/audio/audio.md). This page plans the rest. The engine side (Gluttony's audio plugin) has its own roadmap in `Gluttony/docs/roadmap/audio.md`.
> **Based on:** the current `library/std`. `std::windowing::x11` loads system libraries with dlopen, `std::image` decodes PNG, QOI and JPEG in plain Edax, `std::thread` has real-time scheduling options, `std::asset` already names sounds as an asset kind, and `std::no_allocator` exists.

---

## 0. Goal and shape

A program plays sound with the standard library alone: no package, no C library linked in, the same way it opens a window today.

```edax
std::audio::system audio = std::audio::system::start()?;                 // the default output device
std::audio::mixer mixer = std::audio::mixer::make(mut audio, std::audio::mixer_options{})?;
std::audio::sound hit = std::audio::decode(std::filesystem::read_bytes(std::filesystem::path::from("sounds/hit.wav"))?)?;
std::audio::voice v = mixer.play(hit, std::audio::play{ .volume = 0.8, .pitch = 1.1 });
v.fade_out(std::time::milliseconds(200));
```

Three layers, each usable without the ones above it:

| Layer | What it is | Who uses it directly |
|---|---|---|
| **Device** (`std::audio::system`, `stream`) | Opens an output (or input) device and calls a function on a real-time thread that fills (or reads) blocks of samples | Engines with their own mixer, synthesizers, tests |
| **Data** (`std::audio::buffer`, `sound`, `decode`, `resampler`) | Samples in memory, formats, channel layouts, decoders and encoders, conversion | Asset pipelines, tools, the mixer |
| **Mixer** (`std::audio::mixer`, `voice`, `bus`, `effect`, `listener`, `emitter`) | Many sounds at once, buses, effects, 3-D placement, all controlled from any thread without locks | Games, the engine's audio plugin |

The rules the whole library keeps:
- **Samples are `f32`** inside, from -1 to 1, at the device's rate. Integer formats exist only at the edges (files, devices that want them).
- **The audio thread never waits:** no allocation, no lock, no file access, no system call it could block in. Everything it needs is prepared on other threads and handed over through wait-free queues. The audio thread runs under `std::no_allocator` in debug builds, so a slip panics at once instead of glitching once a week.
- **System libraries are loaded, not linked:** like `std::windowing::x11`, a program that uses `std::audio` builds and links as any other and gets an error value on a machine without sound.
- **Tests need no sound card:** a null device and an offline device (the callback driven by the test, the output kept in memory) let every layer be checked in CI by numbers, as the renderer is checked on lavapipe.

| Milestone | State |
|---|---|
| A0 Spike: a sine on ALSA | done: `std::audio::system::start`, ALSA through `libasound.so.2` (dlopen, `std::c_library::table<T>()` instead of moving x11's loader) |
| A1 Devices | done: systems (ALSA, null), `devices()`, output streams on an audio thread with real-time scheduling when allowed, `f32`/`i32`/`i16` to the device, underruns, `lost` with reopening every half second (the function keeps its time meanwhile), offline streams, `std::audio::ring<T>`, the heap banned on the audio thread in debug builds (`std::no_allocations`, core std); `tests/action/run/std_audio.ed`, `no_allocations.ed`, `example/audio.ed`. Moving a running stream to another device by hand is left for A7 (following the system's default device) |
| A2 Samples and conversion | done: `buffer`, integer and float formats with TPDF dither, `remix` between layouts, `resampler` (linear, windowed sinc 16 and 32 taps; -110 dB on a 1 kHz sine at `best`), `peak`, `rms`, `zero_crossings`, `spectrum`; `tests/action/run/std_audio_samples.ed` |
| A3 Decoders and encoders | done: WAV and QOA read and written (QOA checked to the byte against a port of the reference qoa.h); FLAC and Ogg Vorbis read (FLAC bit-exact with ffmpeg, Vorbis within float rounding of libvorbis), loop points from comments; `std::audio::decoder` reads any of them a block at a time with `seek`; `tests/action/run/std_audio_files.ed` with fixtures made by ffmpeg. MP3 read too (minimp3's Layer III ported; ISO compliance streams at 108-134 dB, gapless with LAME's frame). Vorbis and MP3 seek from the page or a few frames before the place, found by bisection after one walk over the file, to the bit what decoding from the start gives (5 ms and 0.3 ms at most in a 10-minute file, where decoding from the start took 2.5 s and 1.4 s) |
| A4 Mixer | done: `std::audio::mixer` (game side) and `mixer_renderer` (audio side), commands, ended voices and meters through rings; voices of shared sounds with volume, pan, pitch (Catmull-Rom), loops, `from`, `delay`, `at` (to the sample), fades, pause, priority; stale `voice`s do nothing; every change smoothed over 5 ms at least; virtual voices past `real_voices` (priority, then loudness); `per_sound` limits; a bus tree with volume, mute, solo and meters; sounds freed on the game thread. 200 voices in about 6 % of a core; `tests/action/run/std_audio_mixer.ed` under the heap ban; `example/audio.ed --mix`; `docs/design/stdlib/audio/mixer.md`. Bus effect chains move to A5 with `effect`, streaming voices to A8. `std::ui::audio`: `w.level_meter` (RMS and peak bars on a dB scale, a peak line that holds and falls, a clip lamp) and `w.waveform` (lowest and highest sample per pixel column, kept between frames, a playhead, click to seek), `tests/action/run/std_ui_audio.ed`, `docs/design/stdlib/audio/widgets.md` |
| A5 Effects | done: `std::audio::effect` (`prepare`, `process`, `reset`, `set`, `latency`), controls as `parameter` fields marked `@std::audio::control` (listed, numbered and set by reflection), `gain`, `panner`, `biquad` (8 shapes, `response`), `three_band` (Linkwitz-Riley, flat within 0.05 dB), `delay`, `chorus`, `reverb` (FDN, decay per band within 5 %), `compressor` (`curve`), `limiter` (look-ahead, never over its ceiling), `distortion`, `convolution` (two-level partitioned FFT, 128 frames of latency); mixer bus chains (`add_effect`, `set_control` to the sample, bypass, crossfaded `replace_effect`, `remove_effect`, effects destroyed on the game thread), ducking; `tests/action/run/std_audio_effects.ed` against measured curves; `docs/design/stdlib/audio/effects.md`. Five effects on ten buses cost about 4.5 % of a core with the mixing, on the baseline x86-64 CPU (the reverb's 8 lines as `f32x8` lanes, three bands' stereo as `f64x2`, controls worked out once per step while they don't move). The convolution's tail runs on a worker of the effect, a block ahead, so no audio block costs more than another (1.7 % of a core on the audio thread for a 2 s stereo response) |
| A6 3-D sound | done: `listener` and `emitter` (f64 positions, velocity, `falloff`: inverse, linear, custom; `cone`; spread; Doppler; air absorption) on mixer voices; panning by equal power (stereo) and VBAP (quad, 5.1, 7.1); `acoustics` filled by the world: occlusion per band (shelves), apparent position, extra delay, up to 4 sends and 4 paths (delayed, filtered, placed copies of the voice) from a pool of delay lines, all smoothed; `tests/action/run/std_audio_spatial.ed` (a circling source without a step, Doppler within 1 %, delays to the frame, f64 far from the origin); 100 emitters in about 6 % of a core, moving or still; `docs/design/stdlib/audio/spatial.md`. std::math now loads with std::audio. HRTF stays in A9 |
| A8 Streaming and music | done (before A7): `mixer::stream(decoder, options)` read ahead (`stream_ahead`, 1 s) by a worker thread of the mixer into a ring of blocks, converted to the mixer's channels (mono for 3-D) and resampled; loops without a gap (the file's loop points, seek and read on); `stream_ready`, `stats().starved`; `crossfade`, `stop_at` and `set_volume_at`; `tempo` (`beat`, `next_beat`, `next_bar`). `tests/action/run/std_audio_streams.ed` (a loop seam to the sample, an MP3 like the one-shot resampler, a crossfade on a bar to the sample, layers); 11 minutes of a 10-minute file streamed at constant memory in 6 s |
| A7 More backends | PipeWire done: `std::audio::pipewire` (libpipewire-0.3 loaded, a thread loop and a `pw_stream` per output, `fill` called in PipeWire's real-time callback, sinks listed from the registry, the format pod built like libspa's); `system::start` picks PipeWire, else ALSA; `start_with(backend)`; `EDAX_AUDIO`. Tested against a PipeWire 1.0 server with a null sink (a recorded 440 Hz sine came back at 440.09 Hz); `tests/action/run/std_audio_pipewire.ed` passes with and without a server. No PulseAudio backend (ALSA covers it). WASAPI waits for Edax on Windows. No Apple platforms |
| A9 Reach | under way. Capture done: `open_input` on PipeWire (a sink's id records its monitor), ALSA and the null system, devices marked `input`, `example/audio.ed --record`. Procedural audio done: `std::audio::synth` (oscillators with PolyBLEP, white and pink noise, ADSR envelopes; generators `synth_voice`, `engine`, `wind`; `render`; `mixer::play_generator`, `set_generator`), `tests/action/run/std_audio_synth.ed`, `example/audio.ed --synth`. Still to do: HRTF (optional), compile-time decoding, a node graph of effects, MIDI |

---

## 1. Work cut and sizes

- **Milestones, not dates.** Each ends with something a program can use.
- **Dogfood from A1 on:** `example/audio` grows with every milestone (a tone, then files, then a mixer with meters drawn by `std::ui`, then a 3-D scene), and Gluttony's audio plugin starts at A4.
- **Every milestone ends** with its design page under `docs/design/stdlib/audio/` (Rules / Examples / Rationale), feature tests, and a line in the stdlib map (`docs/design/stdlib/README.md`).
- **Sizes** are rough, for one person: **S** under a week, **M** 1-3 weeks, **L** 3-6 weeks.

```mermaid
flowchart LR
    A0[A0 Spike: a sine on ALSA] --> A1[A1 Devices]
    A0 --> A2[A2 Samples and conversion]
    A2 --> A3[A3 Decoders and encoders]
    A1 --> A4[A4 Mixer]
    A2 --> A4
    A3 --> A4
    A4 --> A5[A5 Effects]
    A4 --> A6[A6 3-D sound]
    A5 --> A6
    A1 --> A7[A7 More backends]
    A4 --> A8[A8 Streaming and music]
    A6 --> A9[A9 Reach]
    A7 --> A9
```
A2 and A3 can run beside A1; A7 can start any time after A1.

---

## 2. Dependencies outside `std::audio`

| Needed | For | Today | Plan / fallback |
|---|---|---|---|
| dlopen and function tables filled by reflection | Loading libasound, libpipewire, ... | Done in `std::windowing::x11` (`open_library`, `load_table<T>`) | Move `library`, `open_library`, `symbol`, `load_table` out of `x11` into a shared place (`std::c_library` or `std::system::library`) in A0, so windowing and audio share them |
| A wait-free single-producer single-consumer ring | Commands to the audio thread, finished voices back, meters | Done in A1 as `std::audio::ring<T>` (`std::channel` may lock) | A `std::` name of its own if other real-time users want it |
| Real-time thread scheduling | The audio thread | `std::thread::linux_options.policy` / `priority`, `windows_priority` exist | Use them; ask rtkit over D-Bus later (A7) where the user may not raise priority |
| A way to keep the audio thread allocation free | The rule above | `std::no_allocator` exists | A per-thread allocator switch in debug builds; later, if wanted, a compile-time check (`@std::realtime`: no calls that may allocate or block), see §5 |
| SIMD | Mixing, resampling, filters | Done (`docs/design/language/simd`) | Scalar first, SIMD in A5 when the profiles say where |
| `std::math` | 3-D sound | Done (`vec3`, `quat`, `transform`) | - |
| `std::asset` | Sounds as content | Done; the design already names a `sound` kind | The engine registers its kind; std gives the decoders and an `archivable` cooked form |
| `std::embed` | Short sounds inside the binary (UI clicks) | Done | Decoded at run time until the fast compile-time evaluator exists |
| `std::ui` | Meters, waveform views in tools | Done (immediate mode, plots) | A small `std::ui` widget for a waveform and a level meter in A4 |

No compiler work is needed to start.

---

## 3. Milestones

### A0 Spike: a sine on ALSA (S)
- Load `libasound.so.2` with dlopen, open the default PCM (`snd_pcm_open`, hardware and software parameters), write a 440 Hz sine from a thread, recover from an underrun (`snd_pcm_recover`).
- ALSA first because every Linux desktop has it: on PipeWire and PulseAudio systems the default ALSA device goes through their ALSA plugin, so one backend plays everywhere. The native PipeWire backend comes in A7 for lower latency and device changes.
- Decide in the spike: the device calls the program (**pull**, a callback per block) rather than the program writing (push). Pull is what every low-latency API is underneath, and push is easy to build on top (a ring the callback reads), not the other way around.
- **Done when:** `example/audio` plays a clean tone for a minute with no clicks, and a missing libasound is an error value.

### A1 Devices (M)
- `std::audio::system`: `start()` (the platform's backend), `devices()` (outputs and inputs: name, id, channel counts, rates), `default_output()`.
- `std::audio::stream`: opened on a device with `stream_options{ rate, channels, block (frames per callback), latency hint }`, given a `std::function` that fills a `mut std::span<f32>` (interleaved) and gets a `stream_time` (the frame count, the time the block will be heard). The real format, rate and block size are reported back; the stream converts if the device can't do what was asked.
- The audio thread: started by the stream, real-time priority where allowed, allocation checks in debug builds, panics caught and turned into silence plus an error the owner reads.
- Underruns counted, a device that vanishes (USB headset pulled) reported as an error state; `restart()` on another device.
- `std::audio::null_device` (discards, keeps time) and `std::audio::offline_device` (the test calls `render(frames)` and gets the samples back).
- The wait-free ring (§2).
- **Done when:** the spike's tone runs through `stream`, the tests drive it offline, and pulling the headset doesn't hang the program.

### A2 Samples and conversion (M)
- `std::audio::buffer`: owned `f32` frames with a rate and a `channel_layout` (mono, stereo, 2.1, quad, 5.1, 7.1; named speakers), interleaved, with views of one channel; `std::audio::buffer_view`.
- Conversion: `i16`, `i24`, `i32`, `u8`, `f64` to and from `f32` (with triangular dither going down to 16 bits), channel layouts up and down (standard downmix matrices), interleaved and planar.
- `std::audio::resampler`: polyphase windowed sinc with a quality setting (fast linear for pitch-shifted voices far away, high for music and device rate conversion), streaming (keeps its history), and arbitrary ratios that change smoothly (for pitch and Doppler).
- Analysis helpers used by tests and tools: peak, RMS, a small FFT (`std::audio::spectrum`), zero crossings.
- **Done when:** a sweep resampled 44.1 → 48 → 44.1 kHz measures within -90 dB of the original below 20 kHz, and the conversions round-trip.

### A3 Decoders and encoders (L)
Plain Edax, as `std::image`: no C libraries.

| Format | Decode | Encode | Why |
|---|---|---|---|
| WAV (PCM 8/16/24/32, float, `WAVE_FORMAT_EXTENSIBLE`) | yes | yes | Sources from every tool; the tests' output |
| QOA (Quite OK Audio) | yes | yes | The audio QOI: small, fast to decode, lossy at 3.2 bits per sample; a good cooked format for game sounds (§4 of the engine roadmap) |
| FLAC | yes | later | Lossless sources and music |
| Ogg Vorbis | yes | no | The common compressed format for game music and many asset packs |
| MP3 | yes (done in A3: minimp3 ported) | no | Patents are gone; the music people already have |
| Opus | not planned | no | Large to write; only if voice chat ever needs it |

- `std::audio::decode(bytes)` sniffs the format (as `std::image::decode`) and returns a `sound` (a `buffer` plus loop points and markers from WAV `smpl`/`cue` chunks or Vorbis comments).
- `std::audio::decoder`: streaming decoding from a `std::reader` in blocks, with `seek(frame)`, for music and long ambiences.
- Fuzz tests on every decoder (they read files from the internet); conformance files for FLAC and Vorbis.
- **Done when:** the conformance sets decode bit-exactly (FLAC) or within the reference decoder's tolerance (Vorbis), and decoding a 3-minute Vorbis song takes well under a second.

### A4 Mixer (L)
- `std::audio::mixer` owns a stream (or is driven by one the program owns) and mixes **voices**: a voice plays a `sound` (shared, never copied) or a streaming source, with volume, pan, pitch, loop (whole or between loop points), start delay, fades, and a priority.
- **Control without locks:** the game thread calls `play`, `set_volume`, `stop`, ...; these become commands in the ring, applied at the next block. A `voice` handle is a `std::handle` (a stale one does nothing). Changes are smoothed over a few milliseconds so nothing clicks.
- **Sample-accurate timing:** `play_at(stream_time)` for music and rhythm, clocks read on both sides.
- **Buses:** a tree (master ← music, effects, voice, UI, ...), each with volume, mute, solo and an effect chain; voices go to a bus. Meters (peak, RMS) come back through a ring, for UI meters.
- **Voice limits:** a maximum of real voices; the quietest or lowest-priority ones become **virtual** (they keep their time, cost nothing, come back when they matter); per-sound limits (no 40 identical footsteps).
- Sounds' memory: `sound` is reference counted and freed off the audio thread (`std::retire_queue`).
- **Done when:** 200 voices mix in under 10 % of a core, an offline test checks the mix sample by sample against a reference, and changing volume 1000 times a second gives no clicks.

### A5 Effects (M-L)
- `std::audio::effect` (an interface: `process(mut buffer_view, block_info)`, parameters as plain fields read through reflection, so tools get sliders for free from `std::ui` forms).
- In the box: gain, pan, biquad filters (low-, high-, band-pass, shelves, peak; the underwater muffle), a **three-band filter** (low, mid, high gains with fixed crossovers: what a wall or a door does to a sound), delay, chorus, a reverb (a feedback delay network with size, pre-delay, early reflections, and its **decay time per band**, so a measured room can drive it), a compressor and limiter (the master bus never clips), a ducker (music drops under dialogue), a distortion for engines and radios.
- **Convolution reverb:** an impulse response (a `sound`) applied with uniformly partitioned FFT convolution, the long tail on a worker one block ahead; the impulse response may be swapped while playing (crossfaded). For recorded spaces and for responses a program computes (ray traced, see A6).
- Parameters are smoothed and may be automated sample-accurately (`set_at(stream_time, value)`, ramps).
- SIMD where profiles say so.
- **Done when:** every effect has an offline test against measured curves (a filter's response from the spectrum helper, a reverb's decay time), and a chain of five effects on ten buses costs under 5 % of a core.

### A6 3-D sound (M)
- `std::audio::listener` (a `transform`, velocity) and voices as **emitters**: position, velocity, an attenuation curve (inverse, linear, custom curve, with minimum and maximum distance), cones, spread for large sources.
- Panning for the device's layout: stereo by equal power, surround by vector base amplitude panning; Doppler through the resampler's smooth ratio; air absorption as a distance low-pass.
- Hooks for the world, which the engine fills (zones, raycasts, or ray traced sound): std does the sound, the engine knows the world.
  - per voice: a **gain per band** for what is in the way (occlusion and transmission), an **apparent position** that may differ from the emitter's (heard through the doorway, not the wall) with its extra delay, and **sends** to any number of reverb buses;
  - per voice, optional: up to N **extra paths** (a delay, a gain per band and a direction each: early reflections as delayed, filtered, panned copies of the same voice, cheap because they share its decoding and resampling);
  - every one of these values smoothed when it changes (they arrive a few times a second from a slow tracer, never as steps).
- None of this assumes how the values were found: zones, physics rays and GPU ray tracing all fill the same fields (Gluttony's audio roadmap, S7 and S8).
- Positions in `f64` or relative to the listener, so a sound a million meters from the origin doesn't jitter (as the renderer's tiles).
- HRTF for headphones later in A9 (it needs a measured data set with a license that allows shipping it).
- **Done when:** a source circling the listener pans smoothly at any speed, Doppler is right within 1 % in the offline test, and 100 moving emitters cost little more than 100 still ones.

### A7 More backends (M each)
- **PipeWire** (native, libpipewire-0.3): low latency, the system's device list and changes (a headset plugged in: follow the default), names users recognize.
- **PulseAudio** (libpulse) where PipeWire isn't there, if ALSA through the Pulse plugin isn't good enough.
- **Windows WASAPI** (shared mode, event driven; device changes through `IMMNotificationClient`) when Edax builds for Windows.
- **No Apple platforms.** macOS and iOS are out of scope: no Core Audio backend.
- The default choice order per system, overridable (`system::start_with(backend)`), and every backend through the same offline tests via a recorded-callback harness.

### A8 Streaming and music (M)
- Streaming voices fed by a `decoder` on a worker thread (`std::thread_pool`), a few blocks ahead, never touching the file system on the audio thread.
- Music helpers: seamless loops (decoder priming and the encoder's delay handled), crossfades, transitions on the next bar or beat (`play_at` with a tempo), layers that fade in and out together (adaptive music).
- **Done when:** a 10-minute song streams with constant memory and loops without a gap, and a transition lands on the beat in the offline test.

### A9 Reach
- **Capture:** input streams (microphones), for voice chat or recording in tools.
- **HRTF** binaural rendering for headphones.
- **Procedural audio:** oscillators, noise, envelopes, a small synth voice: engines, wind and UI sounds made from parameters instead of files.
- **Compile-time decoding** of embedded sounds once the fast evaluator lands (as fonts and images).
- **A node graph** of effects in tools (`std::ui::nodes::graph` already lists audio graphs as a use).
- MIDI input, if someone asks.

---

## 4. Testing

- Every layer runs on the **offline device**: the test renders a number of frames and checks numbers (RMS, peaks, a spectrum, sample-by-sample comparison with a reference rendered once and kept as WAV), never by ear.
- A **thread-sanitizer** run of the mixer with a game thread hammering commands.
- The **allocation check** on the audio thread is on in every test.
- `example/audio` for listening: a tone, files, a mixer with meters, a 3-D scene with a moving source.

---

## 5. Open questions

1. **Where the mixer runs.** Mixing inside the device callback has the lowest latency; mixing on a worker one block ahead and handing finished blocks to the callback keeps the callback trivial and lets the mixer use the thread pool. Proposal: inside the callback, with the option to pre-render for heavy effect chains.
2. **A compile-time real-time check.** `@std::realtime` on a function: the compiler refuses calls that may allocate, lock or block (known from std's own annotations). Worth it if more of std grows real-time users (audio, input, networking); the debug `no_allocator` check covers the common slip until then.
3. **Cooked format.** QOA for short sounds (fast, small, good enough for effects) and Vorbis for music, or Vorbis for everything (smaller, slower). Proposal: the engine's importer chooses per sound; std offers both.
4. **Shared library loading.** Settled in A0: `std::c_library` got `table<T>()` (a binding filled by reflection), which std::audio uses; `std::windowing::x11` can switch to it when it is next touched, so there is one loader.
5. **A third-party backend.** A program that wants FMOD or Wwise uses them through C++ interop and skips `std::audio`; std's job is to be good enough that most don't have to. The engine keeps audio behind a plugin so either can be used.
