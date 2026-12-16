# Changelog

All notable engineering changes to the NeuroExplorer / MindGlide firmware.
Dates are ISO-8601. Memory figures are static AVR build measurements, not
runtime free memory.

## [Unreleased]

### 2026-12-16 — OLED menu redesign, raw waveform stream and desktop signal graph

**Firmware**
- Redesigned the SH1106 menu: inverted title/footer bars, per-item 8x8 icons,
  inverted selection bar, live contact/signal status on row 1, and a fifth
  **Signal Graph** entry with on-device instructions.
- Added an `R,<adc>` raw stream at 128 Hz on USB (every second 256 Hz sample)
  and 64 Hz on Bluetooth (every fourth sample). The existing `V,...` contract is
  unchanged; the game parser now explicitly ignores `R` lines.
- Kept U8x8 text mode (no framebuffer); icon tiles are copied into an 8-byte
  stack buffer, so the SRAM budget is effectively unchanged.

**Browser**
- Added `signal/index.html`: a standalone live graph with a raw ADC waveform
  (128 Hz USB / 64 Hz Bluetooth), five band envelopes, contact/mains meters,
  sample-rate and packet counters, a 2–60 s window, per-band toggles,
  pause/clear, and CSV export for bands and raw samples.
- Supports USB, BLE (`NeuroExplorer` FFE0/FFE1), Bluetooth SPP, the
  `tools/ble_bridge.py` SSE bridge, and a no-hardware demo mode.
- Added `ecg/index.html`: a dedicated ECG monitor with an ECG-paper grid,
  baseline-wander removal, adaptive R-peak detection, BPM/RR readout, contact
  display, window/gain/smoothing controls and CSV export over the same
  transports.
- Ported the game's BLE hardening to `signal/` and `ecg/`: `bleBusy` and
  `bleConnecting` guards plus three automatic resubscribe attempts after a
  `gattserverdisconnected`, instead of leaving a dead link.
- Documented the `R` line, the signal page, the ECG page and their controls in
  `README.md`.

### 2026-12-14 — Bluetooth telemetry and reconnect handling

**Hardware finding**
- The module on D8/D9 is the BLE device that advertises as `NeuroExplorer`
  (service `FFE0`, notify characteristic `FFE1`), not a classic HC-05.
- Its UART is **38400 8N1**, not 9600. Verified by connecting with `bleak`,
  subscribing to `FFE1`, and receiving clean `V,...` lines at 15 Hz.

**Firmware**
- Added a TX-only bit-banged UART on D9 (module RXD), with D8 (module TXD) left
  as an input. It uses direct `PORTB` writes and 26 us bit delays; Timer1 and
  the 256 Hz sampler are untouched.
- Bluetooth telemetry uses the same eight-field contract at 15 Hz with two
  decimals and integer mains/contact. USB telemetry remains 25 Hz with four
  decimals at 115200 baud.
- Added a shared integer fixed-point formatter for the BLE line; USB formatting
  is unchanged.
- Flash: **22,114 bytes (68%)**, 10,142 free. Static SRAM: **1,480 bytes
  (72%)**, **568 bytes free**. No warnings under `-Wall`.

**Browser**
- Added a Web Bluetooth transport to `game/index.html` for `NeuroExplorer`
  (`FFE0`/`FFE1`) with notification chunk buffering.
- Added `gattserverdisconnected` handling with three automatic reconnect
  attempts, then a clear reconnect overlay.
- Added a classic SPP fallback at 38400 and kept USB at 115200.
- The app no longer opens the USB port while a Bluetooth link is active; this
  avoids the DTR-reset/port-contention path behind the “connects then
  disconnects” symptom.
- Updated the welcome/error/no-data overlays and README with wiring, baud, and
  Windows BLE pairing notes.

**Verified on hardware**
- USB: `V,0.1309,0.0737,0.0674,0.1844,0.0392,0.29,99.8` at 25 Hz.
- BLE: clean `V,0.15,0.07,0.07,0.15,0.11,0,100` lines at 15 Hz; link stayed
  connected for the full probe.
- `make test`: all filter checks pass; `game/index.html` passes `node --check`.

### 2026-12-14 — Web Bluetooth hardening and BLE bridge fallback

**Browser**
- Added `bleConnecting`/`bleBusy` guards so an immediate `gattserverdisconnected`
  during `startNotifications()` cannot be missed silently, and double-clicks
  cannot open two subscription attempts.
- Re-check `device.gatt.connected` after `startNotifications()` and surface a
  clear error instead of leaving a dead link.
- Added a **Bluetooth bridge** transport to `game/index.html` using
  `EventSource`. It reads `http://127.0.0.1:8765/stream` and feeds the same
  parser as USB/BLE/SPP.
- Added bridge options to the welcome, BLE-failure, BLE-lost and no-data
  overlays, plus bridge-specific watchdog/no-data text.
- `?bridge=1` opens the game already connected to the bridge.

**Bridge**
- Added `tools/ble_bridge.py`: `bleak` connects to `NeuroExplorer`
  (`18:7A:88:7A:73:26`, FFE0/FFE1), decodes complete lines, and serves SSE at
  `/stream` with `/health`, CORS and auto-reconnect.
- Supports `--address <MAC>`, `--scan` (scan by name), `--name`, `--port` and
  `--scan-timeout`.

**Verified**
- Windows bridge: `/health` returned `ok`; `/stream` emitted `data: V,...`
  lines at ~15 Hz; the bridge stayed connected while running.
- `game/index.html` still passes `node --check`; `make test` remains green.
- Web Bluetooth's immediate-drop root cause is still under investigation; the
  bridge is the working fallback.

### 2026-12-14 — Stage 1 audit and first verifiable improvement

**Audit**
- Added `AUDIT.md`, `ARCHITECTURE.md`, `MEMORY_REPORT.md`,
  `DSP_VALIDATION.md`, `TEST_PLAN.md`.
- Established that the repository did not contain
  `NeuroExplorer_MindGlide_SRAM.ino` or the reduced one-section `dsp.h`;
  modelled the one-section alternative in `tools/dsp_order_compare.cpp`
  instead of assuming equivalence.
- Recorded the true as-found build: 20,770 flash / 2,204 SRAM (link failure),
  and the HEAD telemetry-only build: 8,208 / 710.

**Firmware fixes (integrated sketch)**
- Made `10-mindglide/` self-contained by moving `dsp.h` next to the sketch.
  The sketch previously failed with `fatal error: dsp.h: No such file or
  directory`.
- Moved menu/about/trainer/prompt text and format strings out of SRAM into
  flash using `PSTR`, `strlen_P`, `memcpy_P` and `snprintf_P`. Added a padded
  `writeRow_P()` helper so shrinking strings cannot leave stale characters.
- Replaced all `%f` formatting with an integer two-decimal helper.
  avr-libc's default `printf` does not support floating point, so the EEG
  monitor and trainer beta readout would not have been reliable on hardware.
- Fixed the telemetry `mains` field to print 0..100 as the browser and README
  expect. It previously printed 0..1, so the browser always saw ~0.
- Removed unused `alphaLog`/`thetaLog` computations and the duplicate
  `logf()` per baseline sample. Beta log is computed once per sample.
- Removed the unused `clearRow()` body's RAM literal (now flash-backed).

**Tooling**
- Added `Makefile` targets: `make test`, `make compare`, `make build`,
  `make clean`.
- Added `.gitignore` for local build artifacts.
- Expanded `tools/dsp_test.cpp` with DC, flat-line, saturation, noise, step,
  out-of-band and NaN/Inf checks.
- Added `tools/dsp_order_compare.cpp` for quantitative 4th-order vs
  one-section comparison.

**Measurements after the fix**
- Flash: **21,296 bytes (66%)**, 10,960 free.
- Static SRAM: **1,476 bytes (72%)**, **572 bytes free**.
- No firmware warnings under `-Wall` on `arduino:avr:uno`.
- `make test`: all checks pass.
- `make compare`: 4th-order edges match the requested bands; the one-section
  variant is 1.53–1.55× wider with about half the stop-band slope, for a
  140-byte SRAM saving. The 4th-order design is retained.

**Explicitly not done**
- No hardware was available. Nothing here is an on-device test.
- DSP coefficients were not changed.
- Telemetry format, pinout and feature set were preserved.
- The game scoring/collision bugs, trainer EMG/artefact gating, display
  flicker, dropped-sample diagnostics and manual game mode remain open; they
  are enumerated in `AUDIT.md` and scheduled in `ARCHITECTURE.md`.
