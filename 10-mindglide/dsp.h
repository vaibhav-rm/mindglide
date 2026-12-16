// ============================================================================
//  MindGlide DSP front-end for the BioAmp EXG Pill + Arduino UNO R3
// ============================================================================
//
//  This header is pure C++ with no Arduino dependencies, so the exact same
//  code that runs on the ATmega328P can also be compiled and measured on a
//  desktop (see tools/dsp_test.cpp). That is how the filter bands below were
//  verified instead of being copied from a calculator and hoped for.
//
//  Filter design (RBJ audio-EQ cookbook):
//    * one 2nd-order notch on the mains frequency
//    * five 4th-order band-passes (two identical 2nd-order sections each)
//    * a 0.1 Hz DC blocker in front of everything
//    * envelope followers (mean |x| with exponential smoothing)
//
//  Everything is calculated at startup from SAMPLE_RATE, so changing the
//  sample rate does not silently break the bands.
// ============================================================================

#ifndef MINDGLIDE_DSP_H
#define MINDGLIDE_DSP_H

#include <math.h>
#include <stdint.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// ---------------------------------------------------------------------------
//  Biquad, Direct Form II Transposed. Three multiplies per input sample for
//  the output plus two for the state update: the cheapest stable structure on
//  an 8-bit MCU with a software float library.
// ---------------------------------------------------------------------------
struct Biquad {
  float b0, b1, b2, a1, a2;
  float z1, z2;
};

static inline void bqReset(Biquad &q) {
  q.z1 = 0.0f;
  q.z2 = 0.0f;
}

static inline float bqStep(Biquad &q, float x) {
  float y = q.b0 * x + q.z1;
  q.z1 = q.b1 * x - q.a1 * y + q.z2;
  q.z2 = q.b2 * x - q.a2 * y;
  return y;
}

// Notch: passband gain 1, exact zero at f0.
static inline void bqNotch(Biquad &q, float f0, float Q, float fs) {
  float w0 = 2.0f * (float)PI * f0 / fs;
  float cw = cosf(w0);
  float alpha = sinf(w0) / (2.0f * Q);
  float a0 = 1.0f + alpha;
  q.b0 = 1.0f / a0;
  q.b1 = -2.0f * cw / a0;
  q.b2 = 1.0f / a0;
  q.a1 = -2.0f * cw / a0;
  q.a2 = (1.0f - alpha) / a0;
  bqReset(q);
}

// Band-pass (constant skirt gain, peak gain = Q).
static inline void bqBandpass(Biquad &q, float f0, float Q, float fs) {
  float w0 = 2.0f * (float)PI * f0 / fs;
  float cw = cosf(w0);
  float alpha = sinf(w0) / (2.0f * Q);
  float a0 = 1.0f + alpha;
  q.b0 = alpha / a0;
  q.b1 = 0.0f;
  q.b2 = -alpha / a0;
  q.a1 = -2.0f * cw / a0;
  q.a2 = (1.0f - alpha) / a0;
  bqReset(q);
}

// 4th-order band-pass = two identical 2nd-order sections.
//
// Cascading two band-passes narrows the -3 dB band (the response is squared,
// so the edges are where each stage is at -1.5 dB). Scaling each stage's Q by
// 0.65 puts the resulting edges back on the requested f1/f2, which keeps the
// beta band's upper edge at 25 Hz where jaw/neck EMG starts.
static inline void bqBand(Biquad &s1, Biquad &s2,
                          float f1, float f2, float fs) {
  float f0 = sqrtf(f1 * f2);
  float bw = f2 - f1;
  if (bw < 0.5f) bw = 0.5f;
  float q = 0.65f * f0 / bw;
  bqBandpass(s1, f0, q, fs);
  bqBandpass(s2, f0, q, fs);
}

// ---------------------------------------------------------------------------
//  The complete single-channel EEG front-end.
//
//  push() takes one raw 10-bit ADC reading. It is called from loop(), never
//  from an interrupt: a single float biquad costs roughly 50 us on a 16 MHz
//  AVR, and eleven of them per sample cannot fit in a high-rate timer ISR.
//  (That mistake is why the older examples starve the main loop.)
// ---------------------------------------------------------------------------
struct EEGFrontEnd {
  Biquad notch;
  Biquad aA, aB;   // alpha 8-12 Hz
  Biquad bA, bB;   // beta 13-25 Hz
  Biquad tA, tB;   // theta 4-8 Hz
  Biquad eA, eB;   // EMG 26-45 Hz (jaw / neck muscle)
  Biquad rA, rB;   // artefact 1-5 Hz (blinks, eye movement)

  float fs;
  float dc;         // DC blocker state

  // Published values. All are "envelope units" (arbitrary, gain dependent),
  // which is exactly what the browser needs: it normalises each band against
  // its own recent history, so absolute calibration is unnecessary.
  float envAlpha, envBeta, envTheta, envEmg, envArt;
  float mains;      // 0..1, share of energy that the mains notch removed
  float contact;    // 0..100, rough electrode/contact quality
  float railFrac;   // fraction of samples pinned to the ADC rails

  float envStep;
  float artStep;

  void init(float sampleRate, float mainsHz) {
    fs = sampleRate;

    dc = 0.0f;
    envAlpha = envBeta = envTheta = envEmg = envArt = 0.0f;
    envPre = envPost = 0.0f;
    mains = 0.0f;
    contact = 100.0f;
    railFrac = 0.0f;
    flatFor = 0.0f;

    // 1 - exp(-1/(fs*tau)) is the per-sample step of a one-pole follower.
    envStep = 1.0f - expf(-1.0f / (fs * 0.30f));   // tau 0.30 s
    artStep = 1.0f - expf(-1.0f / (fs * 0.09f));   // tau 0.09 s (fast, blinks)

    bqNotch(notch, mainsHz, 12.0f, fs);
    bqBand(aA, aB, 8.0f, 12.0f, fs);
    bqBand(bA, bB, 13.0f, 25.0f, fs);
    bqBand(tA, tB, 4.0f, 8.0f, fs);
    bqBand(eA, eB, 26.0f, 45.0f, fs);
    bqBand(rA, rB, 1.0f, 5.0f, fs);
  }

  // Pre/post-notch envelope, used to estimate how much mains hum is present.
  float envPre, envPost;
  float flatFor;

  void push(uint16_t raw) {
    const bool railed = (raw < 4 || raw > 1019);
    railFrac += 0.0035f * ((railed ? 1.0f : 0.0f) - railFrac);

    // ---- DC blocker (~0.1 Hz). The pill's output sits at some arbitrary
    // offset; removing it keeps the notch and the band-passes in range.
    float x = (float)raw;
    dc += 0.0025f * (x - dc);
    x -= dc;

    envPre += 0.02f * (fabsf(x) - envPre);

    // ---- Mains notch.
    float y = bqStep(notch, x);
    envPost += 0.02f * (fabsf(y) - envPost);

    // ---- Bands.
    float a = bqStep(aB, bqStep(aA, y));
    float b = bqStep(bB, bqStep(bA, y));
    float t = bqStep(tB, bqStep(tA, y));
    float e = bqStep(eB, bqStep(eA, y));
    float r = bqStep(rB, bqStep(rA, y));

    envAlpha += envStep * (fabsf(a) - envAlpha);
    envBeta  += envStep * (fabsf(b) - envBeta);
    envTheta += envStep * (fabsf(t) - envTheta);
    envEmg   += envStep * (fabsf(e) - envEmg);
    envArt   += artStep * (fabsf(r) - envArt);

    // ---- Mains estimate: the share of broadband energy the notch removed.
    // EEG lives below 45 Hz and survives the notch, so a high value here
    // means real 50/60 Hz pickup, not brain activity.
    float m = (envPre - envPost) / (envPre + 0.02f);
    if (m < 0.0f) m = 0.0f;
    if (m > 1.0f) m = 1.0f;
    mains += 0.004f * (m - mains);

    // ---- Contact quality.
    // Railing means the amplifier is saturated (electrode off, REF missing).
    // A flat line for a second or more means nothing is connected at all.
    float total = envAlpha + envBeta + envTheta + envEmg;
    if (total < 0.04f) flatFor += 1.0f; else flatFor = 0.0f;
    if (flatFor > fs) flatFor = fs;

    float target = 100.0f - 380.0f * railFrac - 55.0f * mains;
    if (flatFor >= fs) target -= 45.0f;
    if (target < 0.0f) target = 0.0f;
    if (target > 100.0f) target = 100.0f;
    contact += 0.02f * (target - contact);
  }
};

#endif  // MINDGLIDE_DSP_H
