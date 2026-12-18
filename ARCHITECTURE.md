# NeuroExplorer / MindGlide — Architecture

This document describes the target modular firmware and the rules that keep it
inside an ATmega328P. It is a migration target, not a claim that every module
already exists. The current integrated sketch in `10-mindglide/` is the
behavioural reference.

---

## 1. Constraints that drive the design

| Constraint | Consequence |
| --- | --- |
| 32 KB flash, 2 KB SRAM | Fixed buffers only; no `String`; no dynamic allocation |
| No FPU | Float math stays out of the sampling ISR; float is used only in main-loop DSP |
| Timer1 already used for 256 Hz sampling | No AltSoftSerial, Servo or other Timer1 libraries |
| U8x8 text mode, no framebuffer | Redraw rows, not the whole screen; keep constant text in flash |
| USB serial and Bluetooth are the PC links | Preserve the `V,...` contract; diagnostics use `#` lines |
| 16 MHz, 5 V Uno | ISR budget per sample: 3,906 µs. Keep it far below that |

---

## 2. Data flow

```
BioAmp EXG Pill (A0)
        │
        ▼
┌─────────────────────┐   one uint16_t per 3.906 ms
│ Timer1 CTC ISR      │──────────────────────────────┐
│ analogRead + push   │                              │
│ overrun counter     │                              ▼
└─────────────────────┘                    ┌────────────────────┐
                                           │ Ring buffer        │
                                           │ 64 × uint16_t      │
                                           │ head/tail/count    │
                                           └─────────┬──────────┘
                                                     │ drain in loop()
                                                     ▼
                                           ┌────────────────────┐
                                           │ DSP front-end      │
                                           │ dsp.h (4th order)  │
                                           │ envelopes, mains,  │
                                           │ contact            │
                                           └─────────┬──────────┘
                                                     │ published values
                              ┌──────────────────────┼──────────────────────┐
                              ▼                      ▼                      ▼
                    ┌──────────────────┐   ┌──────────────────┐   ┌──────────────────┐
                    │ signal metrics   │   │ display / menu   │   │ telemetry        │
                    │ beta log, z,     │   │ U8x8 text rows   │   │ 25 Hz V,...      │
                    │ baseline, quality│   │                  │   │ + # diagnostics  │
                    └────────┬─────────┘   └────────┬─────────┘   └──────────────────┘
                             │                      │
                             ▼                      ▼
                    ┌──────────────────┐   ┌──────────────────┐
                    │ beta trainer     │   │ MindGlide game   │
                    │ state machine    │   │ state machine    │
                    └──────────────────┘   └──────────────────┘
```

The ISR never calls DSP, `logf()`, `snprintf()`, `millis()` or the display.

---

## 3. Modules and responsibilities

### `config.h`
Pins, sample rate, mains frequency, serial baud, telemetry rate, task periods,
trainer durations, game tuning constants and feature flags. No state.

### `hardware.h/.cpp`
The single `U8X8_SH1106_128X64_NONAME_HW_I2C oled` instance and any shared
hardware types. Keep it small; do not put behaviour here.

### `acquisition.h/.cpp`
- Configure Timer1 CTC at `F_CPU / 8 / SAMPLE_RATE`.
- Sample A0 with a deterministic schedule.
- Own the fixed ring buffer and an overrun counter.
- Expose `acquisitionPoll()` / `acquisitionPop(uint16_t &)`.
- Never run filters.

Preferred next step: start an ADC conversion from the timer and read it in the
ADC-complete ISR, or use free-running ADC at a divisor that yields exactly
256 Hz. `analogRead()` in the ISR is acceptable for Stage 2 but is not the final
design.

### `dsp.h`
Pure C++, no Arduino dependencies. Unchanged 4th-order design. Computes
`envAlpha`, `envBeta`, `envTheta`, `envEmg`, `envArt`, `mains`, `contact` and
`railFrac`. This file is compiled by both the AVR build and the host tests.

### `signal_metrics.h/.cpp`
- `betaLog = log(envBeta + epsilon)`.
- Baseline mean/spread of `betaLog`.
- Relative beta (`betaZ`) with clamping.
- Signal-quality classification (`CLEAN`, `OK`, `NOISY`, `NO CONTACT`).
- Baseline validity and expiry.

Keep the expensive log at the rate the UI/game needs (10–25 Hz), not 256 Hz.

### `button_manager.h/.cpp`
- `INPUT_PULLUP` for D4/D5/D6.
- Per-button debounce (20–30 ms) and edge events.
- `pressed(Button)` returns true once per press.
- No page-specific logic.

### `display_manager.h/.cpp`
- U8x8 text mode, 16×8.
- `writeRow_P(row, PGM_P)` copies one flash string into a 17-byte stack buffer.
- Padding to 16 columns to avoid stale characters.
- Optional dirty-row tracking: only call `drawString` for rows whose contents
  changed. `clear()` only on a deliberate full-screen transition.
- No full framebuffer, no per-frame `clear()` in a steady-state page.

### `menu.h/.cpp`
Five entries (EEG Monitor, Sensor Check, Hand Control, Wireless Info, About),
UP/DOWN/OK navigation, About page text. MindGlide and Beta Trainer stay in the
browser apps. Hand Control sends O/F over the D8/D9 serial module when it is an
HC-05 paired to the robot hand. Menu item strings live in flash. Selection changes redraw only
the affected rows.

### `beta_trainer.h/.cpp`
State machine:

```
IDLE → BASELINE(10 s) → PUSH(20 s) → REST(8 s) → PUSH ... → SUMMARY
```

- Baseline: collect independent per-sample log values; require a valid contact
  and no artefact; discard the settling interval; compute mean/σ.
- Push: score = percentage of the phase spent above the target, but only while
  contact is valid and artefact is absent. Do not credit EMG.
- Rest: reset the per-round timers and qualified time at entry.
- Summary: five round scores, average and a quality note.
- All timing uses `millis()` unsigned subtraction; clamp `dt` to the nominal
  loop interval to avoid over-credit after a blocking operation.

### `mindglide_game.h/.cpp`
- Fixed 8×16 cell grid (or a compact bitmask if RAM demands it).
- Scroll in discrete ticks; detect gate passage exactly once.
- Collision checked after every scroll *and* after every player move.
- Control mapping uses a dead zone and hysteresis/smoothing.
- Manual mode: buttons or a synthetic signal drive the ship without EEG. This
  is a required diagnostic mode.
- Difficulty scales with score; gaps never require impossible movement.

### `telemetry.h/.cpp`
- Emit `V,beta,alpha,theta,emg,artefact,mains,contact` at 25 Hz.
- `mains` is a percentage (0..100); `contact` is 0..100.
- Constant comment lines start with `#`.
- No random debug output. Use fixed-point or 3 decimals to reduce blocking.
- The browser contract is frozen; a versioned change requires updating
  `game/index.html`, `hand-site/index.html` and the README together.

### `diagnostics.h/.cpp`
- Ring-buffer overruns and dropped samples.
- Minimum free-SRAM watermark (stack canary) if added carefully.
- Loop-time and DSP-time maxima (micros counters).
- Sample-rate estimate.
- Exposed through `#` telemetry lines or a dedicated diagnostics page.

---

## 4. Timing budget

| Task | Nominal rate | Budget / notes |
| --- | --- | --- |
| ADC sample + ring push | 256 Hz | 3,906 µs period; target ISR < 150 µs |
| DSP push (11 biquads + envelopes) | 256 Hz | Must stay far below 3,906 µs; measure on hardware |
| Metrics (log/baseline/z) | 10–25 Hz | Decouple from sample rate |
| Telemetry | 25 Hz | One line ~60–80 bytes |
| Display refresh | 4–10 Hz | Only changed rows; avoid full clears |
| Buttons | polled each loop | 20–30 ms debounce |
| Trainer phases | 10 s / 20 s / 8 s | `millis()` unsigned arithmetic |
| Game tick | 120–390 ms | Separate scroll and draw periods |

A healthy Stage 7 target is DSP + UI + telemetry using less than 50% of the
main-loop budget, with `droppedSamples == 0` over a one-hour run.

---

## 5. Migration strategy

1. Keep the current integrated sketch working as a reference.
2. Create `firmware/NeuroExplorer/` with the module skeleton.
3. Move acquisition and telemetry first (Stage 2). Verify on the bench.
4. Add DSP and metrics (Stage 3), then the EEG page (Stage 4).
5. Add trainer and game modules one at a time (Stages 5–6).
6. Only after both are stable, delete or archive the monolithic sketch.
7. Each stage records flash/SRAM numbers in `MEMORY_REPORT.md` and changes in
   `CHANGELOG.md`.

No big-bang rewrite: every merge must build, pass `make test`, and keep the
telemetry contract intact.

---

## 6. Error handling and diagnostics

- ADC rails (`raw < 4 || raw > 1019`) are counted by the DSP (`railFrac`) and
  must also drive a visible quality warning.
- Ring-buffer overrun is an error condition, not a silent counter. Surface it
  in `#` diagnostics and on the EEG page.
- A flat line for more than one second lowers contact quality in `dsp.h`.
- Any out-of-range telemetry field must be clamped before printing.
- Never let NaN/Inf reach the display or serial stream; host tests assert this.
