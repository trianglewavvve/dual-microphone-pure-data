//  Measure Looper — Hothouse DSP Pedal (Daisy Seed)
//
//  Continuously records input. At each 4/4 measure boundary the just-completed
//  measure is captured. While new material is recorded, the previous measure
//  plays back simultaneously according to the active mode.
//
//  FS 1 (LED 1): half-speed mode  — last measure plays at 0.5× forward
//  FS 2 (LED 2): backward mode    — last measure plays in reverse at 1×
//  Both active : backward + half speed
//  Neither     : dry pass-through (still recording silently)
//
//  Clock source (auto):
//    USB MIDI clock → 4/4 measure derived from 96 PPQN ticks
//    Internal BPM   → KNOB 1 (60–180), used when no MIDI clock for ≥ 1 s
//
//  ── Controls ──────────────────────────────────────────────────────────────
//  KNOB 1  BPM         fallback tempo (60–180)
//  KNOB 2  Loop level  how loud the loop playback is (dry always on)
//  KNOB 3-5 unused
//  KNOB 6  Master      overall output level
//  TOGGLE 3 Balance    UP=left-heavy  MID=equal  DOWN=right-heavy
// ──────────────────────────────────────────────────────────────────────────

#include "daisysp.h"
#include "hothouse.h"
#include <cstring>
#include <cmath>

using namespace clevelandmusicco;
using daisy::SaiHandle;
using daisy::MidiUsbHandler;
using daisy::MidiUsbTransport;
using daisy::MidiEvent;
using daisy::MidiMessageType;
using daisy::SystemRealTimeType;

static const float SR = 48000.f;

// ── 16-second circular buffer in SDRAM ────────────────────────────────────
static const size_t LOOP_LEN = (size_t)(SR * 16.f);
float DSY_SDRAM_BSS loop_buf[LOOP_LEN];

Hothouse       hw;
daisy::Led     led1, led2;
MidiUsbHandler midi_usb;

static volatile uint32_t midi_ticks = 0;

// ── Mode ───────────────────────────────────────────────────────────────────
static bool fs1_on = false;   // half-speed
static bool fs2_on = false;   // backward

// ── Loop state ─────────────────────────────────────────────────────────────
static size_t write_pos      = 0;
static size_t measure_start  = 0;   // write_pos at the start of the current measure
static size_t pb_start       = 0;   // playback window start in loop_buf
static size_t pb_len         = 0;   // playback window length in samples
static float  pb_phase       = 0.f; // read position within window (fractional)
static bool   loop_active    = false;

// ── Clock state ────────────────────────────────────────────────────────────
static float clock_phase = 0.f;
static int   ppqn_count  = 0;   // PPQN ticks within current 4/4 measure (0–95)

// ── MIDI callback ──────────────────────────────────────────────────────────
static void OnMidiRt(MidiEvent& ev)
{
    if (ev.type == MidiMessageType::SystemRealTime
     && ev.srt_type == SystemRealTimeType::TimingClock)
        midi_ticks++;
}

// ── Capture the just-completed measure as the playback window ──────────────
static void on_measure_boundary()
{
    size_t len = (write_pos + LOOP_LEN - measure_start) % LOOP_LEN;
    // Reject fragments shorter than 200 ms (e.g. the first partial measure
    // after a footswitch press, or a spurious boundary on clock restart)
    if (len > (size_t)(SR * 0.2f)) {
        pb_start     = measure_start;
        pb_len       = len;
        pb_phase     = 0.f;
        loop_active  = true;
    }
    measure_start = write_pos;
}

// ── Audio callback ─────────────────────────────────────────────────────────
void AudioCallback(daisy::AudioHandle::InputBuffer  in,
                   daisy::AudioHandle::OutputBuffer out,
                   size_t                           size)
{
    hw.ProcessAllControls();

    // Footswitches — toggle mode; pressing either resets measure tracking so
    // the first full measure is cleanly captured from this point forward
    if (hw.switches[Hothouse::FOOTSWITCH_1].RisingEdge()) {
        fs1_on = !fs1_on;
        if (fs1_on) { measure_start = write_pos; loop_active = false; }
    }
    if (hw.switches[Hothouse::FOOTSWITCH_2].RisingEdge()) {
        fs2_on = !fs2_on;
        if (fs2_on) { measure_start = write_pos; loop_active = false; }
    }

    float k_bpm    = hw.GetKnobValue(Hothouse::KNOB_1);
    float k_level  = hw.GetKnobValue(Hothouse::KNOB_2);
    float k_master = hw.GetKnobValue(Hothouse::KNOB_6);

    float bpm       = 60.f + k_bpm * 120.f;
    float clock_inc = bpm * 24.f / (60.f * SR);   // PPQN increment per sample

    auto tw3 = hw.GetToggleswitchPosition(Hothouse::TOGGLESWITCH_3);
    float left_gain  = (tw3 == Hothouse::TOGGLESWITCH_DOWN) ? 0.5f : 1.0f;
    float right_gain = (tw3 == Hothouse::TOGGLESWITCH_UP)   ? 0.5f : 1.0f;

    // ── MIDI clock: detect new ticks, fire measure boundary if 96 ticks elapsed ──
    static uint32_t last_midi_tick = 0;
    static uint32_t midi_silence   = 0;
    const  uint32_t MIDI_TIMEOUT   = (uint32_t)SR;  // 1 s

    uint32_t cur   = midi_ticks;
    uint32_t delta = cur - last_midi_tick;

    bool use_internal;
    if (delta > 0 && delta < 200) {   // ignore implausibly large jumps on clock restart
        last_midi_tick = cur;
        midi_silence   = 0;
        use_internal   = false;

        int prev_ppqn = ppqn_count;
        ppqn_count = (ppqn_count + (int)delta) % 96;
        if (prev_ppqn + (int)delta >= 96)
            on_measure_boundary();
    } else {
        if (delta >= 200) {            // clock restart — reset and wait for next boundary
            last_midi_tick = cur;
            ppqn_count     = 0;
        }
        midi_silence += (uint32_t)size;
        use_internal  = (midi_silence >= MIDI_TIMEOUT);
    }

    // ── Per-sample processing ──────────────────────────────────────────────
    for (size_t i = 0; i < size; i++) {
        float sig = in[0][i];

        // Always record regardless of mode
        loop_buf[write_pos] = sig;
        write_pos = (write_pos + 1) % LOOP_LEN;

        // Internal clock: advance PPQN counter, fire measure boundary at 96
        if (use_internal) {
            clock_phase += clock_inc;
            if (clock_phase >= 1.f) {
                clock_phase -= 1.f;
                if (++ppqn_count >= 96) {
                    ppqn_count = 0;
                    on_measure_boundary();
                }
            }
        }

        // ── Playback ─────────────────────────────────────────────────────
        float loop_sig = 0.f;

        if (loop_active && pb_len > 0 && (fs1_on || fs2_on)) {
            if (fs1_on && !fs2_on) {
                // ── Half-speed forward ────────────────────────────────────
                // Advance phase at 0.5 per sample → covers measure in 2× real time.
                // Linear interpolation between adjacent samples.
                size_t i0   = (size_t)pb_phase;
                float  frac = pb_phase - (float)i0;
                size_t r0   = (pb_start + i0) % LOOP_LEN;
                size_t r1   = (pb_start + (i0 + 1) % pb_len) % LOOP_LEN;
                loop_sig    = loop_buf[r0] * (1.f - frac) + loop_buf[r1] * frac;
                pb_phase   += 0.5f;

            } else if (!fs1_on && fs2_on) {
                // ── Backward full speed ───────────────────────────────────
                // Phase advances forward but we read from the end going back.
                size_t ip    = (size_t)pb_phase % pb_len;
                size_t back  = pb_len - 1 - ip;
                loop_sig     = loop_buf[(pb_start + back) % LOOP_LEN];
                pb_phase    += 1.f;

            } else {
                // ── Backward half speed (both footswitches) ───────────────
                float  back_f = (float)(pb_len - 1) - pb_phase;
                if (back_f < 0.f) back_f = 0.f;
                size_t i0     = (size_t)back_f;
                float  frac   = back_f - (float)i0;
                size_t r0     = (pb_start + i0) % LOOP_LEN;
                size_t r1     = (i0 > 0)
                                ? (pb_start + i0 - 1) % LOOP_LEN
                                : (pb_start + pb_len - 1) % LOOP_LEN;
                loop_sig      = loop_buf[r0] * (1.f - frac) + loop_buf[r1] * frac;
                pb_phase     += 0.5f;
            }

            // Wrap phase within the window
            if (pb_phase >= (float)pb_len)
                pb_phase -= (float)pb_len;
        }

        // Dry always present; loop level added on top
        float out_sig = sig + loop_sig * k_level;

        out[0][i] = out_sig * left_gain  * k_master;
        out[1][i] = out_sig * right_gain * k_master;
    }
}

// ── Main ───────────────────────────────────────────────────────────────────
int main(void)
{
    hw.Init();
    hw.SetAudioBlockSize(48);
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    memset(loop_buf, 0, sizeof(loop_buf));

    MidiUsbHandler::Config midi_cfg;
    midi_cfg.transport_config.periph = MidiUsbTransport::Config::INTERNAL;
    midi_usb.Init(midi_cfg);
    midi_usb.StartReceiveRt(OnMidiRt);

    led1.Init(hw.seed.GetPin(22), false);
    led2.Init(hw.seed.GetPin(23), false);

    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    while (true) {
        midi_usb.Listen();
        led1.Set(fs1_on ? 1.f : 0.f);
        led2.Set(fs2_on ? 1.f : 0.f);
        led1.Update();
        led2.Update();
        hw.DelayMs(1);
        hw.CheckResetToBootloader();
    }
}
