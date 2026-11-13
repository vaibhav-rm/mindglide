// Desktop verification of 10-mindglide/dsp.h
// -------------------------------------------
// Builds the *same* header the Arduino sketch uses and sweeps sine waves
// through it, so the band edges can be checked without hardware.
//
//   g++ -O2 -std=c++11 -o dsp_test dsp_test.cpp && ./dsp_test
//
// Expected behaviour (envelope units are arbitrary, only the ranking matters):
//   10 Hz  -> alpha dominates
//   17 Hz  -> beta dominates
//   6 Hz   -> theta dominates
//   3 Hz   -> artefact dominates
//   35 Hz  -> emg dominates
//   50 Hz  -> heavily attenuated everywhere (notch)

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "../dsp.h"

static const float FS = 256.0f;

struct Row {
  float f, beta, alpha, theta, emg, art, mains, contact;
};

static Row sweep(float freq, float mainsHz, float amp = 120.0f) {
  EEGFrontEnd fe;
  fe.init(FS, mainsHz);

  const int total = (int)(FS * 30.0f);      // 30 s
  for (int i = 0; i < total; i++) {
    float t = (float)i / FS;
    float v = 512.0f + amp * sinf(2.0f * (float)PI * freq * t);
    if (v < 0) v = 0;
    if (v > 1023) v = 1023;
    fe.push((uint16_t)(v + 0.5f));
  }

  Row r;
  r.f = freq;
  r.beta = fe.envBeta;
  r.alpha = fe.envAlpha;
  r.theta = fe.envTheta;
  r.emg = fe.envEmg;
  r.art = fe.envArt;
  r.mains = fe.mains;
  r.contact = fe.contact;
  return r;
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

  // ---- assertions -------------------------------------------------------
  int fails = 0;

  Row a10 = sweep(10.0f, 50.0f);
  if (!(a10.alpha > a10.beta && a10.alpha > a10.theta)) {
    printf("FAIL: 10 Hz should peak in alpha\n"); fails++;
  }
  Row a17 = sweep(17.0f, 50.0f);
  if (!(a17.beta > a17.alpha && a17.beta > a17.emg)) {
    printf("FAIL: 17 Hz should peak in beta\n"); fails++;
  }
  Row a6 = sweep(6.0f, 50.0f);
  if (!(a6.theta > a6.alpha)) {
    printf("FAIL: 6 Hz should peak in theta\n"); fails++;
  }
  Row a35 = sweep(35.0f, 50.0f);
  if (!(a35.emg > a35.beta)) {
    printf("FAIL: 35 Hz should peak in emg\n"); fails++;
  }
  Row a3 = sweep(3.0f, 50.0f);
  if (!(a3.art > a3.theta && a3.art > a3.alpha)) {
    printf("FAIL: 3 Hz should peak in the artefact band\n"); fails++;
  }
  Row a50 = sweep(50.0f, 50.0f);
  if (!(a50.beta < 0.25f * a17.beta)) {
    printf("FAIL: 50 Hz passed the notch (beta=%.3f vs %.3f)\n",
           a50.beta, a17.beta); fails++;
  }
  Row a44 = sweep(44.0f, 50.0f);
  if (!(a44.emg > a44.beta && a44.emg > 0.5f * a35.emg)) {
    printf("FAIL: 44 Hz should still reach the emg band (%.3f)\n", a44.emg);
    fails++;
  }
  Row b60 = sweep(60.0f, 60.0f);
  if (!(b60.beta < 0.25f * a17.beta)) {
    printf("FAIL: 60 Hz passed the 60 Hz notch\n"); fails++;
  }

  printf("\n%s (%d failure%s)\n", fails ? "FAILED" : "ALL FILTER CHECKS PASSED",
         fails, fails == 1 ? "" : "s");
  return fails ? 1 : 0;
}
