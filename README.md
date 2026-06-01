# dual-microphone-pure-data — Dual-Mic Pure Data Instrument

Two-channel live performance instrument. Left mic feeds a continuous circular looper with long Schroeder reverb. Right mic feeds a staccato snippet engine that rhythmically chops and gates the incoming audio, driven by Ableton's MIDI clock.

## File Structure

```
patches/
├── main.pd               # Root: stereo I/O, MIDI clock, master mix, plugdata params
├── left_reverb_loop~.pd  # Left channel: freeze-looper + Schroeder reverb
├── right_staccato~.pd    # Right channel: circular delay + MIDI-clock staccato snippets
├── reverb_schroeder~.pd  # Vanilla Schroeder reverb (4 comb + 2 allpass)
└── env_asr~.pd           # Reusable ASR envelope (delay-chain, hvcc-safe)
presets/
├── 1.json                # Ambient Wash
└── 2.json                # Glitch Storm
```

> **Note:** abstraction filenames include the `~` suffix (e.g. `left_reverb_loop~.pd`). This is required — plugdata and Pd look for the filename that matches the object name exactly, tilde included.

## Running in plugdata standalone

1. Download and install [plugdata](https://plugdata.org) (free desktop app)
2. File → Open → `patches/main.pd`
3. Set your audio device: click the **audio icon in the bottom toolbar** of the plugdata window — this opens the device selector. Pick your interface and ensure at least 2 input channels are active.
   - Interface input 1 → `[adc~ 1]` → left reverb loop
   - Interface input 2 → `[adc~ 2]` → right staccato
4. `[param]` objects appear as on-screen sliders automatically

## Running in Ableton (plugdata VST3)

1. Install plugdata as a VST3/AU plugin
2. Create an Audio track in Ableton with stereo input from your audio interface (L = left mic, R = right mic)
3. Add plugdata as an insert on the track; open `patches/main.pd`
4. In Ableton Preferences → MIDI: enable **Sync** on IAC Bus 1
5. On the plugdata track, set **MIDI From** to IAC Bus 1 — this feeds MIDI clock ticks to `[midiin]`

## Running on Raspberry Pi (standalone Pd)

```bash
jackd -d alsa -d hw:1 -r 44100 -p 64 -n 3 &
pd -nogui -jack -open /path/to/dual-microphone-pure-data/patches/main.pd
```

MIDI clock: connect Ableton → USB MIDI interface → RPi, Pd picks it up via `[midiin]`.

For hardware control, uncomment the `[netreceive 9002 1]` block in `main.pd` (same UDP FUDI pattern as `midi_effects_pedal/`).

## Controls

| Parameter | Range | Default | Description |
|-----------|-------|---------|-------------|
| `hap_freeze` | 0/1 | 0 | 1 = stop recording left loop, hold current content |
| `hap_loop_len_s` | 1–32 | 8 | Left loop length in seconds |
| `hap_reverb_size` | 0–1 | 0.7 | Reverb room size / RT60 |
| `hap_reverb_damp` | 0–1 | 0.5 | Reverb HF absorption |
| `hap_reverb_wet` | 0–1 | 0.85 | Reverb wet/dry mix |
| `hap_subdiv` | 6/12/24 | 6 | MIDI clock ticks per staccato trigger (6=16th, 12=8th, 24=quarter) |
| `hap_snip_hold_ms` | 10–300 | 100 | Staccato snippet sustain length (ms) |
| `hap_stac_run` | 0/1 | 0 | Enable staccato engine |
| `hap_left_mix` | 0–1 | 0.7 | Left channel output level |
| `hap_right_mix` | 0–1 | 0.7 | Right channel output level |
| `hap_master` | 0–1 | 0.8 | Master output gain |

## Patch Architecture

```
adc~ 1 (left mic) → left_reverb_loop~ → *~ hap_left_mix  ─┐
adc~ 2 (right mic) → right_staccato~  → *~ hap_right_mix ─┤→ +~ → *~ master → dac~ 1 2

midiin → sel 248/250/252 → tick counter → mod hap_subdiv → s hap_clock_tick
```

### Left channel (`left_reverb_loop~.pd`)
- Continuously records to a 32-second delay line (`delwrite~`)
- `hap_freeze=1` gates the input to 0 — freezes the captured content in the buffer
- `vd~` reads back at `hap_loop_len_s * 1000` ms — always one loop length behind the write head, creating a seamless loop
- Output → `reverb_schroeder~` (vanilla Schroeder: 4 comb + 2 allpass delay lines)
- Wet/dry controlled by `hap_reverb_wet`

### Right channel (`right_staccato~.pd`)
- Continuously records to a 4-second delay line (`delwrite~`)
- Each MIDI clock subdivision (via `r hap_clock_tick`), gated by `hap_stac_run`:
  - Picks a random lookback position (100–2999 ms into the buffer)
  - Gates a snippet via `env_asr~` (10ms attack, `hap_snip_hold_ms` sustain, 30ms release)

### Reverb (`reverb_schroeder~.pd`)
Vanilla Pd only — no externals. 4 parallel comb filters (29.7, 37.1, 41.1, 43.7 ms) → 2 series allpass filters (5.0, 1.7 ms). Feedback gain controlled by `hap_reverb_size` and `hap_reverb_damp`.

### Envelope (`env_asr~.pd`)
Attack-Sustain-Release envelope using `[line~]` with delay-chain timing. Hvcc-safe (no dynamic message building). Inlets: bang, attack_ms, hold_ms, release_ms.

## Portability Notes

All patches use vanilla Pd objects only. `[param]` objects (plugdata-specific) are isolated to `main.pd` — in plain Pd they become ignored unknown objects. Sub-patches use `[r name]` to receive values regardless of host.

For Daisy Seed deployment via plugdata's Heavy (hvcc) export: all objects in sub-patches are hvcc-compatible. Only `main.pd` needs modification (replace `[param]` with pot/CV reads, remove `[midiin]` and implement clock via hardware timer).
