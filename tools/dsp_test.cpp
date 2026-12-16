// Host-side verification of 10-mindglide/dsp.h
// -------------------------------------------------
// Builds the *same* header the Arduino sketch uses and exercises it with
// synthetic signals, so filter design and numerical robustness can be checked
// without hardware:
//
//   g++ -O2 -std=c++11 -Wall -Wextra -I10-mindglide
//       -o dsp_test tools/dsp_test.cpp && ./dsp_test
//   (or simply: make test)
//
// These tests verify *signal processing*, not the biological meaning of the
// envelopes. They do not replace on-hardware timing or real-EEG validation.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "dsp.h"

static const float FS = 256.0f;

struct Row {
  float f, beta, alpha, theta, emg, art, mains, contact, rail;
};

struct Config {
  float freq, amp, dc, noise, seconds, mains;
};

static Config cfg(float freq, float amp, float dc, float noise,
                  float seconds, float mains) {
  Config c;
  c.freq = freq; c.amp = amp; c.dc = dc; c.noise = noise;
  c.seconds = seconds; c.mains = mains;
  return c;
}

static Row run(const Config &c) {
  EEGFrontEnd fe;
  fe.init(FS, c.mains);

  const int total = (int)(FS * c.seconds);
  uint32_t rng = 0x12345678u;                 // deterministic noise
  for (int i = 0; i < total; i++) {
    float t = (float)i / FS;
    float v = c.dc;
    if (c.freq > 0.0f) v += c.amp * sinf(2.0f * (float)PI * c.freq * t);
    if (c.noise > 0.0f) {
      rng = rng * 1664525u + 1013904223u;
      float n = ((rng >> 8) & 0xFFFF) / 65535.0f * 2.0f - 1.0f;
      v += c.noise * n;
    }
    if (v < 0.0f) v = 0.0f;
    if (v > 1023.0f) v = 1023.0f;
    fe.push((uint16_t)(v + 0.5f));
  }

  Row r;
  r.f = c.freq;
  r.beta = fe.envBeta;
  r.alpha = fe.envAlpha;
  r.theta = fe.envTheta;
  r.emg = fe.envEmg;
  r.art = fe.envArt;
  r.mains = fe.mains;
  r.contact = fe.contact;
  r.rail = fe.railFrac;
  return r;
}

static Row sweep(float freq, float mainsHz, float amp = 120.0f) {
  return run(cfg(freq, amp, 512.0f, 0.0f, 30.0f, mainsHz));
}

static bool finiteRow(const Row &r) {
  return std::isfinite(r.beta) && std::isfinite(r.alpha) &&
         std::isfinite(r.theta) && std::isfinite(r.emg) &&
         std::isfinite(r.art) && std::isfinite(r.mains) &&
         std::isfinite(r.contact) && std::isfinite(r.rail);
}

static float envelopeMax(const Row &r) {
  float m = r.beta;
  if (r.alpha > m) m = r.alpha;
  if (r.theta > m) m = r.theta;
  if (r.emg > m) m = r.emg;
  if (r.art > m) m = r.art;
  return m;
}

static const char *dominant(const Row &r) {
  float best = r.beta;
  const char *name = "beta";
  if (r.alpha > best) { best = r.alpha; name = "alpha"; }
  if (r.theta > best) { best = r.theta; name = "theta"; }
  if (r.emg > best) { best = r.emg; name = "emg"; }
  if (r.art > best) { best = r.art; name = "artefact"; }
  return name;
}

// A mid-run DC step: 3 s at 512, then 10 s at 700. Checks that the DC blocker
// and filters settle without producing an unbounded or NaN response.
static Row stepTest() {
  EEGFrontEnd fe;
  fe.init(FS, 50.0f);
  const int first = (int)(FS * 3.0f);
  for (int i = 0; i < (int)(FS * 13.0f); i++) {
    uint16_t raw = (i < first) ? 512 : 700;
    fe.push(raw);
  }
  Row r;
  r.f = 0.0f;
  r.beta = fe.envBeta; r.alpha = fe.envAlpha; r.theta = fe.envTheta;
  r.emg = fe.envEmg; r.art = fe.envArt; r.mains = fe.mains;
  r.contact = fe.contact; r.rail = fe.railFrac;
  return r;
}

static int fails = 0;

static void expect(bool ok, const char *what) {
  if (!ok) { printf("FAIL: %s\n", what); fails++; }
}

int main() {
  const float freqs[] = {1.5f, 3.0f, 6.0f, 10.0f, 13.0f, 17.0f, 22.0f, 27.0f,
                         35.0f, 44.0f, 50.0f, 60.0f, 90.0f};
  const int nf = (int)(sizeof(freqs) / sizeof(freqs[0]));

  printf("=== 50 Hz mains notch ===\n");
  printf("%6s %9s %9s %9s %9s %9s %8s  %s\n",
         "Hz", "beta", "alpha", "theta", "emg", "art", "mains%", "dominant");
  for (int i = 0; i < nf; i++) {
    Row r = sweep(freqs[i], 50.0f);
    printf("%6.1f %9.3f %9.3f %9.3f %9.3f %9.3f %8.1f  %s\n",
           r.f, r.beta, r.alpha, r.theta, r.emg, r.art,
           r.mains * 100.0f, dominant(r));
  }

  printf("\n=== 60 Hz mains notch ===\n");
  printf("%6s %9s %9s %9s %9s %9s %8s\n",
         "Hz", "beta", "alpha", "theta", "emg", "art", "mains%");
  const float m60[] = {17.0f, 35.0f, 50.0f, 60.0f, 90.0f};
  for (int i = 0; i < 5; i++) {
    Row r = sweep(m60[i], 60.0f);
    printf("%6.1f %9.3f %9.3f %9.3f %9.3f %9.3f %8.1f\n",
           r.f, r.beta, r.alpha, r.theta, r.emg, r.art, r.mains * 100.0f);
  }

  // ---- band ranking ------------------------------------------------
  Row a10 = sweep(10.0f, 50.0f);
  expect(a10.alpha > a10.beta && a10.alpha > a10.theta,
         "10 Hz should peak in alpha");

  Row a17 = sweep(17.0f, 50.0f);
  expect(a17.beta > a17.alpha && a17.beta > a17.emg,
         "17 Hz should peak in beta");

  Row a6 = sweep(6.0f, 50.0f);
  expect(a6.theta > a6.alpha, "6 Hz should peak in theta");

  Row a35 = sweep(35.0f, 50.0f);
  expect(a35.emg > a35.beta, "35 Hz should peak in emg");

  Row a3 = sweep(3.0f, 50.0f);
  expect(a3.art > a3.theta && a3.art > a3.alpha,
         "3 Hz should peak in the artefact band");

  Row a44 = sweep(44.0f, 50.0f);
  expect(a44.emg > a44.beta && a44.emg > 0.5f * a35.emg,
         "44 Hz should still reach the emg band");

  // ---- mains rejection ---------------------------------------------
  Row a50 = sweep(50.0f, 50.0f);
  expect(a50.beta < 0.25f * a17.beta, "50 Hz passed the 50 Hz notch");

  Row b60 = sweep(60.0f, 60.0f);
  expect(b60.beta < 0.25f * a17.beta, "60 Hz passed the 60 Hz notch");

  // ---- out-of-band --------------------------------------------------
  Row a100 = sweep(100.0f, 50.0f);
  expect(a100.emg < 0.10f * a35.emg,
         "100 Hz should be attenuated well below the emg passband");
  Row a127 = sweep(127.0f, 50.0f);
  expect(envelopeMax(a127) < 1.0f,
         "127 Hz (near Nyquist) should not drive the envelopes");

  // ---- DC, flat line, saturation ------------------------------------
  Row dc = run(cfg(0.0f, 0.0f, 700.0f, 0.0f, 30.0f, 50.0f));
  expect(finiteRow(dc), "DC input produced a non-finite value");
  expect(envelopeMax(dc) < 0.05f, "DC offset leaked into the band envelopes");

  Row flat = run(cfg(0.0f, 0.0f, 512.0f, 0.0f, 5.0f, 50.0f));
  expect(finiteRow(flat), "flat line produced a non-finite value");
  expect(flat.contact < 80.0f, "flat line should lower contact quality");

  Row rail = run(cfg(0.0f, 0.0f, 1023.0f, 0.0f, 2.0f, 50.0f));
  expect(finiteRow(rail), "railed input produced a non-finite value");
  expect(rail.rail > 0.5f, "railed input should raise railFrac");
  expect(rail.contact < 20.0f, "railed input should drop contact to near zero");

  // ---- noise --------------------------------------------------------
  Row noise = run(cfg(0.0f, 0.0f, 512.0f, 120.0f, 30.0f, 50.0f));
  expect(finiteRow(noise), "noise produced a non-finite value");
  expect(envelopeMax(noise) < 100.0f, "noise envelopes should stay bounded");
  expect(noise.contact > 50.0f, "broadband noise alone should not destroy contact");

  // ---- step response ------------------------------------------------
  Row step = stepTest();
  expect(finiteRow(step), "DC step produced a non-finite value");
  expect(step.art < 1.0f, "DC step should settle, not ring indefinitely");
  expect(step.contact < 80.0f, "DC/flat step should be reported as poor signal");

  printf("\n=== robustness ===\n");
  printf("%-14s %7s %7s %7s %7s %7s %7s %8s\n",
         "case", "beta", "alpha", "theta", "emg", "art", "contact", "rail");
  struct Named { const char *name; Row r; };
  const Named cases[] = {
    {"DC 700", dc}, {"flat", flat}, {"rail 1023", rail},
    {"noise", noise}, {"step", step}, {"100 Hz", a100}, {"127 Hz", a127}
  };
  for (int i = 0; i < 7; i++) {
    const Row &r = cases[i].r;
    printf("%-14s %7.3f %7.3f %7.3f %7.3f %7.3f %7.1f %8.3f\n",
           cases[i].name, r.beta, r.alpha, r.theta, r.emg, r.art,
           r.contact, r.rail);
  }

  // ---- all published values must be finite in every case ------------
  bool allFinite = true;
  for (int i = 0; i < nf; i++) allFinite &= finiteRow(sweep(freqs[i], 50.0f));
  for (int i = 0; i < 5; i++) allFinite &= finiteRow(sweep(m60[i], 60.0f));
  allFinite &= finiteRow(dc) && finiteRow(flat) && finiteRow(rail) &&
               finiteRow(noise) && finiteRow(step);
  expect(allFinite, "one or more scenarios produced NaN/Inf");

  printf("\n%s (%d failure%s)\n", fails ? "FAILED" : "ALL FILTER CHECKS PASSED",
         fails, fails == 1 ? "" : "s");
  return fails ? 1 : 0;
}
