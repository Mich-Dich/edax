# Sound on screen: `std::ui::audio`

A level meter and a waveform view as widgets of `std::ui::immediate`, for mixers in tools, debug overlays and sound editors. A program that names `std::ui::audio` gets them, and std::audio with them.

## Rules

### Level meters
`w.level_meter(label, level, meter_options{})` draws one meter across the scope and returns what it shows (`meter_reading`).

- **Input:** `level` is a `std::audio::meter`, usually `mix.level(bus)` once a frame.
- **Scale:** in dB of full scale, from `floor_db` (-60) to `ceiling_db` (+6). The bar is in the theme's success colour up to `warn_db` (-6), in the warning colour up to 0 dB and in the danger colour above.
- **What it shows:**
  - The RMS is the solid bar; the peak is a lighter bar behind it.
  - The highest recent peak is a line. It holds for `hold_seconds` (1.5) and then falls.
  - Bars rise at once and fall at `fall_db_per_second` (24), timed by the frame's `dt`.
- **Clip lamp:** a sample over full scale lights a lamp at the meter's right end. It stays lit until the meter is clicked.
- **Testing:** `next_reading(last, level, dt, options, mut held_for)` is the same step without drawing, for tests and for meters drawn some other way. `decibels` and `scale_position` convert for custom drawing.

### Waveforms
`w.waveform(label, sound, waveform_options{})` draws a `buffer`; `w.waveform_of(label, samples, channels, rate, options)` draws interleaved samples.

- **What it shows:** each channel gets a lane, one above the other. Each pixel column shows the lowest and the highest sample of its frames, so no peak is lost at any zoom.
- **Options:** `from` and `to` (in seconds) show a part of the sound; `playhead` draws a line at a time.
- **Result:** it returns the time under the cursor while the mouse is held on it, for seeking and scrubbing.
- **Cost:** the columns are worked out once and kept with the widget until the sound, the shown part or the width change. A ten-minute stereo song at 48 kHz takes about 0.3 s in the first frame and 0.2 ms in each frame after that (release build). The check for a change looks at the sound's length and 64 of its samples, so a program that changes samples in place in a way the check misses should change `from` or the label.
- `column_range(samples, channels, channel, first, last, columns, mut out)` is the reduction alone.

## Example
```edax
namespace uia = std::ui::audio;

{
    mut im::scope w = f.window("Mixer", ui::rect{ .x = 20.0, .y = 20.0, .width = 360.0 });
    w.level_meter("Master", mix.level(std::audio::bus::master()), uia::meter_options{});
    w.level_meter("Music", mix.level(music), uia::meter_options{});
    match (w.waveform("Song", song, uia::waveform_options{ .playhead = std::some(position) })) {
        std::some(t) => position = t,
        std::none => {},
    }
}
```

## Rationale
- **A separate module:** the widgets live in `std::ui::audio` rather than in std::audio, so a game that plays sound doesn't load the UI, and a tool that draws plots doesn't load the mixer.
- **Peaks kept:** the lowest and highest sample per column are used, as in `std::ui::plot`, because averaging hides the clicks a sound editor is used to find.
- **Ballistics in seconds:** the falling and holding are timed by the frame's `dt`, so a meter reads the same at 30 and 240 frames a second.
