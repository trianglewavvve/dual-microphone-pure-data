# dual-microphone-pure-data — CLAUDE.md

Two-channel live performance instrument. See `README.md` for setup + install details; this file covers architecture and cross-file contracts.

## Signal flow

```
Interface In 1 (L) ─▶ [adc~ 1] ─▶ left_reverb_loop~ ─▶ Schroeder reverb ─▶ [dac~ 1]
Interface In 2 (R) ─▶ [adc~ 2] ─▶ right_staccato~ ─▶ MIDI-clock gates ─▶ [dac~ 2]
                                        ▲
Ableton IAC Bus 1 ─────────▶ [midiin] ──┘ (24 ppqn clock)
```

Left = continuous ambient wash. Right = rhythmic, clock-quantized.

## Patches — abstraction naming rule

Every DSP abstraction filename **must** include the `~` suffix (e.g., `left_reverb_loop~.pd`). Pd and plugdata resolve object names to filenames literally — omitting the `~` breaks the object lookup. Don't rename without accounting for this.

- `main.pd` — root: stereo I/O, MIDI clock in, master mix, plugdata `[param]` sliders exposed to VST host
- `left_reverb_loop~.pd` — freeze-looper + reverb send
- `right_staccato~.pd` — circular delay + clock-driven gate sequencer
- `reverb_schroeder~.pd` — 4 comb + 2 allpass Schroeder reverb (vanilla, portable)
- `env_asr~.pd` — reusable ASR envelope (delay-chain implementation, hvcc-safe → compiles to Heavy)

## Three run targets

1. **plugdata standalone** — for practice / quick iteration
2. **plugdata VST3 in Ableton** — for performance; MIDI clock via IAC Bus 1 must be enabled on the track's MIDI From
3. **Raspberry Pi (standalone Pd)** — headless deployment
4. **Daisy Seed** (`daisy/dual_mic.cpp` + `daisy/Makefile`) — planned firmware target. Uses hvcc-compiled patches, hence the "hvcc-safe" constraint on env_asr~ (no `[soundfiler]`, no `[array]` writes at runtime, no `[oconf]` etc.).

## Presets

`presets/1.json`, `presets/2.json` — parameter dumps for the `[param]` objects in main.pd. Named "Ambient Wash" and "Glitch Storm". Load via plugdata's preset panel; new presets follow the same JSON schema.

## Ableton MIDI clock — do not skip

The right-channel staccato engine is **useless without MIDI clock**. If Ableton isn't sending clock (or IAC not wired), the sequencer will hold whatever state it was in and stop advancing. Symptoms: right channel emits one grain and never triggers again. Fix: check Ableton Preferences → MIDI → Sync toggle on IAC Bus 1, and the plugdata track's MIDI From dropdown.
