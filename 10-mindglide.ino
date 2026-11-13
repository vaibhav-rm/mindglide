// ============================================================================
//  MINDGLIDE - BCI game firmware
//  BioAmp EXG Pill + Arduino UNO R3 (ATmega328P)
// ============================================================================
//
//  WHAT THIS DOES
//  --------------
//  Samples one EEG channel at 256 Hz, extracts five band envelopes, and streams
//  them over USB serial at 25 Hz. The browser game (game/index.html) reads that
//  stream with the Web Serial API and turns it into a vertical control signal.
//
//  DELIBERATE DESIGN CHOICES
//  -------------------------
//  1. NO FFT. The ATmega328P has 2 KB of RAM and no FPU. A 256-point float FFT
//     alone needs more RAM than the chip has. Band-pass biquads plus envelope
//     followers give the same band information in a few dozen bytes.
//
//  2. NO FILTERING INSIDE THE TIMER ISR.
//     This is the single most important change over the older examples
//     (08-bci-gaming, 09-bci-mindgame). Both of those call analogRead() *and*
//     run eleven float biquads inside a TIMER1 ISR that fires every 62.5 us
//     (512 Hz). On a 16 MHz AVR one float biquad costs roughly 50 us, so that
//     ISR needs ~600 us to do 62.5 us of work. It never finishes before the
//     next compare match, so it re-enters immediately and the main loop is
//     starved - the serial port goes silent and the filter coefficients no
//     longer match the real sample rate.
//     Here the ISR only reads the ADC and pushes a 16-bit sample into a small
//     ring buffer (~15 us of work), and all filtering happens in loop().
//
//  3. 256 Hz, not 512 Hz. 256 Hz still covers every band up to 45 Hz with a
//     comfortable margin, and it halves the CPU cost so there is plenty of
//     headroom left for the serial port.
//
//  4. THE FIRMWARE STAYS "DUMB". It publishes raw band envelopes and lets the
//     browser do the per-person normalisation. Fixed thresholds set at compile
//     time are why the old examples felt uncontrollable: one number cannot fit
//     every head, every electrode contact patch and every day.
//
//  WIRING
//  ------
//      BioAmp EXG Pill VCC -> Arduino 5V
//      BioAmp EXG Pill GND -> Arduino GND
//      BioAmp EXG Pill OUT -> Arduino A0
//
//  ELECTRODES (forehead midline + earlobes)
//      IN+  (red)    -> centre of the forehead, on the midline
//      IN-  (black)  -> bony area behind one earlobe
//      REF  (yellow) -> bony area behind the other earlobe
//      REF is the body reference, NOT Arduino GND. Never connect REF to GND.
//
//  SERIAL OUTPUT (115200 baud, 25 lines per second)
//      V,beta,alpha,theta,emg,artefact,mains,contact
//      Lines starting with '#' are comments and are ignored by the game.
//
//  This program is free software: you can redistribute it and/or modify it
//  under the terms of the MIT License.
// ============================================================================

#include <Arduino.h>
#include "dsp.h"

// ======================= USER CONFIGURATION ================================

#define INPUT_PIN     A0
#define LED_PIN       LED_BUILTIN
#define SERIAL_BAUD   115200

// 50 for Europe/India/Asia/Australia, 60 for the US/Canada/parts of Japan.
#define MAINS_HZ      50

// Keep 256: the timer maths and the filter design both use this value.
#define SAMPLE_RATE   256
#define OUTPUT_HZ     25

// ======================= SAMPLING BUFFER ===================================

#define RAW_BUF_SIZE  64                       // must be a power of two
#define RAW_BUF_MASK  (RAW_BUF_SIZE - 1)

volatile uint16_t rawBuf[RAW_BUF_SIZE];
volatile uint8_t  rawHead = 0;
volatile uint8_t  rawTail = 0;                 // only written by loop()
volatile uint16_t dropped = 0;

EEGFrontEnd frontEnd;

// Timer1, CTC mode, prescaler 8 -> 2 MHz tick.
// 2 000 000 / 256 - 1 = 7811, i.e. exactly 256 Hz.
ISR(TIMER1_COMPA_vect) {
  uint16_t v = (uint16_t)analogRead(INPUT_PIN);
  uint8_t next = (uint8_t)((rawHead + 1) & RAW_BUF_MASK);
  if (next != rawTail) {
    rawBuf[rawHead] = v;
    rawHead = next;
  } else {
    dropped++;                                 // main loop fell behind
  }
}

static void startTimer() {
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = _BV(WGM12) | _BV(CS11);             // CTC, clk/8
  TCNT1  = 0;
  OCR1A  = (uint16_t)((F_CPU / 8UL) / SAMPLE_RATE - 1UL);
  TIMSK1 = _BV(OCIE1A);
  interrupts();
}

// ======================= SETUP / LOOP ======================================

static unsigned long lastPublish = 0;
static unsigned long lastBeat = 0;
static bool beat = false;

void setup() {
  pinMode(INPUT_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  Serial.begin(SERIAL_BAUD);
  delay(150);

  frontEnd.init((float)SAMPLE_RATE, (float)MAINS_HZ);
  startTimer();

  Serial.println(F("# MINDGLIDE v2 / BioAmp EXG Pill / Arduino UNO R3"));
  Serial.print(F("# fs="));  Serial.print(SAMPLE_RATE);
  Serial.print(F("Hz mains=")); Serial.print(MAINS_HZ);
  Serial.println(F("Hz sampling=256Hz filtering=loop"));
  Serial.println(F("# V,beta,alpha,theta,emg,artefact,mains,contact"));

  lastPublish = millis();
  lastBeat = millis();
}

void loop() {
  // 1) Drain the sample ring buffer. All DSP happens here, not in the ISR.
  while (rawTail != rawHead) {
    uint16_t v = rawBuf[rawTail];
    rawTail = (uint8_t)((rawTail + 1) & RAW_BUF_MASK);
    frontEnd.push(v);
  }

  unsigned long now = millis();

  // Warn once if the ring buffer ever overflowed: that would mean this loop
  // is doing more work than 256 samples per second allows.
  static bool dropWarned = false;
  if (!dropWarned && dropped > 50) {
    dropWarned = true;
    Serial.println(F("# warn: sample buffer overflow - loop too slow"));
  }

  // 2) 1 Hz heartbeat so you can see the sketch is alive.
  if (now - lastBeat >= 500) {
    lastBeat = now;
    beat = !beat;
    digitalWrite(LED_PIN, beat ? HIGH : LOW);
  }

  // 3) Publish at 25 Hz. Values are envelopes in arbitrary ADC units; the
  //    game normalises them per band, so no calibration is uploaded here.
  if (now - lastPublish >= (1000UL / OUTPUT_HZ)) {
    lastPublish = now;

    Serial.print(F("V,"));
    Serial.print(frontEnd.envBeta, 3);   Serial.print(',');
    Serial.print(frontEnd.envAlpha, 3);  Serial.print(',');
    Serial.print(frontEnd.envTheta, 3);  Serial.print(',');
    Serial.print(frontEnd.envEmg, 3);    Serial.print(',');
    Serial.print(frontEnd.envArt, 3);    Serial.print(',');
    Serial.print(frontEnd.mains * 100.0f, 1); Serial.print(',');
    Serial.println(frontEnd.contact, 1);
  }
}
