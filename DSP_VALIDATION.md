# DSP Validation

This document records what is actually known about the signal processing. It
does **not** claim that the filters have been validated on a human, on a
BioAmp EXG Pill, or on an AVR at runtime. It records host-side numerical tests
and one AVR compile.

Reproduce:

```bash
make test       # band, notch, DC, flat-line, saturation, noise, step, out-of-band
make compare    # 4th-order vs one-section frequency response
```

Both commands compile the same `10-mindglide/dsp.h` used by the firmware.

---

## 1. Design under test

| Stage | Implementation | Parameter |
| --- | --- | --- |
| DC blocker | one-pole high-pass, fixed step 0.0025 | ≈0.1 Hz at 256 Hz |
| Mains notch | RBJ notch | 50 or 60 Hz, Q = 12 |
| Theta | two cascaded RBJ band-passes | 4–8 Hz |
| Alpha | two cascaded RBJ band-passes | 8–12 Hz |
| Beta | two cascaded RBJ band-passes | 13–25 Hz |
| EMG | two cascaded RBJ band-passes | 26–45 Hz |
| Artefact | two cascaded RBJ band-passes | 1–5 Hz |
| Envelope | mean absolute value, one-pole smoothing | τ = 0.30 s (0.09 s artefact) |
| Mains estimate | energy removed by the notch | 0..1 internally |
| Contact | rail fraction, flat-line time, mains | 0..100 |

The cascade is two **identical** second-order sections per band. `bqBand()`
scales Q by 0.65 so the resulting −3 dB edges land on the requested `f1..f2`
instead of collapsing inward.

---

## 2. Pass/stop-band sweep

30 s of a 120-count sine on a 512-count offset, 50 Hz notch. Envelope units
are arbitrary.

| Input | beta | alpha | theta | emg | artefact | mains % | dominant |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1.5 Hz | 0.545 | 0.748 | 7.340 | 0.117 | 46.623 | 0.0 | artefact |
| 3 Hz | 2.298 | 3.403 | 30.565 | 0.395 | 81.947 | 0.0 | artefact |
| 6 Hz | 9.736 | 21.160 | 76.790 | 1.616 | 46.039 | 0.0 | theta |
| 10 Hz | 29.995 | 76.772 | 33.879 | 4.768 | 21.398 | 0.0 | alpha |
| 13 Hz | 52.278 | 41.015 | 18.854 | 8.617 | 13.809 | 0.0 | beta |
| 17 Hz | 75.217 | 16.637 | 10.443 | 16.501 | 8.600 | 0.1 | beta |
| 22 Hz | 65.780 | 7.793 | 5.942 | 32.368 | 5.276 | 0.1 | beta |
| 27 Hz | 43.916 | 4.528 | 3.798 | 54.905 | 3.542 | 0.2 | emg |
| 35 Hz | 23.073 | 2.341 | 2.121 | 76.078 | 2.045 | 0.5 | emg |
| 44 Hz | 12.329 | 1.273 | 1.198 | 49.541 | 1.184 | 3.1 | emg |
| 50 Hz | 0.082 | 0.067 | 0.038 | 0.108 | 0.044 | 99.7 | emg |
| 60 Hz | 5.154 | 0.550 | 0.531 | 17.636 | 0.535 | 1.2 | emg |
| 90 Hz | 1.034 | 0.125 | 0.119 | 3.010 | 0.127 | 0.1 | emg |

Observations:

- Each intended band dominates at its centre.
- The 50 Hz notch removes 99.7% of a pure 50 Hz tone.
- With `MAINS_HZ = 50`, a 60 Hz tone is **not** notched (expected). The 60 Hz
  run with the notch set to 60 Hz removes 99.7%.
- 60 Hz still leaks into the 26–45 Hz EMG envelope because the band-pass has
  finite stop-band rejection (envelope 17.6 vs 76.1 at 35 Hz). This is a
  property of a 4th-order 26–45 Hz filter, not a bug.
- 90 Hz is attenuated relative to the EMG passband but is not zero.

**Consequence:** contact/quality logic must not treat a strong 50/60 Hz
component as brain activity. The `mains` estimate is the intended guard.

---

## 3. Robustness cases

| Case | beta | alpha | theta | emg | artefact | contact | railFrac |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| DC 700, 30 s | 0.000 | 0.000 | 0.000 | 0.000 | 0.000 | 55.0 | 0.000 |
| flat 512, 5 s | 0.001 | 0.001 | 0.010 | 0.000 | 0.452 | 56.1 | 0.000 |
| rail 1023, 2 s | 0.072 | 0.151 | 0.390 | 0.040 | 5.890 | 0.0 | 0.834 |
| uniform noise ±120 | 17.172 | 13.365 | 10.991 | 19.754 | 6.962 | 98.5 | 0.000 |
| DC step 512 → 700 | 0.000 | 0.000 | 0.000 | 0.000 | 0.009 | 55.0 | 0.000 |
| 100 Hz | 0.529 | 0.066 | 0.062 | 1.487 | 0.062 | 100.0 | 0.000 |
| 127 Hz | 0.084 | 0.034 | 0.030 | 0.100 | 0.038 | 100.0 | 0.000 |

Assertions enforced by `make test`:

- DC offset does not leak into any band envelope (`max < 0.05`).
- A flat line lowers contact below 80 within 5 s.
- A railed input raises `railFrac > 0.5` and drops contact below 20.
- Broadband noise produces bounded envelopes and does not destroy contact.
- A DC step settles; no NaN/Inf and no indefinite ringing.
- 100 Hz is attenuated to <10% of the 35 Hz EMG envelope.
- 127 Hz does not drive any envelope above 1.0.
- Every published field is finite in all scenarios.

Note: a **step** is not a flat line. After a 188-count step the DC blocker
takes several seconds to decay, so contact does not drop immediately; the
13-second step test confirms it eventually settles.

---

## 4. 4th order vs the reduced one-section design

The reduced-memory reference file was not present in the repository. The
alternative was modelled with the same centre frequency and the same Q that
`bqBand()` chooses, so only the filter order differs.

| Band | 4th-order −3 dB | 2nd-order −3 dB | Bandwidth ratio |
| --- | --- | --- | ---: |
| Theta 4–8 | 4.02–7.96 Hz | 3.37–9.48 Hz | 1.55× |
| Alpha 8–12 | 8.03–11.94 Hz | 7.21–13.29 Hz | 1.55× |
| Beta 13–25 | 13.15–24.56 Hz | 11.14–28.72 Hz | 1.54× |
| EMG 26–45 | 26.72–43.16 Hz | 23.35–48.43 Hz | 1.53× |
| Artefact 1–5 | 1.01–4.96 Hz | 0.73–6.86 Hz | 1.55× |

Stop-band gain relative to peak (4th / 2nd), in dB:

| Band | at `f1` | at `f2` | at `2·f2` | at `3·f2` |
| --- | ---: | ---: | ---: | ---: |
| Theta | −3.1 / −1.5 | −3.1 / −1.5 | −16.0 / −8.0 | −23.8 / −11.9 |
| Alpha | −3.1 / −1.6 | −3.1 / −1.6 | −21.8 / −10.9 | −30.9 / −15.4 |
| Beta | −3.2 / −1.6 | −3.3 / −1.7 | −18.6 / −9.3 | −30.0 / −15.0 |
| EMG | −3.6 / −1.8 | −4.0 / −2.0 | −28.1 / −14.1 | (Nyquist) |
| Artefact | −3.1 / −1.5 | −3.1 / −1.5 | −10.7 / −5.3 | −16.7 / −8.3 |

The one-section version saves **140 bytes** of biquad state but:

- widens every band by ~1.55×;
- roughly halves the stop-band slope (12 vs 24 dB/octave);
- lets more alpha/EMG into the beta envelope, which directly worsens the
  trainer's false-positive problem.

**Conclusion:** keep the 4th-order design. There is enough SRAM (572 B free)
that sacrificing selectivity is unjustified.

---

## 5. What has not been tested

- Real BioAmp EXG Pill output, electrode impedance, motion artefacts, or
  human alpha/beta responses.
- AVR execution time and numerical behaviour of the soft-float implementation
  on the actual target. avr-gcc uses 32-bit `double` on AVR, but cycle costs
  and compiler optimisations differ from the host.
- Anti-alias behaviour above Nyquist. There is no explicit anti-alias filter in
  firmware; this relies on the analogue front end.
- Long-run coefficient drift or state growth over hours.
- The missing reduced-memory source file. The comparison above is a model, not
  a measurement of that file.

These are Stage 3–7 tasks. Until they are done, the envelopes are experimental
relative measures, not calibrated band powers.
