# Sound: `std::audio`

`std::audio` plays sound: a stream calls a program's function on an audio thread of its own, a block of samples at a time, and hands the samples to a device. Around it, it keeps sound in memory (buffers, sample formats, channel layouts, resampling, measurements) and reads sound files (WAV, QOA, FLAC, Ogg Vorbis, MP3; whole or a block at a time) and writes them (WAV, QOA). It is written in Edax, with no outside library; the system's sound library is loaded when the program starts a system (not linked), so a program that uses it builds like any other and gets an error value on a machine without sound. The module is loaded when a program names `std::audio`. What comes next (a mixer, effects, 3-D sound) is planned in [draft 36](../../drafts/36-audio-roadmap.md); this page is what exists.

## Rules

### Systems
| Name | What it is |
|---|---|
| `std::audio::system::start()` | The platform's backend. On Linux that is PipeWire (`libpipewire-0.3.so.0`) when its server answers, else ALSA (`libasound.so.2`; on PulseAudio desktops its ALSA plugin plays). `error::library_missing` without either. The environment variable `EDAX_AUDIO` (`pipewire`, `alsa` or `null`) picks one instead, without changing the program |
| `std::audio::system::start_with(backend)` | That backend, or `library_missing` when it isn't there (for PipeWire: when its server doesn't answer either) |
| `std::audio::system::null()` | A system whose streams play nowhere and keep time: their functions are called at the stream's rate. A program runs the same on a machine without sound, or in a test that wants real time |
| `audio.kind()` | `backend::pipewire`, `backend::alsa` or `backend::null` |
| `audio.devices()` | `std::darray<device_info>`: `id` (what `stream_options.device` takes), `name` (what people recognize), `output`, `input`. On PipeWire these are the outputs (sinks): their node names as ids and their descriptions as names ("Built-in Audio Analog Stereo"). On ALSA they are the PCMs: `"default"`, `"hw:CARD=PCH,DEV=0"`, .... The null system lists one device, `"null"` |

### Streams
- `audio.open_output(options, fill)` opens an output and starts calling `fill` on the stream's audio thread: `std::result<std::audio::stream, std::audio::error>`.
- `fill` is any callable that can go to another thread (`std::sendable`), usually a lambda with `mut` captures, which are its state (a phase, a voice, the reading end of a ring). It is called as `fill(samples, info)`:
  - `samples` is a `std::span<mut f32>` of `info.frames * info.channels` samples, interleaved (left, right, left, right, ...), from -1 to 1, zeroed before each call. What it leaves there is played.
  - `info` is a `block_info`: `frame` (the stream's frames before this block: its clock), `frames`, `rate`, `channels`.
- `stream_options`: `device` (empty: the default), `rate` (48000), `channels` (2), `block` (256 frames per call), `blocks_buffered` (3: the latency), `realtime` (true: ask for real-time scheduling of the audio thread), `realtime_priority` (70, `SCHED_FIFO`), `reopen` (true: see `lost`), `check_allocations` (true: see the audio thread's rules), `name` (the thread's). Out of range (1 to 32 channels, 8 to 384 kHz, blocks of 16 to 16384 frames, 2 to 64 of them buffered) is `error::format_unsupported`.
- The device plays the rate and channels asked for: PipeWire and ALSA convert when the hardware can't. Samples go to it as `f32` when it takes them, else as 32- or 16-bit integers (clipped).
- **On PipeWire, the server decides the block.** `block` is the latency asked for (`node.latency`), but `fill` is called with the server's block (its quantum, which the busiest client sets). `info.frames` may differ from `block` and from one call to the next, so functions go by `info.frames`. The mixer and every example do.
- **The threads.** On PipeWire, `fill` runs on PipeWire's real-time thread, inside its callback. The stream's own thread only holds the connection until `stop`. PipeWire follows the system's default output by itself (a headset plugged in), or the device named in `options.device`. A stream whose server fails is `lost`, and stays lost (no `reopen`): the server is gone.
- `stream.format()` is what it plays: `stream_format` with the backend, `rate`, `channels`, `block`, `buffered` (frames the device holds) and `device_format` (`sample_format::float32`, `int32`, `int16`).
- `stream.state()`: `running`, `stopped`, or `lost`: the device went away or failed (a USB headset pulled). Nothing is heard, but the function is still called at the stream's rate (the program's sound keeps its time), and with `reopen` the device is opened again every half second: once it is back, the stream is `running` again. Without `reopen` it stays lost, and the program may open another stream.
- `stream.frames_played()`, `stream.underruns()` (how often the device ran out of samples), `stream.realtime()` (whether the audio thread got real-time scheduling: the system may refuse it).
- `stream.stop()` ends the audio thread (waiting for it) and closes the device; destroying the stream stops it.

### Inputs (capture)
- `audio.open_input(options, take)` opens an input and calls `take(samples, info)` on the stream's audio thread with each block captured. `samples` is a `std::span<f32>` of `info.frames * info.channels` samples, interleaved, from -1 to 1. Like an output's function, it runs under the audio thread's rules: it never waits and doesn't allocate. It hands the samples on through a ring.
- The device:
  - `options.device` empty means the default microphone.
  - On PipeWire, an output's id records what that output plays (its monitor).
  - On ALSA, any capture PCM works.
  - The null system's inputs capture silence at the stream's rate.
- `devices()` marks inputs with `input`: PipeWire's sources, ALSA's capture PCMs.
- `underruns()` counts overruns: blocks the device dropped because `take` was late. `frames_played()` counts the frames captured.

### Errors
`std::audio::error`: `library_missing`, `no_device`, `device_busy`, `format_unsupported`, `thread_failed`, `platform_error`; `std::audio::error_text(e)` says it in words. ALSA's own messages on the error output are turned off.

### The audio thread's rules
- The function must not wait: no locks, no files, no allocation, nothing that may block. A late block is an underrun, which people hear as a click.
- In every build mode but `release`, the heap is banned while the function runs (`std::no_allocations`, see [Allocators](../memory/allocators.md)): an allocation or a free in it panics at once, instead of clicking once a week. `stream_options{ .check_allocations = false }` turns that off (a prototype that prints from the function).
- What it needs from other threads comes through a ring; sounds are decoded, converted and resampled before (below), and the function only copies and mixes.

### Rings
- `std::audio::ring<T>::make(capacity)` makes a wait-free queue between exactly two threads and returns its ends: `(ring_writer<T>, ring_reader<T>)`. Its room is `capacity` rounded up to a power of two, allocated once. Each end keeps its own count and the other end's position as last seen, and reads the shared position only when the ring looks full (writer) or empty (reader), so the two threads rarely share a cache line.
- `writer.push(value)`: `error(value)` when the ring is full (the value comes back); `writer.room()`.
- `reader.pop()`: the oldest value or `none`; `reader.length()`.
- Neither end ever waits or allocates. Each end is `std::sendable` (when `T` is) and moves to its thread; neither is shareable, and neither can be cloned: one writer, one reader. Values left in the ring are destroyed with the second end to go.

### Offline streams
- `std::audio::offline(options, fill)` is a stream no device plays: `std::audio::offline_stream<F>`. `s.render(frames)` calls `fill` on the calling thread in blocks of `options.block` frames (the last one shorter) and returns the samples, interleaved. `s.frames_played()`, `s.format()`.
- For tests (the output checked by numbers, not by ear) and for writing sound into a file.

### Buffers and sample formats
- `std::audio::buffer`: `rate`, `channels` and `samples` (`f32`, interleaved). `buffer::silent(rate, channels, frames)`, `frames()`, `duration()`, `at(frame, channel)`, `channel(c)` (one channel's samples), `slice(from, to)`.
- From files' and devices' formats to `f32`: `from_uint8` (128 is silence), `from_int16`, `from_int24` (packed bytes), `from_int32`, `from_float64`. And back: `to_uint8(samples, dither, seed)`, `to_int16(samples, dither, seed)`, `to_int24`, `to_int32`, clipped. The scale is the format's negative full scale both ways (`-32768` is `-1.0`), so an integer converted to `f32` and back is the same integer.
- Dither (16 bits and fewer): triangular noise of one step, so quiet sounds fade into noise instead of distorting. It is seeded: the same input and seed give the same output.
- `deinterleave(samples, channels)` and `interleave(channels)`.
- `layout_of(channels)`: `mono`, `stereo`, `quad`, `surround_5_1`, `surround_7_1` or `other`, in WAV's channel order (front left, front right, centre, LFE, back left, back right, side left, side right).
- `remix(buffer, channels)`: mono to more puts the signal in front left and right; stereo to mono averages; 5.1 and 7.1 to stereo mix the centre and surrounds in at -3 dB and leave the LFE out; other counts keep channels by position. Levels are not normalized (a loud surround mix can clip in stereo).

### Resampling
- `std::audio::resampler::make(channels, from_rate, to_rate, quality)` changes the rate of interleaved samples a block at a time: `process(input, mut output)` appends what is ready, `finish(mut output)` the rest at the input's end, `reset()` starts over. Output frame n is input frame n × step: no delay. Blocks of any size give the same samples as one call.
- `resample(buffer, rate, quality)` does it in one go: `round(frames × rate / from_rate)` frames.
- Qualities: `fast` (linear: far-away voices, previews), `good` (windowed sinc, 16 taps a side), `best` (32 taps a side). A 1 kHz sine from 44.1 to 48 kHz is within -55 dB, -85 dB and -110 dB of the exact sine. The cutoff follows the lower rate, so going down filters what the new rate can't hold.
- `set_ratio(r)` plays the input r times as fast (pitch, Doppler): it changes the step, not the filter, so make the resampler for the highest ratio it will see.
- `process` allocates only when its input is larger than any before: give it a first block as large as the largest and it is fit for the audio thread.

### Measuring
- `peak(samples)`, `rms(samples)` (0.707 for a full-scale sine), `decibels(level)` (relative to full scale), `zero_crossings(samples, channels, channel)`.
- `spectrum(samples, channels, channel, size)`: the magnitudes of the first `size` frames (a power of two) in `size / 2 + 1` bins of `rate / size` Hz, Hann-windowed; a full-scale sine on a bin measures about 0.5.
- Tests check sound by these numbers, not by ear.

### Files
| Function | Does |
|---|---|
| `decode(file)` | A WAV, QOA, FLAC, Ogg Vorbis or MP3 file, told apart by its first bytes (MP3: frame headers that follow each other within the first 64 KB, after ID3v2 tags): `std::result<sound, decode_error>` |
| `decode_wav(file)` | PCM 8 (unsigned), 16, 24, 32 bits; float 32 and 64 bits; `WAVE_FORMAT_EXTENSIBLE`; the loop of a `smpl` chunk. A `data` chunk longer than the file (a file cut short) keeps the frames that are there, as players do |
| `decode_qoa(file)` | [QOA](https://qoaformat.org), files and streams without a length |
| `decode_flac(file)` | FLAC: every subframe type (constant, verbatim, fixed and LPC prediction up to order 32), Rice and escaped residuals, the stereo decorrelations, wasted bits, 4 to 32 bits a sample, variable block sizes. The same integers as the reference decoder. Loop points from the Vorbis comments. ID3v2 tags in front of the file (taggers, provenance stamps: `id3_size`) are skipped. A frame cut short is `damaged` |
| `decode_vorbis(file)` | Ogg Vorbis: the first logical stream of the Ogg file; codebooks, floor 1, residues 0 to 2, channel coupling, the inverse MDCT and the windows' overlap; channels put in WAV's order (Vorbis puts the centre second). The length from the last page's granule position, loop points from the comments. Within float rounding of libvorbis and ffmpeg (about -135 dB). Only whole pages are read from a file cut short. Floor type 0 (encoders from before 2001) is `unsupported` |
| `decode_mp3(file)` | MP3: MPEG-1, 2 and 2.5 Layer III, every block type, the bit reservoir, mid/side and intensity stereo, free format. A port of [minimp3](https://github.com/lieff/minimp3) (CC0) and its tables; the ISO compliance streams decode at 108 to 134 dB PSNR (96 is the bar). ID3v2 tags in front, ID3v1 and APEv2 tags at the end and junk before the first frame are skipped. A LAME/Xing frame gives the length and the encoder's delay and padding, which are cut: gapless, the same frames as the source (and as ffmpeg). A stream switching between mono and stereo plays as stereo. Changing sample rates and Layers I and II are `unsupported` |
| `encode_wav(sound, encoding)` | `wav_encoding::uint8`, `int16`, `int24`, `int32` or `float32`; 16 bits and fewer dithered (seeded: the same sound gives the same file); more than 2 channels as `WAVE_FORMAT_EXTENSIBLE` with their layout's speaker mask; the loop as a `smpl` chunk |
| `encode_qoa(sound)` | QOA: 3.2 bits a sample, following the reference encoder (qoa.h by Dominic Szablewski, MIT) to the byte (its search for scale factors, its weight penalty, its 32-bit arithmetic); loops not kept (QOA has no place for them) |

- `sound` is a `buffer` (`audio`) and an optional `loop_range` (`start`, `end`: frames played again and again).
- `decode_error`: `wrong_format`, `damaged`, `unsupported` (WAV's ADPCM, mu-law, ...), `too_large` (above 4 hours at 48 kHz or 64 channels); `decode_error_text(e)`.
- Loop points in FLAC and Ogg Vorbis come from their comments, as game music carries them: `LOOPSTART` with `LOOPLENGTH`, or `LOOPEND` (the loop's last frame), in frames.
- QOA is the format for games' short sounds: about a fifth of 16-bit WAV, decoded faster than the file is read, around 45 to 50 dB signal to noise. Ogg Vorbis is for music (about a tenth of QOA); FLAC for lossless sources; WAV for tools and tests.
- Speed (release, one core): 10 minutes of stereo decode in about 2.4 s (Vorbis), 1.3 s (MP3), 1.2 s (FLAC).

### Reading a file a block at a time
```edax
mut std::audio::decoder music = std::audio::decoder::open(std::filesystem::read_bytes(path)?)?;
mut std::darray<f32> block = default;
usize got = music.read(4096, mut block)?;      // appends up to 4096 frames; 0 at the end
music.seek(music.loop().expect("a loop").start)?;
```
- `decoder::open(file)` keeps the file's bytes and decodes as it is read: a few MB of Vorbis or MP3 instead of 200 MB of samples for 10 minutes of music. WAV, QOA, FLAC, Ogg Vorbis and MP3.
- `rate()`, `channels()`, `length()` (frames, when the file says), `loop()`, `position()` (the next frame `read` gives).
- `read(frames, mut out)` appends up to `frames` frames and returns how many: fewer only at the end. It gives exactly the samples `decode` would.
- `seek(frame)` continues from `frame`: WAV at once, QOA from the frame holding it, FLAC from its nearest seek point. Vorbis starts from the packet that begins the page before `frame`, and MP3 from a few frames before it (enough for the bit reservoir and the overlap). Their first seek walks the file once, reading only page headers and two bits of each packet, or the frame headers, so it can find those places by bisection. The samples after a seek are the same, to the bit, as decoding from the start gives. In a 10-minute file, a seek takes at most about 5 ms (Vorbis) or 0.3 ms (MP3) in a release build, where decoding from the start took 2.5 s and 1.4 s. Past the end, at the end.
- Not for the audio thread: decoding allocates. A worker reads ahead and hands blocks over through a ring (`example/audio.ed --stream`).

## Example
```edax
std::audio::system audio = std::audio::system::start()?;
(std::audio::ring_writer<f32> pitch_in, std::audio::ring_reader<f32> pitch_out) = std::audio::ring<f32>::make(16);
std::audio::stream tone = audio.open_output(std::audio::stream_options{},
    [mut phase = 0.0f32, mut hertz = 440.0f32, mut move pitch_out](std::span<mut f32> samples, std::audio::block_info b) {
        while (true) {                                          // the latest pitch the game sent
            match (pitch_out.pop()) {
                std::some(h) => { hertz = h; },
                std::none => break,
            }
        }
        for (usize i : 0..cast<usize>(b.frames)) {
            f32 v = 0.2 * std::math::sin(std::math::rad(phase));
            samples[i * 2] = v;
            samples[i * 2 + 1] = v;
            phase += 6.2831853 * hertz / cast::round<f32>(b.rate);
        }
    })?;
mut std::audio::ring_writer<f32> pitch = move pitch_in;
_ = pitch.push(660.0);                                          // from the game thread, never waiting
```
```edax
// a file made ready for a 48 kHz stereo stream before the stream starts
std::audio::sound hit = std::audio::decode(std::filesystem::read_bytes(std::filesystem::path::from("hit.qoa"))?)?;
std::audio::buffer ready = std::audio::resample(std::audio::remix(hit.audio, 2), 48000, std::audio::resample_quality::best);
```
`example/audio.ed` plays a short tune this way, or a file with `--file`. Many sounds at once, on buses, go through a mixer: [std::audio::mixer](mixer.md); sounds made from parameters (an engine, wind, synth notes) are [generators](synth.md); filters, reverbs, compressors and the rest are [effects](effects.md); voices placed in a 3-D world are [Sound in 3-D](spatial.md). `tests/action/run/std_audio.ed` checks streams, rings and the null system without a sound card; `std_audio_samples.ed` the conversions, the resampler, the spectrum and WAV and QOA; `std_audio_files.ed` FLAC, Ogg Vorbis and MP3 against ffmpeg's decodes, and the decoder's blocks and seeks; `no_allocations.ed` the heap ban.

## Rationale
- **The device calls the program (pull), not the other way around.** That is what every low-latency sound API is underneath; a program that wants to push writes into a ring its function reads, which is easy to build on top. The reverse isn't.
- **A function with `mut` captures, not a `std::function`.** Every audio callback has state (a phase at least), and a `std::function` can't hold a lambda that changes its captures. `open_output` is a template, like `std::thread::spawn`; the callable moves into the audio thread and the stream itself stays one type.
- **`f32` inside, always.** Integer formats exist only at the device's edge; the function never deals with them.
- **Loaded, not linked.** As `std::windowing` does with X11: no build setup, no link failure on a machine without ALSA, an error value instead. `std::c_library::table<T>()` fills the binding by reflection.
- **PipeWire first, ALSA everywhere.** PipeWire is the sound server of today's Linux desktops. Talking to it directly gives its own latency, the devices by the names users see, and the default device followed when it changes. ALSA plays on every Linux, including PulseAudio desktops through their plugin, so there is no PulseAudio backend. Apple platforms are out of scope.
- **The format parameter built by hand.** PipeWire's format is a SPA pod, which libspa builds with inline functions a dynamically loaded library doesn't have. `std::audio::pipewire::float_format` writes the same words, and a test compares them with what libspa 1.0 builds.
- **A null system and offline streams.** Programs and tests run the same without a sound card; tests check numbers (an RMS, zero crossings, sample by sample), not ears.
- **QOA, FLAC, Vorbis and MP3 in plain Edax.** No outside library to build or ship, as with images. QOA for effects (compact, trivially fast), Vorbis for music, FLAC for lossless sources, MP3 because that is what people's music is (its patents are gone); Opus is left out (large, and games rarely need it). The MP3 decoder is minimp3's, ported: a decoder that already passes the compliance streams beats a new one.
- **A decoder over the file's bytes, not over a reader.** Music files are a few MB; what must not be in memory at once is their decoded samples. Reading the bytes in one go keeps the decoders simple and seeking cheap.
- **The heap ban in debug builds, not a compile-time check.** It catches every allocation, through any library, with no annotations; a compile-time `@std::realtime` remains an open question (draft 36).
- **Rings in `std::audio` for now.** They are the only safe way to talk to the audio thread. Other real-time users (input, networking) may later want them as `std::` names of their own.
