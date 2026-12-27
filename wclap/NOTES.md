# Wavetable

A WCLAP port of [Wavetable](https://github.com/FigBug/Wavetable) by Roland Rabien (BSD-3-Clause, release v1.0.37), a synthesizer with two
wavetable oscillators. It is not an official build.

Build: `scripts/build-port.sh ../wavetable` in `circuit-forge`. Only the submodule `modules/gin` is needed.

## Other sounds than the original

**All wavetables and presets here are our own.** The original's tables have no licence that allows passing them on, and its 217 presets are
by several people and name no licence, so neither is in this port. Instead there are 28 tables, computed when they are chosen
(`wclap/tables.cpp`: 64 waves of 2048 samples each), and 18 presets that use them (`wclap/presets`).

A preset or session made with the original opens with all its settings. Where it names one of the original's tables, "Pulse Width" or "Sine to
Saw" plays instead; the name stays in the state. Tables the user had loaded from a file are part of the state and play as before.

Own tables come in with the + beside the picture of the waves: wav files with 256, 512, 1024 or 2048 samples per wave, up to 4 MB and 256
waves.

## What works

`check-port.sh` passes. Tried by script in the kit's test page, in Chromium, WebKit and Firefox: all knobs and switches, the tables and own files, the
matrix, the step and gate patterns, presets, the size of the window, reopening the editor, loading a state while a dialog or list is open,
the host pausing the audio.

Natively it sounds identical to the bit with the original if both get our tables and the original gets the fixes below: over 1000 settings, 44.1 to
192 kHz, blocks of 1 to 1000 and of changing size.

One voice takes 0.4 % of one core of an M-series Mac, eight voices with 2 x 8 unison 5 %. At 192 kHz, 40 voices with 2 x 8 unison and all effects need more
than a core.

## What was changed

- Notes ended neither by a reset nor by "All sound off" (CC 120).
- A new table no longer interrupts the sound for a block and no longer ends notes. Files with odd sizes or damaged lengths are refused,
  they were read and written past their end. A table that isn't there no longer leaves the one before playing.
- No memory is taken while playing, except by JUCE's own list of held keys when a key goes down or up.
- Delay: with feedback and cross feedback both near 0 dB it grew without end. Clearing it no longer takes a long time.
- Gate: attack and release on the right side were wrong at other rates than 44.1 kHz.
- The output is limited to just below 100 (+40 dBFS; from 100 up, hosts may play silence), and if a number breaks inside, the plugin starts again from silence instead of staying silent.
- Each effect plays once, also where a damaged state names one twice: a delay behind itself grew without end.
- With Retrig off, the step LFO stood still for the first note of each voice.
- A reset also empties the plate reverb. The original kept a sample in each of its two loops, which then faded for seconds.
- Values that are no numbers are refused in states and presets, also in the modulation matrix.
- The step LFO, the gate, the switches and the matrix aren't parameters of the host. The editor sends them to the engine itself.
- `wclap/gin` has changed copies of some files of Gin, the author's library: no MIDI learn, no checks for updates and news, no folder watcher.
  The icons are drawn anew, as the origin of the original's isn't stated.

MTS-ESP, the exchange of tunings between plugins, needs a system library and is missing. MPE works.

## As in the original

- Unison voices and free oscillators start with random phases, so no two notes are alike.
- Setting a depth by dragging a knob after a click on a modulation source gives 0. Drag the source onto the knob and move the dot beside it.
- Changing the pitch bend range ends held notes.

Not tested: the page in a native host, long sessions, touch, MPE controllers.
