# Changelog

All notable engineering changes to the NeuroExplorer / MindGlide firmware.
Dates are ISO-8601. Memory figures are static AVR build measurements, not
runtime free memory.

## [Unreleased]

### 2026-12-18 — HC-05 setup utility and SPP EEG bridge source

**Tools (`tools/hc05_eeg_master/`, `tools/ble_bridge.py`)**
- Added a temporary Arduino sketch for the NeuroExplorer board that configures
  its D8/D9 HC-05 as either a Classic SPP master bound to the robot hand or a
  slave for PC telemetry. Serial commands: `info`, `scan`, `master <address>`,
  `slave`, and raw `AT...` forwarding.
- `master` sets name, PIN, EEG UART 38400, `CMODE=0`, `BIND` and `ROLE=1`,
  with address normalization from `AA:BB:CC` or `AA,BB,CC` forms. `slave` sets
  name, PIN, UART 38400, `CMODE=1` and `ROLE=0` for PC pairing.
- Password setup tries the unquoted form first, then the quoted form for clone
  firmware; `FAIL` responses are detected directly instead of timing out.
- Added `--eeg-com` / `--eeg-baud` to the bridge: when given, it reads
  `V`/`R` telemetry from a Classic SPP COM port and disables BLE, so both
  headset and hand can run over Bluetooth with separate paired HC-05 modules.
  Bleak is now optional when `--eeg-com` is used.
- Documented the forgotten D8/D9 wiring: module TXD → D8, D9 → 1k/2k divider →
  RXD, EN/KEY → 3.3V during setup; power-cycle and re-flash `10-mindglide`
  afterward.
- Utility sketch compiles for `arduino:avr:uno`: 9,076 bytes flash, 685 bytes
  SRAM. Bridge passes `py_compile` and `--help`.

### 2026-12-17 — OLED menu and device branding

**Firmware (`10-mindglide/`)**
- Removed MindGlide and Beta Trainer from the OLED menu; both remain available
  in the browser (`game/` has MindGlide + scored trainer, `eeg/` has the live
  workbench and robot-hand controls).
- New OLED menu: EEG Monitor, Sensor Check, Hand Control, Wireless Info, About
  Device. Sensor Check shows contact, mains, latest raw ADC, sample rate and a
  contact/noise hint; Wireless Info lists the BT/USB/HC-05 baud rates.
- Added on-device Hand Control for a direct HC-05-to-HC-05 link: 5 s baseline,
  beta-z trigger/release with hysteresis, manual UP=open/DOWN=fist, and OK exits
  while opening the hand. This path needs no PC at runtime and leaves the hand
  firmware and Android SPP app unchanged. Bluetooth telemetry is paused while
  the page is active so only commands are sent to the hand.
- Direct mode requires the EEG module to be an HC-05 (Classic SPP). The module
  previously detected on this board was BLE (FFE0/FFE1), which cannot pair with
  an HC-05; in that case the PC bridge or a module swap is required.
- Changed the OLED heading from MINDGLIDE to NEUROEXPLORER and the About screen
  now credits **TEAM NERVEGEAR** instead of an individual name.
- Removed the now-unreachable OLED game/trainer/calibration code. AVR build:
  21,264 bytes flash (65%) and 1,303 bytes SRAM (63%), down from 23,458 /
  1,486.

### 2026-12-17 — EEG insights, stream parser and robot-hand control

**Browser (`eeg/`)**
- Added a live signal-parsing panel: incoming `R`/`V` stream log, line
  counters, invalid-line detection and a decoded-field view of the latest `V`
  packet (tokens and parsed values for all eight fields).
- Added window statistics: raw sample count/mean/min-max/RMS/std, band means,
  alpha/beta ratio, relative band shares, muscle/blink share, adaptive beta
  z-score and trend, plus line/byte/age/contact/mains packet health.
- Added BCI reference panels (signal pipeline, band table, beta-to-fist
  explanation) and a Robot Hand card with beta threshold, hysteresis/debounce,
  auto-arm mode, manual Open/Fist/Query/reset controls and command log.

**Bridge (`tools/ble_bridge.py`)**
- Added HC-05 robot-hand endpoint: `GET /hand?cmd=...` validates and writes
  newline-terminated commands to the configured serial port (pyserial),
  `GET /hand/status` reports configuration/ports, and `--hand-com COMx`,
  `--hand-baud`, `--list-ports` and `NEURO_HAND_COM` are supported.
- Hand commands are allowlisted (`O`, `F`, `T n`, `S n p`, `P ...`, `?`),
  serial errors are closed and reported as JSON, and CORS/OPTIONS handling lets
  the page call the local hand endpoint.

### 2026-12-16 — Bridge reconnect hardening

- Bounded `connect`, `start_notify` and `disconnect` with timeouts so a wedged
  BLE notification setup can no longer hang the bridge forever; retries now use
  exponential backoff and report repeated fast drops with a power-cycle hint.
- Added an 8 s data watchdog: a connection that stops delivering telemetry is
  torn down and reconnected automatically.
- Suppressed `WinError 10053` tracebacks when a browser closes an SSE/page
  connection (normal EventSource reconnect).
- After two failed connects, falls back to scanning for the device by name
  instead of retrying only the cached address; scan errors are logged and
  retried instead of crashing the bridge.

### 2026-12-16 — EEG-only redesign

**Browser (`eeg/`, `game/`)**
- Replaced `signal/` with `eeg/index.html`, redesigned as a clean, light
  professional EEG monitor: raw EEG trace, band envelope chart, Alpha/Theta/
  Beta readouts and Muscle/Blink artifact rows, signal-quality meters, display
  controls and session info.
- Removed `ecg/` and all ECG pages, routes and documentation; the project is
  strictly EEG/brainwave focused.

**Bridge (`tools/ble_bridge.py`)**
- Serves `/eeg/` and `/game/`; `/`, `/signal/` and legacy `/ecg/` redirect to
  `/eeg/`. Root discovery now checks for `eeg/index.html`.

### 2026-12-16 — Web Bluetooth 2 s drop: bridge auto-fallback

**Browser (`eeg/`, `game/`)**
- `connectBle()` now probes `http://127.0.0.1:8765/health` first: if the local
  bridge is running, the page uses it directly instead of Web Bluetooth.
- When a Web Bluetooth link drops within 3 seconds of connecting (the Windows
  immediate-disconnect symptom), the page probes the bridge and switches to it
  automatically; otherwise it retries the same GATT device up to 3 times.
- Bridge connections no longer depend on a deferred promise; the failure toast
  tells the user to unpair `NeuroExplorer` in Windows Bluetooth settings or
  start `tools/ble_bridge.py`.

**Bridge (`tools/ble_bridge.py`)**
- Optional `--pair` flag attempts `client.pair()` after connecting; off by
  default so the previously verified bridge path is unchanged.
- Now also serves the pages itself: `/` redirects to `/eeg/`, and
  `/eeg/`, `/game/` return the HTML. Code running on port 8765 auto-connects
  its bridge transport on load, so starting the bridge and opening
  `http://127.0.0.1:8765/eeg/` shows the live EEG monitor directly.
- Page lookup checks the explicit `--root` folder, the current directory and
  the script's project folder; a missing page returns which root it searched
  instead of a bare `not found`.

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
- Added the EEG monitor page (originally `signal/index.html`, now `eeg/index.html`): a live raw ADC waveform (128 Hz USB / 64 Hz Bluetooth), five band envelopes, contact/mains meters, sample-rate and packet counters, a 2–60 s window, per-band toggles, pause/clear, and CSV export for bands and raw samples.
- Supports USB, BLE (`NeuroExplorer` FFE0/FFE1), Bluetooth SPP, the
  `tools/ble_bridge.py` SSE bridge, and a no-hardware demo mode.
- Ported the game's BLE hardening to the EEG page and `game/`: `bleBusy` and
  `bleConnecting` guards plus three automatic resubscribe attempts after a
  `gattserverdisconnected`, instead of leaving a dead link.
- Documented the `R` line, the EEG page and its controls in `README.md`.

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
