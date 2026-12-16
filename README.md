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
| HC-05 Bluetooth | Intended wireless communication module |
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

We also wanted the device to function independently of a laptop. The planned OLED interface includes:

```text
NEUROEXPLORER
BCI SYSTEM · READY

01  MindGlide Game
02  Beta Trainer
03  EEG Monitor
04  About Device
05  Exit
```

The standalone interface is intended to support MindGlide, Beta Trainer, live EEG monitoring, device information, and exit functionality. We also explored HC-05 Bluetooth connectivity for wireless signal transmission; current firmware/web tooling includes USB telemetry plus Bluetooth/BLE bridge paths.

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
| `10-mindglide/` | Arduino firmware (sampling, DSP, OLED/menu/game/trainer, telemetry) |
| `game/` | MindGlide browser demo (Phase 2) |
| `signal/` | Live raw waveform + band envelope graph |
| `ecg/` | ECG monitor demo (ECG electrode placement) |
| `hand-site/` | Robotic hand web demo |
| `tools/` | BLE bridge and host-side DSP tests |
| `3d prints/` | STL files for headset and robotic arm/hand |
| `docs/images/` | Project images/renders used in README |

## Quick start

1. Wire BioAmp EXG Pill: `VCC -> 5V`, `GND -> GND`, `OUT -> A0`.
2. Place electrodes: `IN+` forehead midline, `IN-` behind one earlobe, `REF` behind the other earlobe (REF is not Arduino GND).
3. Open `10-mindglide/10-mindglide.ino`, set `MAINS_HZ` to `50` or `60`, upload to Arduino Uno.
4. Close Serial Monitor and open a front end in Chrome/Edge (`game/`, `signal/`, `ecg/`, or `hand-site/`).

Local server (if needed):

```powershell
cd game
powershell -ExecutionPolicy Bypass -File .\serve.ps1
# open http://localhost:8000/
```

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
