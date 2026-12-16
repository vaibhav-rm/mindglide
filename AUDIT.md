# NeuroExplorer / MindGlide — Engineering Audit

Date: 2026-12-14  
Auditor: embedded firmware review  
Scope: every file currently in this repository, plus the historical sketch in
`git show HEAD:10-mindglide.ino`.

This is an audit of an experimental BCI demonstration, not a medical device.
No claim in this document is based on physical hardware testing. Build and
desktop-DSP results are reproducible with the commands in `MEMORY_REPORT.md`
and `DSP_VALIDATION.md`.

---

## 1. What was inspected

| File | Role | Verdict |
| --- | --- | --- |
| `10-mindglide/10-mindglide.ino` (working tree, 657 lines before this change) | Integrated OLED + menu + trainer + game + telemetry sketch | Functional reference, **not production**: it did not compile in place and overflowed SRAM by 156 bytes |
| `10-mindglide/dsp.h` (moved from repo root) | Original 4th-order DSP front-end | **Authoritative DSP reference**. Preserve its filter order and response |
| `git show HEAD:10-mindglide.ino` (176 lines) | Telemetry-only sketch | Cleanest acquisition/telemetry reference. 8,208 flash / 710 SRAM |
| `game/index.html` | Web Serial visualiser/game | Parses `V,beta,alpha,theta,emg,artefact,mains,contact`; divides `mains` by 100 |
| `hand-site/index.html` | Secondary Web Serial UI | Same 8-field contract |
| `tools/dsp_test.cpp` | Desktop DSP test | Useful but previously lacked robustness and order tests |
| `README.md` | Project guide | Contains outdated firmware build claims and library instructions |

**Missing reference files.** The brief names `NeuroExplorer_MindGlide_SRAM.ino`
and a reduced-memory `dsp.h` with one second-order section per band. Neither
file exists anywhere under this repository or the surrounding project tree.
They could not be compared directly. The one-section alternative is instead
modelled explicitly in `tools/dsp_order_compare.cpp` so the frequency-response
compromise is quantified rather than guessed. If the originals exist elsewhere,
place them in `reference/` and they should be re-measured.

---

## 2. Recommended baseline

1. **DSP baseline:** `10-mindglide/dsp.h` as it is now.
   - 0.1 Hz DC blocker, 50/60 Hz notch (Q 12), five bands, two cascaded
     second-order sections per band (4th order), mean-absolute-value envelope
     followers, mains and contact heuristics.
   - Do **not** replace it with a lower-order design to save memory. The
     measured consequences are in `DSP_VALIDATION.md` and section 4 below.

2. **Acquisition/telemetry baseline:** the 176-line HEAD sketch.
   - Its ISR only reads A0 and pushes to a 64-entry ring buffer.
   - It uses `F()` for constant strings and prints `mains * 100`.
   - It is the clearest small starting point for the modular Stage 2 firmware.

3. **UI/game/trainer baseline:** the integrated sketch's *behaviour*, not its
   implementation. It proves the feature set is possible on an Uno, but its
   game scoring, trainer quality gating, display redraw strategy and memory
   layout need rework.

4. **Current buildable reference:** the integrated sketch after the first
   improvement (this change): **21,296 flash / 1,476 SRAM / 572 bytes free**.

---

## 3. Build status, before and after the first improvement

Measured with `arduino-cli 1.6.0`, `arduino:avr 1.8.8`,
`avr-gcc 7.3.0-atmel3.6.1-arduino7`, `U8g2 2.36.19`, FQBN `arduino:avr:uno`.

| Build | Flash | SRAM (static) | Free | Result |
| --- | ---: | ---: | ---: | --- |
| HEAD telemetry-only sketch | 8,208 (25%) | 710 (34%) | 1,338 | Builds |
| Integrated sketch, as found | 20,770 (64%) | 2,204 (107%) | **−156** | **Fails: data section exceeds board** |
| Integrated sketch, after first fix | **21,296 (66%)** | **1,476 (72%)** | **572** | Builds clean |

The as-found integrated sketch also failed before linking because `dsp.h` was
outside the sketch folder (`fatal error: dsp.h: No such file or directory`).
That is fixed by making `10-mindglide/` self-contained.

The 728-byte SRAM reduction comes from:

- moving ~455 bytes of `writeRow()` UI text and ~224 bytes of format strings
  into flash (`PSTR` / `snprintf_P`);
- moving the menu item strings and pointer table into flash;
- removing two unused floating-point log computations per sample and the
  duplicate `logf()` during baseline accumulation.

Flash rose by ~526 bytes because the PROGMEM copy helpers and the integer
two-decimal formatter replace avr-libc's unusable `%f` path.

---

## 4. Original vs optimised / reduced-memory comparison

There are three distinct designs in play. They must not be treated as
equivalent.

| Property | Original DSP (`dsp.h`) | One-section variant (not present in repo; modelled) | Integrated UI sketch |
| --- | --- | --- | --- |
| Band-pass order | 4th (2 sections/band) | 2nd (1 section/band) | 4th |
| Static filter state | 11 biquads × 28 B = 308 B, +60 B scalars = 368 B | 6 biquads = 168 B, +60 B = 228 B (saves 140 B) | 368 B |
| `-3 dB` edges (beta) | 13.15–24.56 Hz | 11.14–28.72 Hz | 13.15–24.56 Hz |
| Beta bandwidth | ~11.4 Hz | ~17.6 Hz (1.54×) | ~11.4 Hz |
| Stop-band slope | ~24 dB/oct | ~12 dB/oct | ~24 dB/oct |
| 50/60 Hz leakage | Notched | Notched | Notched |
| Risk | Higher SRAM, better selectivity | Wider bands, more EMG/alpha bleed | Same as original |

The 140-byte saving from a one-section DSP is **not worth the response
change**. SRAM now fits with 572 bytes free while keeping the 4th-order
filters. If memory later becomes critical, first remove duplicated state,
telemetry formatting and display clear operations; do not silently reduce
filter order.

Measured response comparison is printed by `make compare` and recorded in
`DSP_VALIDATION.md`.

---

## 5. Actual bugs and failure points

### Fixed in this change

1. **SRAM overflow (critical).** 2,204 / 2,048 bytes; link failed. Now 1,476.
2. **Sketch not self-contained (critical).** `dsp.h` was one directory above
   the sketch. Now inside `10-mindglide/`.
3. **`%f` formatting is not supported by avr-libc by default (critical UI bug).**
   The ELF links `vfprintf` but no floating-point printf helper. On hardware,
   every `snprintf(..., "%6.2f", ...)` would render nothing or garbage, so the
   EEG monitor and trainer beta readout were not trustworthy. Replaced with an
   integer two-decimal formatter.
4. **`mains` telemetry had the wrong units (high).** Firmware printed 0..1,
   while both browser pages divide field 7 by 100 and the README documents a
   percentage. The browser therefore saw ~0.00. Firmware now prints 0..100.
5. **Redundant per-sample work (medium).** `alphaLog` and `thetaLog` were
   computed but never used; the baseline path evaluated the same `logf()` a
   second time for every sample. Beta log is now computed once and reused.

### Still open — fix before calling the firmware reliable

| # | Severity | Issue |
| --- | --- | --- |
| G1 | Critical | **Game scoring increments on every obstacle column, not on an actual gate pass.** After shifting, the code checks whether *any* row at column 2 contains `#`. A generated gate always has walls, so score rises even when the ship is not in the gap. |
| G2 | Critical | **Collision check only runs on the 390 ms scroll tick.** The ship can enter a wall between ticks and survive until the next tick; the check at the ship column is also evaluated after the new column is inserted. |
| G3 | High | The game has no dead zone/hysteresis beyond two hard `betaZ` thresholds, no smoothing, no manual/diagnostic mode, and no difficulty progression. `obstacleGap` is dead state. |
| T1 | High | **Trainer counts EMG/artefact-contaminated beta as success.** There is no contact gate and no artefact gate, despite the requirement that jaw clench/eye movement must not be rewarded. |
| T2 | High | Baseline collection does not discard the filter/contact settling interval and does not check signal quality. |
| T3 | Medium | Score threshold constants disagree with the README (`60/25` in firmware vs `65/30` documented). |
| T4 | Medium | Phase transition can race the OK-exit check in the same `loop()` pass when a round ends; the done screen can be skipped. |
| T5 | Medium | `trainerPushQualifiedMs` is accumulated from loop timestamps without clamping `dt`; a long blocking call can over-credit a round (score is later saturated at 100). |
| D1 | High | `drawTrainer()` calls `oled.clear()` every 250 ms, and `drawMenu()` clears on every cursor move. This causes visible flicker and unnecessary I2C traffic. |
| D2 | Medium | `drawGame()` redraws all six rows every 120 ms even when most cells are unchanged. |
| D3 | Medium | 16-character rows are redrawn by U8x8 without guaranteed padding on every path; a shrinking string can leave stale characters unless the row was cleared first. The PROGMEM helper now pads, but direct `drawString` calls still need review. |
| A1 | High | `droppedSamples` is counted in the ISR but never displayed or sent. Ring-buffer overflow is silent. |
| A2 | Medium | `analogRead()` inside the Timer1 ISR is acceptable at 256 Hz (~104 µs per 3.9 ms period) but causes jitter and blocks with interrupts disabled. A free-running ADC or ISR-triggered conversion is the better long-term design. |
| A3 | Medium | No anti-alias filter is defined; the design relies on the BioAmp/analogue front end and the 26–45 Hz band. Above-Nyquist content is not explicitly handled. |
| A4 | Medium | `updateSignalMetrics()` runs `logf()` at 256 Hz although the UI/game consume it far slower. This is pure CPU load; 25 Hz would be sufficient. |
| M1 | Medium | `Serial.print(float, 4)` at 25 Hz is ~1.5 kB/s and can block when the TX buffer fills, delaying sample draining. Three decimals or fixed-point output is enough. |
| M2 | Low | `randomSeed(analogRead(A1))` reads an unconnected pin; `obstacleGap` and `clearRow()` are unused. |
| M3 | Low | No watchdog, no brown-out handling, no EEPROM baseline persistence, no stack watermark. |
| M4 | Low | `oled.setI2CAddress()` is called after `begin()`; verify on hardware that the SH1106 address is applied on every module variant. |

---

## 6. Timer, pin and library conflicts

| Resource | Current use | Conflict risk |
| --- | --- | --- |
| Timer0 | Arduino `millis()`, `delay()` | Do not reconfigure; `analogRead()` timing depends on the core |
| Timer1 | 256 Hz CTC sampling (`OCR1A = 7811`, prescaler 8) | **AltSoftSerial also uses Timer1.** Servo and some IR libraries use Timer1. Do not add them without redesigning sampling |
| Timer2 | `tone()` if used | No current use |
| A0 | BioAmp OUT | — |
| A1 | `randomSeed()` only | — |
| A4/A5 | I2C SDA/SCL (SH1106) | — |
| D4/D5/D6 | UP/DOWN/OK, `INPUT_PULLUP` | — |
| D0/D1 | USB serial | HC-05 on hardware UART conflicts with USB telemetry |
| D2/D3 | free | Could be used for a future software UART, but avoid Timer1 |

Any HC-05 plan must resolve the Timer1 conflict first. Options are a hardware
UART switch, a non-Timer1 software UART, a redesigned ADC schedule, or a
different MCU. This is explicitly deferred until the wired firmware is stable.

---

## 7. Memory and runtime budget

Static SRAM is **1,476 bytes**, leaving **572 bytes**. The 572 bytes are not
all available to the deepest call path: an AVR ISR and the main stack share the
same region.

Estimated worst-case stack:

| Path | Estimate |
| --- | ---: |
| Timer1 ISR + `analogRead()` | 20–30 B |
| `processSamples()` → `EEGFrontEnd::push()` → software float helpers | 40–70 B |
| `updateSignalMetrics()` → `logf()` | 30–50 B |
| `snprintf_P()` / `vfprintf` integer path | 80–160 B |
| `oled.drawString()` → U8x8 glyph path | 20–40 B |

A conservative worst case is ~200–300 bytes, leaving roughly **270–370 bytes**
of effective margin. That is workable but not generous. The next changes must
not add large stack buffers, `String`, dynamic allocation, or a full U8x8/U8g2
framebuffer. See `MEMORY_REPORT.md` for the per-symbol breakdown.

---

## 8. Proposed modular architecture

The target structure is documented in `ARCHITECTURE.md`. Summary:

```
NeuroExplorer/
├── NeuroExplorer.ino       orchestration only
├── config.h                pins, rates, thresholds, feature flags
├── hardware.h              OLED object, shared ISR-safe types
├── acquisition.h/.cpp      Timer1 setup, ADC, ring buffer, overrun counters
├── dsp.h                   unchanged 4th-order front-end (no Arduino deps)
├── signal_metrics.h/.cpp   log envelope, baseline, relative beta, quality
├── button_manager.h/.cpp   debounce + press events
├── display_manager.h/.cpp  U8x8 text helpers, PROGMEM row cache
├── menu.h/.cpp             navigation and About page
├── beta_trainer.h/.cpp     baseline/push/rest/summary state machine
├── mindglide_game.h/.cpp   game state, collision, scoring, manual mode
├── telemetry.h/.cpp        25 Hz `V,...` stream and `#` diagnostics
└── diagnostics.h/.cpp      overruns, dropped samples, stack/watermark, timings
```

Key boundaries:

- The ISR touches only the ADC result, ring indices and an overrun counter.
- DSP and metrics run in `loop()` at the sample rate or a decimated rate.
- UI and telemetry consume *published* values; they never reach into DSP state.
- Constant UI strings and format strings live in flash.
- No module allocates dynamically.

Migration should be incremental. The current integrated sketch remains the
behavioural reference until each module is validated.

---

## 9. Staged plan

| Stage | Deliverable | Exit criteria |
| --- | --- | --- |
| 1 | Audit (this document), memory report, DSP validation, test plan | Reproducible; baseline numbers recorded |
| 2 | Minimal modular acquisition: OLED boot, buttons, Timer1 ring buffer, overrun counters, USB telemetry | Builds; 572+ bytes free; 1 h bench run with dropped=0 |
| 3 | DSP integration and host validation | `make test` green; each synthetic band dominates correctly; no NaN |
| 4 | EEG monitor page | Continuous run, no flicker, no buffer overflow, correct telemetry |
| 5 | Beta trainer with quality gating and independent timing test | 10/20/8 s phases, 5 rounds, scores reproduce; EMG/artefact rejected |
| 6 | MindGlide with fixed collision/scoring and manual mode | Manual mode playable; gate pass scored once; collisions detected within one frame |
| 7 | Optimisation and measurements | Free SRAM ≥300; stack watermark checked; sample-time and overrun stats recorded |
| 8 | Final integration and documentation | All modules together; known limitations documented |

---

## 10. What is verified and what is not

**Verified now**

- The integrated sketch compiles for `arduino:avr:uno` with no firmware warnings.
- Static SRAM is 1,476 bytes; flash is 21,296 bytes.
- The original 4th-order DSP passes the host-side band, notch, DC, flat-line,
  saturation, noise, step and out-of-band tests.
- The one-section alternative widens each band by ~1.55× and halves the
  stop-band slope, at a saving of only 140 bytes.
- The browser telemetry parser expects `mains` as a percentage; firmware now
  matches.

**Not verified**

- Any behaviour on a physical Uno, OLED, buttons or BioAmp.
- Real EEG response, electrode contact under motion, or human control quality.
- AVR execution time of the full per-sample DSP path and UI/telemetry blocking.
- Long-run ring-buffer stability.
- The missing SRAM/reduced-DSP reference files (not present).
- Display contents after the `%f` fix (compiled, not observed on hardware).

Those gaps are deliberate: they are the content of Stages 2–7, not claims.
