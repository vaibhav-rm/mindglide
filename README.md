# NeuroExplorer

**NeuroExplorer is our indigenous, low-cost Brain–Computer Interface (BCI) project.** Its goal is to build an affordable, accessible system that reads electrical activity from the human brain, processes those signals, and translates them into computer interactions.

The central idea is simple:

**Use brain activity as an input method instead of relying entirely on a keyboard, mouse, touchscreen, or physical controller.**

Developed under **Team NERVEGEAR**, with **MindGlide** as its primary software demonstration (Phase 2).

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/device-while-wearing.jpeg" alt="NeuroExplorer device while wearing" width="100%" />
      <br /><sub>Device while wearing</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/images/headset-device-simulation.jpeg" alt="NeuroExplorer headset device simulation" width="100%" />
      <br /><sub>Headset device simulation</sub>
    </td>
  </tr>
</table>

## 1. What exactly are we building?

NeuroExplorer is the broader BCI platform, consisting of:

- A wearable EEG acquisition device.
- Signal acquisition and digital signal processing.
- Brainwave feature extraction.
- A software layer that interprets brain activity.
- Interactive applications that respond to the interpreted signals.

The intended application is assistive technology, particularly exploring alternative computer interaction for people with physical disabilities. It is also an experimental platform for learning, testing, and demonstrating BCI technology.

## 2. Hardware architecture

Current prototype uses:

| Component | Purpose |
| --- | --- |
| BioAmp EXG Pill | Acquires electrical brain signals |
| Arduino Uno R3 | Samples and processes incoming signals |
| EEG electrodes | Establish contact with the scalp |
| 1.3-inch OLED | Displays device interface and signal information |
| 3 tactile buttons | Navigate the device menu |
| HC-05 Bluetooth | Wireless module for the hand and direct device link |
| 3D-printed NeuroExplorer headset | Wearable mount for electrodes/electronics |
| 3D-printed robotic arm/hand | Physical actuation demo driven by the signal pipeline |

We use a single-channel EEG acquisition setup. The electrodes are positioned around the forehead and earlobe reference location.

### 3D-printed hardware

The repo includes printable STL files for the headset and robotic arm/hand:

| File | Description |
| --- | --- |
| `3d prints/neuroexplorer_print(1).stl` | NeuroExplorer headset print |
| `3d prints/3D Files Robo Hand/Right_Hand.stl` | Robotic hand base |
| `3d prints/3D Files Robo Hand/Arm.stl` | Arm |
| `3d prints/3D Files Robo Hand/Arm_Cover.stl` | Arm cover |
| `3d prints/3D Files Robo Hand/Finger_Thumb.stl` | Thumb |
| `3d prints/3D Files Robo Hand/Finger_Index.stl` | Index finger |
| `3d prints/3D Files Robo Hand/Finger_Middle.stl` | Middle finger |
| `3d prints/3D Files Robo Hand/Finger_Ring.stl` | Ring finger |
| `3d prints/3D Files Robo Hand/Finger_Pinky.stl` | Pinky finger |

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/images/headset-stl.png" alt="NeuroExplorer headset STL render" width="100%" />
      <br /><sub>Headset STL</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/images/arm-stl.png" alt="Robotic arm STL render" width="100%" />
      <br /><sub>Robotic arm STL</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="docs/images/arm-in-development.jpeg" alt="Robotic arm in development" width="35%" />
  <br /><sub>Robotic arm prototype in development</sub>
</p>

## 3. How the entire system works

```text
Human brain activity
  -> Electrical potentials measured using electrodes
BioAmp EXG Pill
  -> Signal amplification and acquisition
Arduino Uno R3
  -> 256 Hz sampling rate
Digital Signal Processing
  -> Filtering, band extraction, envelope detection and artifact monitoring
Signal interpretation engine
  -> Calibration, normalization and adaptive signal weighting
MindGlide / apps
  -> Brain-signal-driven interaction and biofeedback
```

### Signal processing

Our firmware deliberately avoids relying on FFT processing. Instead, it uses digital filters and envelope followers to extract relevant signal characteristics:

| Signal feature | What it represents |
| --- | --- |
| Alpha | Alpha-band activity |
| Beta | Beta-band activity |
| Theta | Theta-band activity |
| EMG | Muscle-related contamination |
| Artifact | Signal disturbances |
| Mains | Electrical interference |
| Contact | Electrode contact quality |

The Arduino samples at 256 Hz and streams processed telemetry to the browser over USB serial at approximately 25 updates per second. The browser uses the Web Serial API to receive the data (Bluetooth/BLE bridge options are also supported in the web clients).

## 4. MindGlide – primary demonstration (Phase 2)

MindGlide is the software application built around NeuroExplorer. It demonstrates how brainwave activity can be translated into interactive control.

- A player controls a flying glider.
- Relative beta-band/attention-related activity influences its vertical movement.
- The player navigates obstacles and collects objects.
- The system provides immediate visual feedback.

We also planned a **Beta Trainer**:

1. Establish a baseline.
2. Attempt to increase beta-band activity.
3. Observe the signal response.
4. Rest and repeat.
5. Complete five training rounds.

This provides a way to experiment with brainwave biofeedback.

Importantly, beta activity is not a direct measurement of concentration or intention. Muscle activity and eye movements can contaminate it, so this remains an experimental interaction technique.

## 5. The standalone NeuroExplorer device

We also wanted the device to work without a laptop for signal checks and setup. The current OLED interface is:

```text
NEUROEXPLORER
SIG CLEAN 96%

01  EEG Monitor
02  Sensor Check
03  Hand Control
04  Wireless Info
05  About Device
```

The standalone interface focuses on acquisition, diagnostics and direct hand control: live band envelopes, electrode contact/mains/raw-ADC checks, a beta-driven hand page and the Bluetooth/USB settings used by the PC bridge. MindGlide and the scored Beta Trainer now live in the browser apps (`game/` and `eeg/`) instead of duplicating them on the small OLED. The About screen shows **NEUROEXPLORER** and **Team NERVEGEAR**. HC-05 Bluetooth is used for the robot hand through the PC bridge; see the EEG monitor section above.

## 6. What makes NeuroExplorer interesting?

We're not simply building an EEG signal visualizer. We're attempting to build an entire low-cost BCI pipeline:

1. **Acquisition:** Collect actual physiological signals using affordable hardware.
2. **Processing:** Perform real-time DSP on a microcontroller with limited resources.
3. **Interpretation:** Convert signal characteristics into meaningful control variables.
4. **Adaptation:** Calibrate the system to individual users.
5. **Interaction:** Demonstrate the output through an actual interactive application.

The long-term vision is to explore alternative computer interaction for people who cannot comfortably use conventional input devices.

## 7. Where the project currently stands

| Area | Status |
| --- | --- |
| BioAmp + Arduino acquisition | Prototype implemented |
| 256 Hz sampling | Implemented |
| Digital filtering and band extraction | Implemented in firmware |
| USB telemetry | Implemented |
| Browser-based MindGlide | Under development |
| Beta Trainer | Designed / prototype paths present |
| OLED standalone interface | Under development |
| Bluetooth integration | Explored, not fully integrated |
| Assistive-user testing | Still needed |
| Clinical validation | Not performed |

## Repo layout

| Path | Purpose |
| --- | --- |
| `10-mindglide/` | Arduino firmware (sampling, DSP, OLED menu, telemetry) |
| `game/` | MindGlide browser demo (Phase 2) |
| `eeg/` | EEG monitor: live waveform, parser, statistics, robot-hand control |
| `hand-site/` | Robotic hand web demo |
| `tools/` | BLE bridge, HC-05 master setup sketch, and host-side DSP tests |
| `3d prints/` | STL files for headset and robotic arm/hand |
| `docs/images/` | Project images/renders used in README |

## Quick start

1. Wire BioAmp EXG Pill: `VCC -> 5V`, `GND -> GND`, `OUT -> A0`.
2. Place electrodes: `IN+` forehead midline, `IN-` behind one earlobe, `REF` behind the other earlobe (REF is not Arduino GND).
3. Open `10-mindglide/10-mindglide.ino`, set `MAINS_HZ` to `50` or `60`, upload to Arduino Uno.
4. Close Serial Monitor and open a front end in Chrome/Edge (`game/`, `eeg/`, or `hand-site/`).

Local server (if needed):

```powershell
cd game
powershell -ExecutionPolicy Bypass -File .\serve.ps1
# open http://localhost:8000/
```


## EEG monitor and robot-hand control

The `eeg/` page is a live BCI workbench: raw EEG waveform, band envelopes,
live stream parser (shows each `R`/`V` line and the decoded fields), window
statistics (mean/RMS/std, band shares, alpha/beta ratio, beta z-score, packet
health) and a Robot Hand panel.

The signal path is:

```
EEG board (BLE or HC-05 SPP) -> tools/ble_bridge.py -> browser beta z-score
                              -> bridge /hand?cmd=F|O -> HC-05 COM port -> Arduino hand
```

Setup on Windows:

```powershell
# one-time serial support for the HC-05 COM ports
C:\Python315\python.exe -m pip install pyserial

# pair the HC-05s in Windows Bluetooth settings first, then list COM ports
C:\Python315\python.exe "$env:USERPROFILE\ble_bridge.py" --list-ports

# Option A: original BLE EEG module + hand HC-05 SPP
C:\Python315\python.exe "$env:USERPROFILE\ble_bridge.py" --hand-com COM11

# Option B: HC-05 EEG headset over Classic SPP + hand HC-05 SPP
C:\Python315\python.exe "$env:USERPROFILE\ble_bridge.py" --eeg-com COM10 --eeg-baud 38400 --hand-com COM11

# open the EEG monitor (auto-connects to the local bridge)
# http://127.0.0.1:8765/eeg/
```

`--eeg-com` disables BLE and reads telemetry from that SPP port; the headset
HC-05 must be a slave at 38400 (use the `slave` command in the setup sketch),
while the hand HC-05 stays a slave at 9600. Windows may create more than one
SPP COM port per paired module; use the one carrying data. Without `--eeg-com`
the bridge uses BLE (`NeuroExplorer`, FFE0/FFE1). Keep the bridge window open
and use the page at port 8765 so it connects automatically.

The hand firmware in the sibling `robothand` project (`robothand.ino` /
`robothand_hwserial.ino`) accepts newline-terminated commands at 9600 baud:
`O` open, `F` fist, `T n` toggle finger, `S n p` set finger, `P a b c d e` set
all five, `?` report position. In the EEG page, arm **Auto-fist on beta rise**,
keep still to set the baseline, and the page sends `F` when the beta z-score
stays above the threshold and `O` when it falls below threshold minus 0.4.
Manual Open/Fist/Query buttons work whether or not auto mode is armed.

Without `--hand-com` the bridge still serves the EEG page and `/stream`; the
hand card shows `NO COM` until the bridge is restarted with a COM port.

### Direct device → hand control (no PC at runtime)

The hand firmware already accepts `O`/`F` over Bluetooth, so the Android app in
`../robothand` can control it directly over HC-05 SPP — no hand reflash is
needed. The NeuroExplorer OLED can also drive it directly when its D8/D9 module
is an HC-05:

- Configure the hand HC-05 as a slave at 9600 and the EEG HC-05 as a master
  bound to the hand address at 38400. This pairing/AT setup is one-time and
  needs a serial terminal (PC or phone serial app), not a PC at runtime.
- Flash the current `10-mindglide` firmware; the hand firmware and Android app
  stay unchanged.
- Open **Hand Control** on the OLED: it records a 5 s baseline, then sends `F`
  when beta z rises above 1.0 and `O` when it falls below 0.6. UP opens, DOWN
  fists, OK exits and opens the hand.
- While Hand Control is active, EEG Bluetooth telemetry is paused so only hand
  commands go over the link. When the HC-05 is a master bound to the hand, use
  USB for browser telemetry; the Bluetooth link stays dedicated to the hand.

#### Configure the EEG HC-05 as master

Temporarily flash `tools/hc05_eeg_master/hc05_eeg_master.ino` to the
NeuroExplorer Arduino. It uses the existing D8/D9 module socket:

| HC-05 pin | Connection |
| --- | --- |
| VCC / GND | 5V / GND |
| TXD | Arduino D8 |
| RXD | D9 through a 1k/2k divider: D9 → 1k → RXD, RXD → 2k → GND |
| EN / KEY | 3.3V during AT setup (or hold the module button) |

Power-cycle the HC-05 with EN/KEY HIGH, open Serial Monitor at **115200** with
**Both NL & CR**, and run:

```text
info
scan
master 98D3:31:049D3C
```

Replace the address with the hand HC-05 address from `scan` (or its previous AT
session). `master` sets the EEG HC-05 name to `NeuroExplorer`, password `1234`,
local UART to `38400`, `CMODE=0`, `BIND` to the hand address and `ROLE=1`. It
tries `AT+PSWD=1234` before the quoted form because some clone firmware rejects
quotes with `FAIL`. The hand is expected to be a slave at 9600 with password
`1234`; change `DEVICE_PIN` in the sketch if yours differs. Power off, release
EN/KEY, power both boards on, then re-flash `10-mindglide/10-mindglide.ino`.
While the module is bound to the hand, use USB for browser telemetry.

To use the EEG HC-05 with the PC bridge instead, run `slave` in the same setup
sketch. It writes name `NeuroExplorer`, PIN `1234`, UART `38400`, `CMODE=1`,
`ROLE=0`; then power-cycle, pair it in Windows Bluetooth, and start the bridge
with `--eeg-com <port> --hand-com <port>`.

Caveat: the module originally on the EEG board was detected as BLE
(`NeuroExplorer`, FFE0/FFE1). The bridge supports that BLE mode by default. If
an HC-05 is fitted instead, configure it as a slave and use `--eeg-com`; an
HC-05 configured as a master is dedicated to the hand and cannot feed the PC
bridge.

## Build & tests

```sh
make test      # desktop DSP correctness/robustness tests
make compare   # 4th-order vs reduced-order response
make build     # compile Arduino sketch (requires arduino-cli + Arduino AVR core)
```

## Notes & safety

This is a DIY neuroscience demo, **not a medical device**. It does not diagnose, treat, or monitor medical conditions. Single-channel EEG is noisy and person-dependent; calibration and electrode contact quality matter. Do not use with implanted electronic devices, with a history of seizures, or while driving/operating machinery. Stop on discomfort or skin irritation.

## Project identity

- **NeuroExplorer** = the complete low-cost wearable BCI platform.
- **MindGlide** = the brainwave-controlled game and biofeedback application demonstrating the platform (Phase 2).
- **Team NERVEGEAR** = the team behind the project.
