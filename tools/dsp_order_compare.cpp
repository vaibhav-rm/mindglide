// Quantitative comparison of the production 4th-order band-pass design
// (two cascaded biquads, as used by dsp.h) against the reduced-memory
// alternative (one biquad per band).
//
// The reduced design is modelled here with the same centre frequency and Q
// that bqBand() would choose, so the only difference under test is filter
// order. This does not replace an on-hardware measurement; it documents the
// frequency-response compromise before anyone changes dsp.h.
//
//   g++ -O2 -std=c++11 -I10-mindglide -o dsp_order_compare tools/dsp_order_compare.cpp
//   ./dsp_order_compare

#include <cmath>
#include <complex>
#include <cstdio>
#include "dsp.h"

static const double FS = 256.0;

static double sectionMag(const Biquad &q, double f) {
  // z^-1 = exp(-j*2*pi*f/fs)
  std::complex<double> zi = std::polar(1.0, -2.0 * M_PI * f / FS);
  std::complex<double> num = (double)q.b0 + (double)q.b1 * zi + (double)q.b2 * zi * zi;
  std::complex<double> den = 1.0 + (double)q.a1 * zi + (double)q.a2 * zi * zi;
  return std::abs(num / den);
}

static double cascadeMag(const Biquad &a, const Biquad &b, double f) {
  return sectionMag(a, f) * sectionMag(b, f);
}

struct Edge {
  double peakF, peakM, lo, hi, bw;
};

static Edge measure(const Biquad &a, const Biquad &b, bool single) {
  Edge e;
  e.peakM = 0.0;
  e.peakF = 0.0;
  const double step = 0.01;
  for (double f = 0.2; f < FS * 0.5; f += step) {
    double m = single ? sectionMag(a, f) : cascadeMag(a, b, f);
    if (m > e.peakM) { e.peakM = m; e.peakF = f; }
  }
  double cut = e.peakM / std::sqrt(2.0);
  e.lo = e.peakF;
  while (e.lo > 0.2) {
    double m = single ? sectionMag(a, e.lo - step) : cascadeMag(a, b, e.lo - step);
    if (m < cut) break;
    e.lo -= step;
  }
  e.hi = e.peakF;
  while (e.hi < FS * 0.5 - step) {
    double m = single ? sectionMag(a, e.hi + step) : cascadeMag(a, b, e.hi + step);
    if (m < cut) break;
    e.hi += step;
  }
  e.bw = e.hi - e.lo;
  return e;
}

static double db(double ratio) { return 20.0 * std::log10(ratio); }

struct Band { const char *name; float f1, f2; };

int main() {
  const Band bands[] = {
    {"theta  4-8",   4.0f,  8.0f},
    {"alpha  8-12",  8.0f, 12.0f},
    {"beta  13-25", 13.0f, 25.0f},
    {"emg   26-45", 26.0f, 45.0f},
    {"art    1-5",   1.0f,  5.0f},
  };
  const int n = (int)(sizeof(bands) / sizeof(bands[0]));

  printf("Band-pass response: 4th order (two sections) vs 2nd order (one)\n");
  printf("fs=%.0f Hz, RBJ constant-skirt band-pass, Q scaled by 0.65\n\n", FS);
  printf("%-12s %-22s %-22s %s\n", "band",
         "4th-order -3dB (Hz)", "2nd-order -3dB (Hz)", "BW ratio");
  printf("%-12s %-22s %-22s %s\n", "", "", "", "2nd/4th");
  printf("---------------------------------------------------------------\n");

  for (int i = 0; i < n; i++) {
    Biquad s1, s2, one;
    bqBand(s1, s2, bands[i].f1, bands[i].f2, (float)FS);
    float f0 = sqrtf(bands[i].f1 * bands[i].f2);
    float bw = bands[i].f2 - bands[i].f1;
    if (bw < 0.5f) bw = 0.5f;
    float q = 0.65f * f0 / bw;
    bqBandpass(one, f0, q, (float)FS);

    Edge e4 = measure(s1, s2, false);
    Edge e2 = measure(one, one, true);
    printf("%-12s %6.2f .. %6.2f      %6.2f .. %6.2f      %5.2fx\n",
           bands[i].name, e4.lo, e4.hi, e2.lo, e2.hi, e2.bw / e4.bw);
  }

  printf("\nStop-band rejection (gain relative to each filter's own peak):\n");
  printf("%-12s %-12s %-12s %-12s %-12s\n", "band",
         "edge f1", "edge f2", "2*f2", "3*f2");
  printf("---------------------------------------------------------------\n");
  for (int i = 0; i < n; i++) {
    Biquad s1, s2, one;
    bqBand(s1, s2, bands[i].f1, bands[i].f2, (float)FS);
    float f0 = sqrtf(bands[i].f1 * bands[i].f2);
    float bw = bands[i].f2 - bands[i].f1;
    if (bw < 0.5f) bw = 0.5f;
    float q = 0.65f * f0 / bw;
    bqBandpass(one, f0, q, (float)FS);

    Edge e4 = measure(s1, s2, false);
    Edge e2 = measure(one, one, true);
    double a4_f1 = db(cascadeMag(s1, s2, bands[i].f1) / e4.peakM);
    double a2_f1 = db(sectionMag(one, bands[i].f1) / e2.peakM);
    double a4_f2 = db(cascadeMag(s1, s2, bands[i].f2) / e4.peakM);
    double a2_f2 = db(sectionMag(one, bands[i].f2) / e2.peakM);
    double f2x2 = std::fmin(2.0 * bands[i].f2, FS * 0.5 - 0.01);
    double f2x3 = std::fmin(3.0 * bands[i].f2, FS * 0.5 - 0.01);
    double a4_2f2 = db(cascadeMag(s1, s2, f2x2) / e4.peakM);
    double a2_2f2 = db(sectionMag(one, f2x2) / e2.peakM);
    double a4_3f2 = db(cascadeMag(s1, s2, f2x3) / e4.peakM);
    double a2_3f2 = db(sectionMag(one, f2x3) / e2.peakM);

    printf("%-12s %5.1f/%-5.1f %5.1f/%-5.1f %5.1f/%-5.1f %5.1f/%-5.1f\n",
           bands[i].name, a4_f1, a2_f1, a4_f2, a2_f2,
           a4_2f2, a2_2f2, a4_3f2, a2_3f2);
  }
  printf("\n(4th-order / 2nd-order), dB relative to peak. 2*f2 and 3*f2 are\n");
  printf("clamped to Nyquist for the top band.\n");
  return 0;
}
