# NeuroExplorer / MindGlide — Test Plan

This plan separates what can be proven on a desktop from what requires the
physical Uno, OLED, buttons, BioAmp and a signal source. A test is only
"passed" when its stated evidence exists.

---

## 1. Desktop tests (no hardware)

### 1.1 DSP regression

```bash
make test
```

Pass criteria:

- exit status 0;
- `ALL FILTER CHECKS PASSED`;
- band ranking: 6 Hz→theta, 10 Hz→alpha, 17 Hz→beta, 35 Hz→emg, 3 Hz→artefact;
- 50/60 Hz notch rejection passes;
- DC, flat line, saturation, noise, step and out-of-band cases are finite and
  within the documented bounds.

### 1.2 Filter-order comparison

```bash
make compare
```

Pass criteria:

- 4th-order beta edges are within ~0.5 Hz of 13–25 Hz;
- the one-section design is ~1.5× wider and ~half the dB/octave slope;
- the report is archived in `DSP_VALIDATION.md` after any DSP change.

### 1.3 AVR build and memory

```bash
arduino-cli compile --fqbn arduino:avr:uno --warnings all 10-mindglide
```

Pass criteria:

- no firmware warnings;
- static SRAM ≤ 1,748 bytes (≥300 bytes free);
- flash ≤ 30,000 bytes.

Current baseline: **23,458 flash / 1,486 SRAM / 562 free** (2026-12-16, after
the icon menu and raw stream).

---

## 2. Bench bring-up (powered hardware)

### 2.1 Boot and display

Procedure:

1. Disconnect the BioAmp from A0.
2. Apply 5 V USB power.
3. Observe the OLED for 60 s.

Pass criteria:

- menu appears within ~2 s;
- no random characters or flicker at rest;
- menu text matches the About/README text;
- no reset loop or overheating.

### 2.2 Buttons

Procedure: press and release UP, DOWN and OK 20 times each, then hold each for
2 s.

Pass criteria:

- exactly one movement/selection per press;
- no double-trigger from bounce;
- wrap-around works (UP from item 1 → item 4, DOWN from item 4 → item 1);
- OK enters and exits each page as documented.

### 2.3 Timer and ring-buffer diagnostics

Procedure: leave the device on the menu for 10 minutes, then EEG Monitor for
10 minutes, with telemetry connected.

Pass criteria:

- `droppedSamples` (once exposed in `#` diagnostics) stays 0;
- telemetry arrives at ~25 lines/s;
- displayed envelopes change smoothly and never print NaN/Inf.

> The current integrated sketch counts `droppedSamples` but does not expose it.
> Exposing it is a Stage 2 requirement.

---

## 3. Signal-source tests (function generator or synthetic front end)

Feed A0 through a suitable attenuator/offset network. **Do not exceed 5 V or
drive a negative voltage into A0.** If a safe source is unavailable, use a
resistive divider from a 0–5 V generator and confirm the ADC stays in range.

| Input | Expected dominant envelope | Expected contact | Notes |
| --- | --- | --- | --- |
| 10 Hz, ~100 mV pp, 2.5 V offset | alpha | high | beta/theta lower |
| 17 Hz | beta | high | game control should respond |
| 35 Hz | EMG | high | not brain activity |
| 3 Hz | artefact | high | blink-like |
| 50 Hz (mains = 50) | none / low | lower mains penalty | mains estimate high |
| DC 2.5 V | none | ~55 (flat-line penalty) | no band movement |
| 0 V or 5 V rail | none | near 0 | rail fraction high |

Pass criteria:

- the expected band dominates in the EEG Monitor;
- contact/mains indicators move in the right direction;
- evaluating 50 Hz does not create a large beta envelope.

---

## 4. Telemetry contract

Procedure:

1. Flash the firmware and close the Arduino Serial Monitor.
2. Open `game/index.html` in Chrome/Edge and connect.
3. Capture 30 s of the stream with a serial logger.

Pass criteria:

- first fields are `V,beta,alpha,theta,emg,artefact,mains,contact`;
- exactly 8 comma-separated fields;
- `mains` is 0..100 and reacts to a 50/60 Hz source;
- `contact` is 0..100;
- comment lines start with `#` and contain no `V,` payload;
- USB carries `R,<adc>` at about 128 Hz and Bluetooth/SPP/bridge at about 64 Hz;
  values are 0..1023 and change with the input;
- the existing game still parses, ignores `R` lines without errors, and keeps
  its 25 Hz control loop;
- the browser HUD shows a plausible signal and no parse errors;
- no debug text is interleaved into the `V,` or `R,` lines.

Regression check for the fixed bug: with a 50 Hz source, the browser's mains
indicator must rise, not stay at ~0.

---

## 5. Beta trainer (timing first, EEG second)

### 5.1 Timing without EEG

Procedure: enter Beta Trainer with a steady/synthetic input and a stopwatch.

Pass criteria:

- baseline lasts ~10 s;
- each push lasts ~20 s;
- each rest lasts ~8 s;
- five rounds complete;
- the summary shows five scores;
- exiting and re-entering resets the session cleanly;
- no integer overflow or negative countdown.

### 5.2 Quality gating (required before "reliable")

Procedure: during a push round, deliberately clench the jaw or blink hard.

Pass criteria (after the Stage 5 rework):

- EMG/artefact contamination is flagged;
- contaminated time is **not** credited as beta success;
- contact loss pauses or invalidates the round rather than inflating the score.

The current sketch does **not** meet this criterion. This is why the trainer is
not yet considered reliable.

---

## 6. MindGlide game

### 6.1 Manual/diagnostic mode (required before live EEG)

Procedure: use buttons or a synthetic control to move the ship without EEG.

Pass criteria:

- ship moves one row per input with a dead zone;
- every gate is scored exactly once;
- a collision is detected on the same frame as the overlap;
- difficulty increases without making a gate impossible;
- score and game-over screen are correct.

The current sketch has no manual mode and has known scoring/collision bugs
(G1/G2). Stage 6 must add the mode and fix the logic before live EEG testing.

### 6.2 Live signal

Procedure: after manual mode passes, play with a real signal.

Pass criteria:

- control is smooth enough to avoid constant oscillation;
- a blink or jaw clench does not cause an immediate forced collision;
- transient contact loss does not crash or freeze the game.

---

## 7. Soak test

Procedure: run EEG Monitor with telemetry for 60 minutes.

Pass criteria:

- no reset;
- dropped samples = 0;
- free-SRAM watermark (once implemented) does not fall below 200 bytes;
- display does not corrupt;
- serial stream remains parseable throughout.

---

## 8. Acceptance gates by stage

| Stage | Gate |
| --- | --- |
| 2 | Builds; menu/buttons/telemetry/overrun visible; 10-minute soak clean |
| 3 | `make test` green; DSP integrated without changing filter response |
| 4 | EEG page stable for 30 minutes; no flicker; no overflow |
| 5 | Trainer timing passes; EMG/artefact gating passes |
| 6 | Manual mode passes; game scoring/collision pass |
| 7 | 60-minute soak; free SRAM ≥300; DSP/UI timing recorded |
| 8 | All modules integrated; docs and changelog updated |

---

## 9. Safety and scope

This is an educational BCI experiment, not a medical device. It does not
diagnose, treat or monitor any condition. Do not use it with implanted
electronic devices, while driving, or during any activity where a false signal
could cause harm. Stop if skin irritation or discomfort occurs.

---

## 10. Browser transports

### 10.1 USB / SPP / BLE

Procedure:

1. Open `game/index.html` through `serve.ps1` (`http://localhost:8000`).
2. Connect USB at 115200 and confirm live `V,...` lines.
3. Connect SPP at 38400 and confirm live lines.
4. Connect BLE (`NeuroExplorer`, FFE0/FFE1) and confirm live lines.

Pass criteria:

- the link label shows `USB` / `BT 38400` / `BLE`;
- no duplicate connect/read loops;
- if BLE drops, the app retries three times and then shows a clear overlay;
- an immediate drop during `startNotifications()` produces an error overlay, not
  a silent dead link;
- USB is not opened while a Bluetooth link is active.

### 10.2 Bluetooth bridge

Procedure:

1. On Windows, install `bleak` and start the bridge:
   `C:\Python315\python.exe tools\ble_bridge.py` (or the UNC path from WSL).
2. Confirm `http://127.0.0.1:8765/health` returns `ok`.
3. Confirm `curl.exe -N http://127.0.0.1:8765/stream` prints `data: V,...`.
4. In the game, click **Bluetooth bridge**.

Pass criteria:

- the bridge prints incoming `V,...` lines and stays connected;
- the game link label shows `BT BRIDGE` and the signal check/game update;
- if the bridge is stopped, the no-data overlay appears with a bridge
  reconnect button;
- restarting the bridge resumes data without reloading the page.

### 10.3 EEG monitor page (`eeg/`)

Procedure:

1. Open `eeg/index.html` in Chrome/Edge (or serve `eeg/` on localhost, e.g. `http://127.0.0.1:8765/eeg/`).
2. Click **Demo**; confirm the raw waveform, band envelopes and HUD update.
3. Click **Connect USB** at 115200; confirm both `R` and `V` data.
4. Connect BLE or the bridge; confirm band envelopes update with no raw panel.
5. Toggle each band, change the window (2–60 s), pause/resume, and clear.
6. Export band and raw CSV files and open them in a spreadsheet.

Pass criteria:

- raw waveform is present on USB at about 128 Hz and on Bluetooth/bridge at
  about 64 Hz;
- band rate is about 25 Hz on USB and 15 Hz on SPP/BLE/bridge;
- contact/mains values match the `V` line and the signal badge changes between
  `NO SIGNAL`, `NO CONTACT`, `NOISY`, `CLEAN`, `STALE` and `PAUSED` as expected;
- pause freezes the display without accumulating a jump on resume;
- clear empties both plots and the packet counter;
- CSV files have a header, monotonic time columns and no `NaN`;
- the page also accepts the older five-field game format;
- no browser console errors on load, connect, disconnect or export.


### 10.5 EEG parser, statistics and robot hand

Procedure:

1. Start `tools/ble_bridge.py --hand-com COMx` with the HC-05 paired in Windows
   Bluetooth settings; open `http://127.0.0.1:8765/eeg/`.
2. Feed real or Demo telemetry and confirm the Signal parsing panel shows each
   incoming line, increments R/V/bad counters and decodes the latest V packet.
3. Confirm Window statistics updates raw count/mean/range/RMS/std, band means,
   alpha/beta ratio, band shares, beta z/trend, packet bytes/age and quality.
4. On the Robot hand card confirm the badge reads READY COMx; press Query, Open
   and Fist and verify replies/position reports and hand movement.
5. Arm auto-fist in Demo mode, hold Space (beta rises) and confirm F is sent
   after the hold time; release and confirm O is sent after hysteresis.
6. Try bad commands via `/hand?cmd=DROP` (400), stop the bridge (badge goes
   NO BRIDGE) and unplug HC-05 (command logs error, port closes cleanly).

Pass criteria:

- parser counters match the stream and invalid lines are flagged, not plotted;
- statistics update only from windowed samples and reset cleanly on Clear;
- auto mode sends at most one F/O transition per beta crossing and opens the
  hand if band data goes stale for 4 s;
- no browser console errors on file://, bridge, or demo usage.
