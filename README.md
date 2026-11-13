# MindGlide — a BCI game that works on an Arduino UNO R3 + BioAmp EXG Pill

A single-channel brain game. **Hold your attention and the glider climbs; let go and it
sinks.** Thread the gates, collect the light motes, keep the hull intact.

Everything runs on the hardware you already have: the BioAmp EXG Pill feeds one EEG
channel into **A0**, the UNO R3 streams five band envelopes over USB serial at 25 Hz, and
a self-contained browser page turns that into smooth vertical control. No FFT library, no
extra display, no HID, no Python, no internet.

**Build status:** compiles clean with
`arduino-cli compile --fqbn arduino:avr:uno --warnings all 10-mindglide` on `arduino:avr`
1.8.8 — **8,208 bytes of flash (25 %) and 710 bytes of RAM (34 %), no warnings**.

---

## 1. Read this first: why 08 and 09 felt uncontrollable

Two separate problems, and both are fixed here.

### 1.1 The firmware starved its own main loop

Both `08-bci-gaming` and `09-bci-mindgame` do this:

```cpp
OCR1A = 31249;                          // 512 Hz with a 16 MHz clock -> every 62.5 us
ISR(TIMER1_COMPA_vect) {
  float x = analogRead(INPUT_PIN);      // ~112 us on its own
  ... eleven float biquads ...          // ~50 us each on a 16 MHz AVR
}
```

One `analogRead` already costs ~112 µs, which is nearly twice the 62.5 µs gap between
interrupts. Add eleven software-float biquads and the ISR needs roughly **600 µs of work
for every 62.5 µs of time**. The compare flag is already set again when the ISR returns, so
it re-enters immediately: the hidden main loop gets a few instructions per pass, serial
output effectively stops, and the filter coefficients no longer match the real sample rate
because the ADC is being read as fast as the ISR can manage instead of at 512 Hz.

That alone is enough to make a game feel dead or random — and it is invisible, because the
ATmega328P keeps running happily with nothing printed.

**The fix here:** the timer ISR only reads the ADC and pushes a `uint16_t` into a 64-entry
ring buffer (~15 µs of work). Every filter runs in `loop()`, at **256 Hz**, where there is
plenty of headroom left for the serial port.

### 1.2 Fixed thresholds cannot fit your head

The old control value was `beta / (alpha + theta)` compared against a number chosen at
compile time (`BETA_THRESHOLD = 18.0`, or `focus > 48` in the browser). Absolute band power
depends on electrode impedance, gel, skull thickness, hair, the pill's gain and the day.
And relative beta power genuinely does not rise for everyone during effort — beta
event-related desynchronisation is weak or absent in a large fraction of people, especially
with a single forehead-to-ear derivation.

That is the "I cannot control beta" problem, and it is not something you can fix by
squinting at a threshold. See section 6.

---

## 2. What you need

| Item | Notes |
| --- | --- |
| BioAmp EXG Pill | The board from the other examples |
| BioAmp Cable v3 | 3 electrodes: REF / IN+ / IN− |
| 3 × gel electrodes | Forehead + both earlobes |
| Arduino UNO R3 + USB cable | A **data** cable, not charge-only |
| 3 × jumper wires | Female-to-male is easiest |
| Alcohol wipes, Nuprep, electrode gel | Contact quality is most of the result |
| Chrome or Edge on a laptop | For Web Serial |

---

## 3. Wiring

| BioAmp EXG Pill | Arduino UNO R3 |
| --- | --- |
| **VCC** | **5V** |
| **GND** | **GND** |
| **OUT** | **A0** |

Nothing else is connected. The board's LED blinks once per second so you can see the sketch
is alive.

### Where each electrode goes on your head

```
                 forehead midline
                        |
        ( IN+ )  <- 2 finger-widths above the eyebrows
           |
   [left ear]        [right ear]
  ( IN- )            ( REF )     <- bony bump BEHIND the lobe, not the lobe
```

| Lead on the cable | Colour in the BioAmp artwork | Place it on |
| --- | --- | --- |
| **IN+** | red | The centre of your forehead, on the midline, about two finger-widths above the inner ends of your eyebrows — between the Fp1 and Fp2 positions. Hairless skin only. |
| **IN−** | black | The bony bump directly behind **one** earlobe (the mastoid). Not the lobe itself, not the jaw, not the neck. |
| **REF** | yellow | The same bony bump behind the **other** earlobe. |

Left or right makes no difference, as long as IN− and REF are on **opposite ears** and you
keep the same choice every session.

The cable only fits one way: the three-way connector pushes into the pill's JST socket and
the leads emerge yellow / red / black, top to bottom. **Trust the REF / IN+ / IN− labels
printed on the pill, not the colours** — different BioAmp Cable revisions use different
ones.

REF is the amplifier's body reference, **not** Arduino GND. Never connect REF to GND.

**How to tell you got it right** (game open, electrodes on): the `SIGNAL` badge should read
`CLEAN` and the bars in the Signal lab should be alive. `NO CONTACT` is almost always REF.
`NOISY` is almost always the laptop charger or a dry pad. If the ship only reacts when you
blink, IN+ is too low — move it further up the midline.

Skin prep, in order, takes two minutes and decides the whole session: wipe with alcohol and
let it dry, rub a little Nuprep and wipe it off, press each electrode for 20–30 seconds,
then tape the cable to your shirt so it cannot tug on the pads.

---

## 4. Upload

1. Arduino IDE → **Tools → Board → Arduino UNO**, select the COM port.
2. Open `10-mindglide.ino` (keep `dsp.h` in the same folder — the IDE picks it up
   automatically).
3. Set `MAINS_HZ` to `50` or `60` for your region.
4. Upload. **Close the Serial Monitor afterwards** — only one program can own the port.

The sketch needs no libraries at all.

---

## 5. Play

1. Open `game/index.html` in Chrome or Edge, **or** run the tiny local server if the Connect
   button is unavailable:
   ```powershell
   cd 10-mindglide\game
   powershell -ExecutionPolicy Bypass -File .\serve.ps1
   ```
   then open `http://localhost:8000/`.
2. **Connect the BioAmp**, choose the UNO's COM port.
3. A **signal check** runs: 8 s relax, 10 s push, 6 s clench (skippable). It measures how
   *your* bands respond and configures the mixer.
4. Fly.

**No jump button:** the only continuous input is your attention level. Blinks and jaw
clenches are detected and *held out* of the control signal rather than being used as
commands.

### Practise the whole path without a board

Demo mode runs the **complete** flow — signal check, trainer, game — with a synthetic
signal, so you can learn the buttons before you have gel on your forehead.

| Demo input | Stands in for |
| --- | --- |
| Hold the mouse button (or `space`) | attention / beta up |
| Hold `C` | jaw clench |
| Nothing | relaxation |

Open **Demo mode → Run signal check** and the same three phases run, with demo-specific
instructions, and produce real mixer weights. Exactly the same path as with the board: the
only difference is where the numbers come from.

### Scored trainer

`Trainer` (or the button on the welcome screen, ready screen and run summary) runs a proper
session: **15 s relaxed baseline, then 5 × (20 s push + 8 s rest)**.

- A gold target line appears on the activation meter, placed just above your own resting
  level — not at some absolute number.
- Your score is the **percentage of each push spent above that line**, so consistency counts
  and a small signal is not punished.
- The target **rises** when you score 65+ and **falls** when you score under 30, so five
  rounds settle near the edge of what you can actually do.
- At the end you get per-round scores, an average, a grade, and the response it measured.
  **Use these weights & fly** applies them to the game immediately.

This is the fastest way to find out whether a mental strategy works: the trainer gives you a
number for it instead of a vague feeling that the ship is fighting you.

### Rules

| Event | Effect |
| --- | --- |
| Pass a gate | +5 |
| Collect a mote | +6 |
| Every 6 motes | +1 hull (max 5) |
| Touch a wall | −1 hull, 1.8 s of invulnerability |

Five hull points, so a run is a rhythm rather than a knife-edge. The gates start wide and
close in as you score — and the game measures your control authority and keeps them wider
for longer if your signal is small (section 6).

### Keyboard

| Key | Action |
| --- | --- |
| `D` | Demo mode (mouse/space = attention, `C` = clench) |
| `T` | Scored trainer |
| `L` | Signal lab |
| `R` | Re-run the signal check |
| `Esc` | End the current run |

Demo mode needs no hardware and exists so you can judge the game feel before wiring up.

---

## 6. The beta problem, and the workaround

This is the design core of the project, so it is worth reading even if the game already
plays well for you.

### 6.1 Every band is normalised against its own history

The firmware publishes **raw envelopes**. The browser converts each band to a log-domain
z-score against a slow per-band baseline:

```
z_band = (log(power) - mean(log power)) / spread(log power)
```

That removes electrode gain, gel quality, skull thickness and day-to-day drift from the
control signal completely. What is left is *change relative to your own recent self*, which
is the only thing a single dry-ish EEG channel is actually good at.

### 6.2 Whichever band you can move becomes the control channel

The signal check measures your response per band, in z units, between the relax and push
phases:

| Driver | Sign | Default weight |
| --- | --- | --- |
| Beta 13–25 Hz | rises with effort | 0.62 |
| Alpha 8–12 Hz (**blocking**) | *falls* with effort, so it is inverted | 0.38 |
| Theta 4–8 Hz | falls with alertness | 0.08 |
| Muscle 26–45 Hz | optional, off by default | 0.00 |

The measured responses are raised to the 1.25 power (favour the strongest driver), blended
30 % with the defaults for stability, and renormalised. So if your beta is flat but your
alpha drops when you look hard at something, alpha-blocking drives the glider instead. The
HUD shows the live split (`BETA 57`, `ALPHA 35`, …) so you always know what is steering.

### 6.3 Automatic gain

A weak response is amplified instead of being thrown away. The engine keeps a rolling
20-second window of the control value and maps its middle 60 % onto the full travel of the
ship, then passes it through `tanh` for a soft ceiling. Someone whose z-scores swing by 0.4
and someone whose swing by 3.0 both get the whole screen.

### 6.4 A neutral point that does not fight you

The baseline only re-centres quickly while you are *below* your neutral point; while you are
pushing it moves ~10× slower. Held effort therefore keeps climbing instead of being
"normalised away" after five seconds, while sweat and electrode drift are still absorbed.

### 6.5 Blinks are rejected, not used

The 1–5 Hz band is a blink/eye-movement detector. Its threshold is a multiple of your own
slow average, so it self-tunes. While an artefact is present the control value is **held**
(and released smoothly), rather than being zeroed, which avoids the old "ship slams to a
stop every time I blink" feel. Contact below 22 % and dropouts longer than 1.2 s decay the
control gently to neutral.

### 6.6 If nothing responds: muscle assist

After the signal check, if the sum of your EEG responses is essentially zero, the game says
so plainly and switches on **muscle assist** — a jaw clench (26–45 Hz, the temporalis
muscle, which this montage picks up strongly) is mixed in as a fourth driver. It is
announced, shown as an amber `MUSCLE` chip, and can be turned on or off at any time in the
Signal lab.

It is deliberately opt-in and visible: a muscle channel is not a brain channel, and the
point of the game is to know which one you are using. Use it to enjoy the game today, and
turn it off once you find an EEG strategy that works (section 7).

### 6.7 The gates also adapt to you

Gate height, scroll speed and spacing all scale with your measured `RESPONSE` (the z-span of
your control signal). Weak response ⇒ wider gates, slower scroll, longer gaps. Strong
response ⇒ they tighten up. You never get a jump your ship cannot physically make.

---

## 7. Finding *your* control strategy

Open the **Signal lab** (`L`) and spend 20 seconds on each of these, watching which bar
moves:

| Task | Band that usually responds |
| --- | --- |
| 17 × 23, then 39 × 17, in your head | Beta up |
| Reciting a list backwards, or naming 20 animals | Beta up |
| Staring fixedly at a point and analysing it | Alpha down |
| Visualising walking a familiar route | Alpha down, sometimes theta |
| Gentle jaw clench, tongue to the roof of the mouth | Muscle (26–45 Hz) |

Notes that matter more than the software:

- **Effort is mental, not physical.** Clenched jaw, held breath and raised shoulders put
  EMG into every band and make the signal meaningless.
- **Give it 2–5 seconds.** The envelopes are deliberately slow (0.30 s) and the game adds
  ~0.5 s of smoothing. Everything about EEG control is late; anticipate, do not react.
- **Keep your gaze on the screen.** Big eye movements are rejected as artefacts, which
  looks like a dead control for 300 ms.
- **Prefer one strategy per run.** Switching mental tasks mid-run mid-flight resets your own
  baseline.
- **Re-run the signal check** when you change electrodes, ears, or caffeine dose. It takes
  24 seconds.

---

## 8. Serial protocol

`115200` baud, 25 lines per second:

```
# MINDGLIDE v2 / BioAmp EXG Pill / Arduino UNO R3
# fs=256Hz mains=50Hz sampling=256Hz filtering=loop
# V,beta,alpha,theta,emg,artefact,mains,contact
V,12.345,8.120,4.006,1.220,0.640,1.2,93.4
```

| Field | Meaning |
| --- | --- |
| `beta` / `alpha` / `theta` / `emg` | Band envelopes (13–25, 8–12, 4–8, 26–45 Hz). Arbitrary units — the game normalises them. |
| `artefact` | 1–5 Hz envelope: blinks and eye movement |
| `mains` | Percentage of broadband energy the notch removed; a 50/60 Hz pickup meter |
| `contact` | 0–100 heuristic from ADC railing, mains and flat-line detection |

Lines starting with `#` are comments. The game also still reads the older
`09-bci-mindgame` five-field format (`focus,beta,alpha,artifact,noise`), so you can try this
page before re-flashing — but you only get beta and alpha control that way, and no contact,
mains or EMG data.

Anyone writing their own front end can consume this stream directly; it is plain CSV.

---

## 9. Filters

All coefficients are computed on the board at startup with the RBJ cookbook formulas, so
changing `SAMPLE_RATE` does not silently break the bands.

| Stage | Range | Order |
| --- | --- | --- |
| DC blocker | 0.1 Hz high-pass | 1 |
| Mains notch | 50 or 60 Hz, Q 12 | 2 |
| Theta | 4–8 Hz | 4 |
| Alpha | 8–12 Hz | 4 |
| Beta | 13–25 Hz | 4 (upper edge below jaw EMG) |
| EMG | 26–45 Hz | 4 |
| Artefact | 1–5 Hz | 4 |

`tools/dsp_test.cpp` compiles the real `dsp.h` on a desktop and sweeps sine waves through
it, checking that each frequency peaks in the right band and that 50/60 Hz is rejected:

```
g++ -O2 -std=c++11 -o dsp_test tools/dsp_test.cpp && ./dsp_test
```

Measured with this design (envelope units, 120-count input):

| Input | beta | alpha | theta | emg | artefact | peak |
| --- | --- | --- | --- | --- | --- | --- |
| 3 Hz | 2.3 | 3.4 | 30.6 | 0.4 | **81.9** | artefact |
| 6 Hz | 9.7 | 21.2 | **76.8** | 1.6 | 46.0 | theta |
| 10 Hz | 30.0 | **76.8** | 33.9 | 4.8 | 21.4 | alpha |
| 17 Hz | **75.2** | 16.6 | 10.4 | 16.5 | 8.6 | beta |
| 35 Hz | 23.1 | 2.3 | 2.1 | **76.1** | 2.0 | emg |
| 50 Hz | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | notched |

---

## 10. Tuning

Everything personal lives in the browser, not in the sketch, so you can tune without
re-flashing.

| Symptom | Fix |
| --- | --- |
| Ship drifts up or down for a long time | Wait ~10 s; the baseline and auto-gain settle on their own. If it persists, re-run the check (`R`). |
| Ship is twitchy | The auto-gain is too aggressive for your swings. In `SignalEngine.push()`, change `1.9 / span` to `1.5 / span`. |
| Ship is sluggish | Change the smoothing `d * / 0.2` in `push()` to `d / 0.14`, or raise `-c * 218` in `updateGame()` to `-c * 260`. |
| Blinks still move the ship | Raise the gate multiplier in `push()`: `this.artEma * 3.2` → `* 4.5`. Also check `SIGNAL` is not `NOISY`, and try the Fp1/Fp2 bipolar montage (IN+ left forehead, IN− right forehead, REF earlobe), which cancels blinks much better — then re-run the check. |
| Too easy | In `updateGame()`, raise the base speed `128` and lower the `+ ease * 66` gate bonus. |
| Too hard | Raise `+ ease * 66` to `* 90`, or set `G.maxHull = 7`. |
| `RESPONSE` stays near 0.3 | Your control range really is small: run the Signal lab, then leave muscle assist on. |
| HUD `SIGNAL` says NOISY | Unplug the laptop charger, move away from mains cables, let the gel settle, relax your jaw. Check `MAINS_HZ` matches your country. |

Firmware-side knobs: `MAINS_HZ`, `SAMPLE_RATE` (keep 256), and the envelope time constants
in `dsp.h` (`0.30 s` bands, `0.09 s` artefact).

---

## 11. Troubleshooting

| Symptom | Cause / fix |
| --- | --- |
| Connect button greyed out | Browser has no Web Serial. Use Chrome/Edge, or run `serve.ps1` and use `http://localhost:8000`. |
| "Could not open the port" | Arduino Serial Monitor or Plotter still open; wrong port; charge-only cable. |
| "No data" | Sketch not running, or the monitor is open somewhere else. Re-upload, press reset, reconnect. |
| Flat line / `NO CONTACT` | REF not on an earlobe, cable not fully clicked into the pill, dry gel. |
| Huge 50/60 Hz buzz, `NOISY` | Laptop charger, mains cables, or the wrong `MAINS_HZ`. Run on battery. |
| Ship only reacts to blinking | Electrodes too close to the eyes, or pure artefact pickup. Move IN+ up the midline / use the bipolar montage. |
| Nothing ever moves | Look at the SIGNAL field: if it says `NOISY` or `NO CONTACT`, fix the electrodes first. Then open the Signal lab and check that *some* band moves at all. |
| Game is blank | Chrome/Edge, and make sure the page is not in a background tab (browsers pause animation frames in hidden tabs). |

---

## 12. What this can and cannot do

Honest answers, because "will it accurately play the game?" deserves one.

**What is real.** The pill amplifies a genuine potential difference between your forehead
and an earlobe at roughly 1 µV per division; the UNO digitises it; the bands you see are
true alpha/beta/theta/EMG energy from your scalp. When the Signal lab bar moves because you
started doing arithmetic, that is your brain, not a random number.

**What it is not.**

- **One channel, no spatial resolution.** It cannot tell you *where* activity came from, and
  it cannot isolate a "focus" centre. It reports how the overall mix at that one spot
  changed relative to a minute ago.
- **"Accurately" is the wrong bar.** Absolute band power is not comparable between people
  or between days. That is exactly why this build normalises per band instead of using a
  fixed threshold — there is no universal number to hit.
- **It is slow.** Firmware envelopes take 0.30 s, the game smooths for another ~0.2 s, so
  expect roughly **0.6–1.0 s** between effort and visible motion. Every BCI feels like this.
  Anticipate gates; do not react to them.
- **Blinks and clenches are loud.** They are 10–100× the size of EEG. The gate in `push()`
  removes most of that, but a hard blink during a tight gate will still cost you.
- **Bad contact beats any algorithm.** If the pads are dry or REF is floating, no amount of
  processing recovers a signal. Look at `SIGNAL` first, always.

**What to expect on a first session.** In practice, with decent prep on a forehead-to-ear
montage: most people see a usable alpha-blocking response, a fair number see a clear beta
rise, and a minority see very little of either. That last group is not doing it wrong —
beta desynchronisation simply varies by person — and it is the group the mixer, the auto-gain
and muscle assist exist for. If your `RESPONSE` sits around 0.3, use the trainer and leave
muscle assist on; the game stays playable.

**What I cannot promise.** I cannot tell you it will play well on *your* head before you put
the electrodes on. Nobody can, including commercial single-channel devices. What I can say
is that the loop will run, the numbers are real, and the game adapts to whatever range you
produce. Run the signal check, look at `RESPONSE` and the two response values on the ready
screen, and let those numbers — not hope — decide whether to change montage, strategy or
settings.

---

## 13. Files

| File | Purpose |
| --- | --- |
| `10-mindglide.ino` | Firmware: timer sampling, ring buffer, serial publishing |
| `dsp.h` | All filters, envelopes and quality metrics (no Arduino dependencies, unit-testable) |
| `game/index.html` | The whole game: signal engine, calibration, canvas rendering, Web Serial |
| `game/serve.ps1` | Optional loopback web server for Web Serial |
| `tools/dsp_test.cpp` | Desktop filter test — compiles the real `dsp.h` |

---

## 14. Safety

This is a DIY neuroscience demo, **not a medical device**. It does not diagnose, treat or
monitor anything, and the "attention" number is a relative, session-specific quantity, not a
measurement. Do not use it with implanted electronic devices, if you have a history of
seizures, or while driving or operating machinery. Stop if you feel discomfort or skin
irritation.
