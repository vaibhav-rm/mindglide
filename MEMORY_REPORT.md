# NeuroExplorer / MindGlide — Memory Report

Target: Arduino Uno R3, ATmega328P, 32,256 bytes usable flash, 2,048 bytes
SRAM. All figures below are **static** measurements from a real AVR build.
Runtime stack use is estimated separately and is not included in the static
total.

> **2026-12-17 update:** removing the OLED MindGlide/Beta Trainer code and
> adding Sensor Check / Hand Control / Wireless Info produced a 21,264-byte
> flash / 1,303-byte SRAM build (65% / 63%). The detailed sections below
> describe the earlier integrated build and are kept for comparison.

Measured on 2026-12-14 and re-measured on 2026-12-16 with:

- `arduino-cli 1.6.0`
- `arduino:avr 1.8.8`
- `avr-gcc 7.3.0-atmel3.6.1-arduino7`
- `U8g2 2.36.19`
- FQBN `arduino:avr:uno`

Reproduce:

```bash
arduino-cli compile --fqbn arduino:avr:uno --warnings all \
    --output-dir build/avr 10-mindglide

avr-size -C --mcu=atmega328p build/avr/10-mindglide.ino.elf
avr-nm --size-sort -S --radix=d build/avr/10-mindglide.ino.elf
```

`arduino-cli compile` alone also prints the two summary figures.

---

## 1. Headline numbers

| Build | Flash used | Flash free | SRAM used | SRAM free | Status |
| --- | ---: | ---: | ---: | ---: | --- |
| HEAD telemetry-only sketch (`git show HEAD:10-mindglide.ino`) | 8,208 (25%) | 24,048 | 710 (35%) | 1,338 | Builds |
| Integrated sketch, as found | 20,770 (64%) | 11,486 | 2,204 (108%) | **−156** | **Link fails** |
| Integrated sketch, after first fix | 21,296 (66%) | 10,960 | 1,476 (72%) | 572 | Builds clean |
| Integrated sketch, after Bluetooth telemetry | 22,114 (68%) | 10,142 | 1,480 (72%) | 568 | Builds clean |
| Integrated sketch, after menu redesign + raw waveform stream (2026-12-16) | **23,458 (72%)** | **8,798** | **1,486 (72%)** | **562** | Builds clean |

The 2026-12-16 update adds the icon menu/status line (flash-side strings and
tiles) and the `R,<adc>` stream (128 Hz USB, 64 Hz Bluetooth). It costs 1,344
bytes of flash and only 6 bytes of static SRAM, because the status strings are in
flash (`PSTR` / `memcpy_P`) and the raw decimators are one-byte function statics.
The stack-use estimate is unchanged.

The 8,208 / 710 figure in the old `README.md` belongs to the telemetry-only
sketch, not to the OLED/menu/trainer/game firmware. It has been corrected.

---

## 2. Where the 1,486 static bytes go

### 2.1 Sections

| Section | Bytes | Notes |
| --- | ---: | --- |
| `.data` | 290 | Initialised data copied from flash: U8x8 device tables, vtables, a few button statics. UI strings are now in flash, not here |
| `.bss` | 1,196 | Zero-initialised objects and buffers |
| **Total** | **1,486** | |

### 2.2 Largest `.bss` objects (measured with `avr-nm`)

| Object | Bytes | Explanation |
| --- | ---: | --- |
| `frontEnd` (`EEGFrontEnd`) | 368 | 11 biquads × 28 B = 308 B + 15 float scalars = 60 B |
| `Serial` (`HardwareSerial`) | 157 | Object plus 64 B RX + 64 B TX buffers |
| `gameGrid[8][17]` | 136 | Full text grid; a compact bitmask would be smaller but costs code |
| `rawSamples[64]` | 128 | `uint16_t` ring buffer, 64 entries |
| TwoWire buffers | 160 | 5 × 32 B: `rxBuffer`, `txBuffer`, `twi_masterBuffer`, `twi_rxBuffer`, `twi_txBuffer` |
| `oled` (U8x8 object) | 88 | U8x8 state, no framebuffer |
| `Wire` object + TWI state | ~36 | I2C driver state |
| Button debounce state | 18 | 3 pins × (last reading, stable state, timestamp) |
| `trainerScores[5]` | 5 | Per-round percentages |
| Game/trainer/metrics scalars, BLE timestamp and misc | ~94 | Timestamps, floats, counters |
| USB/BLE raw decimators + alignment | 6 | Two one-byte function statics plus padding |
| **Sum** | **1,196** | |

### 2.3 `.data`

The 290 bytes are dominated by the U8x8/SH1106 device description and init
tables plus C++ vtables. There are no menu/about/trainer strings left in
`.data`; those were moved to `.text` via `PSTR`/`snprintf_P`.

Bluetooth adds a 56-byte BLE line buffer on the stack only; the four extra static bytes are the second millisecond timestamp. Before the fix, `.data` was 1,018 bytes. The difference (728 bytes) is almost
exactly the 455 B of `writeRow()` text + 224 B of format strings + menu items,
minus small bookkeeping.

---

## 3. What the 562 free bytes really mean

SRAM is shared by:

```
[ .data ][ .bss ][ ---- free 562 B ---- ][ stack grows down from RAMEND ]
```

The deepest call path consumes stack. Conservative estimates for this firmware:

| Path | Stack estimate |
| --- | ---: |
| Timer1 ISR → `analogRead()` | 20–30 B |
| `processSamples()` → `EEGFrontEnd::push()` → soft-float helpers | 40–70 B |
| `updateSignalMetrics()` → `log()` | 30–50 B |
| `snprintf_P()` → `vfprintf()` integer path | 80–160 B |
| `oled.drawString()` → U8x8 glyph path | 20–40 B |

Worst case is roughly **200–300 bytes**, leaving an effective margin of about
**260–360 bytes**. This is acceptable for the current build, but it is not a
licence to add:

- `String` or `new`/`malloc`;
- a U8g2 full framebuffer (1,024 B, impossible here);
- large stack arrays (keep them ≤32 B);
- another 128-byte ring buffer or grid;
- a second copy of the DSP front-end.

Recommended next diagnostic: a stack-painting watermark in `setup()` plus a
report of the lowest unused byte, once the modular firmware exists.

---

## 4. Flash budget

| Item | Approx. bytes |
| --- | ---: |
| Application `.text` + `.data` | 23,458 |
| Bootloader (not in the 32,256 figure) | 512 |
| Free for application | 8,798 |

The largest opportunistic savings are:

1. Replace `snprintf_P` integer formatting with small fixed-point helpers if
   flash ever gets tight. Most of `vfprintf` (~950 B) is only used for labels
   and integers.
2. Remove the older 8-field float telemetry formatting in favour of integer
   tenths/hundredths, if the browser contract can accept it (it divides mains
   by 100 already).
3. Do not remove DSP order to save 140 B of SRAM when 562 B are free.

---

## 5. Rules for future features

1. Measure after every stage with the commands above; record the delta here.
2. Keep at least **300 bytes** static free at all times; 400+ preferred.
3. Put every constant UI string in flash and copy one 16-column row at a time.
4. Keep ring buffers and grids fixed-size and power-of-two where masking is used.
5. Never allocate dynamically and never use Arduino `String`.
6. Prefer decimating metrics/UI work over adding buffers.
7. If a feature does not fit, document the exact cost and the trade-off before
   removing anything.
