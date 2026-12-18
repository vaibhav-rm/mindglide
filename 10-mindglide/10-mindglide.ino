/*
  NEUROEXPLORER — standalone device firmware
  Arduino Uno R3 + BioAmp EXG Pill + SH1106 128x64 OLED
  Buttons: UP=D4, DOWN=D5, OK=D6 (buttons connect pin to GND)
  BioAmp OUT=A0
  OLED SDA=A4, SCL=A5
  USB telemetry: 115200 baud

  Required libraries:
    - U8g2 by oliver (Library Manager)
  Required local file:
    - dsp.h in the same sketch folder

  IMPORTANT:
    - This sketch uses Timer1 for 256 Hz sampling.
    - Do not add AltSoftSerial to this version; AltSoftSerial also needs Timer1.
    - The browser workbench hosts MindGlide, Beta Trainer and the robot-hand
      demo. The OLED menu focuses on on-device monitoring, sensor checks,
      direct hand control and connection information.
*/

#include <Arduino.h>
#include <Wire.h>
#include <U8x8lib.h>
#include <avr/pgmspace.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "dsp.h"

// --------------------------- Hardware --------------------------------------
#define EEG_PIN       A0
#define BUTTON_UP     4
#define BUTTON_DOWN   5
#define BUTTON_OK     6
#define BLE_RX_PIN    8
#define BLE_TX_PIN    9

#define SAMPLE_RATE   256
#define MAINS_HZ      50
#define SERIAL_BAUD   115200
#define TELEMETRY_HZ  25
#define BLE_BAUD      38400
#define BLE_BIT_US    (1000000UL / BLE_BAUD)
#define BLE_TELEMETRY_HZ 15
#define BLE_RAW_HZ    64
#define BLE_RAW_DECIMATION (SAMPLE_RATE / BLE_RAW_HZ)

U8X8_SH1106_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);
EEGFrontEnd frontEnd;

// --------------------------- Pages -----------------------------------------
// Use byte constants rather than a custom enum in function signatures.
// This avoids Arduino IDE auto-prototype ordering problems.
#define PAGE_MENU       0
#define PAGE_EEG        1
#define PAGE_SENSOR     2
#define PAGE_HAND       3
#define PAGE_WIRELESS   4
#define PAGE_ABOUT      5

byte currentPage = PAGE_MENU;
byte menuIndex = 0;
const byte MENU_ITEMS = 5;

// --------------------------- Timer sampling -------------------------------
volatile uint16_t rawSamples[64];
volatile byte rawHead = 0;
volatile byte rawTail = 0;
volatile uint16_t droppedSamples = 0;
volatile uint16_t latestRawSample = 0;

// --------------------------- Hand control state ----------------------------
// Direct mode: the D8/D9 module is paired to the robot hand's HC-05. The
// firmware sends only O/F commands (no telemetry) while this page is active.
const unsigned long HAND_BASELINE_MS = 5000UL;
float handBaseMean = 0.0f;
float handBaseSd = 0.15f;
float handBaseSum = 0.0f;
float handBaseSumSq = 0.0f;
unsigned long handBaseCount = 0;
unsigned long handPhaseStart = 0;
bool handBaselineReady = false;
bool handFist = false;

ISR(TIMER1_COMPA_vect) {
  uint16_t sample = analogRead(EEG_PIN);
  byte nextHead = (byte)((rawHead + 1) & 63);
  if (nextHead != rawTail) {
    rawSamples[rawHead] = sample;
    rawHead = nextHead;
  } else {
    droppedSamples++;
  }
}

void startSampler() {
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1 = 0;
  OCR1A = (uint16_t)((F_CPU / 8UL / SAMPLE_RATE) - 1UL);
  TCCR1B |= (1 << WGM12);
  TCCR1B |= (1 << CS11);       // prescaler 8
  TIMSK1 |= (1 << OCIE1A);
  interrupts();
}

// --------------------------- Button debounce ------------------------------
bool buttonPressed(byte pin) {
  // State indexed by the three button pins: D4, D5, D6.
  byte index = (pin == BUTTON_UP) ? 0 : ((pin == BUTTON_DOWN) ? 1 : 2);
  static byte stableState[3] = {HIGH, HIGH, HIGH};
  static byte lastReading[3] = {HIGH, HIGH, HIGH};
  static unsigned long lastChange[3] = {0, 0, 0};

  byte reading = digitalRead(pin);
  unsigned long now = millis();

  if (reading != lastReading[index]) {
    lastReading[index] = reading;
    lastChange[index] = now;
  }

  if ((now - lastChange[index]) > 28 && reading != stableState[index]) {
    stableState[index] = reading;
    if (stableState[index] == LOW) return true;
  }
  return false;
}

// --------------------------- Serial telemetry -----------------------------
unsigned long lastTelemetry = 0;
unsigned long lastBleTelemetry = 0;

void bleBegin() {
  pinMode(BLE_TX_PIN, OUTPUT);
  digitalWrite(BLE_TX_PIN, HIGH);
  pinMode(BLE_RX_PIN, INPUT);
}

void bleWriteByte(uint8_t b) {
  uint8_t oldSREG = SREG;
  cli();
  PORTB &= ~_BV(PB1);
  delayMicroseconds(BLE_BIT_US);
  for (uint8_t i = 0; i < 8; i++) {
    if (b & (1 << i)) PORTB |= _BV(PB1);
    else PORTB &= ~_BV(PB1);
    delayMicroseconds(BLE_BIT_US);
  }
  PORTB |= _BV(PB1);
  delayMicroseconds(BLE_BIT_US);
  SREG = oldSREG;
}

void bleWrite(const char *s) {
  while (*s) bleWriteByte((uint8_t)*s++);
}

void bleWrite_P(PGM_P s) {
  char c;
  while ((c = (char)pgm_read_byte(s++))) bleWriteByte((uint8_t)c);
}

void blePrintln(const char *s) {
  bleWrite(s);
  bleWriteByte('\r');
  bleWriteByte('\n');
}

void blePrintln_P(PGM_P s) {
  bleWrite_P(s);
  bleWriteByte('\r');
  bleWriteByte('\n');
}

void bleSendRaw(uint16_t sample) {
  char line[8];
  uint8_t n = 0;
  char digits[5];
  uint8_t d = 0;
  line[n++] = 'R';
  line[n++] = ',';
  do {
    digits[d++] = (char)('0' + (sample % 10));
    sample /= 10;
  } while (sample);
  while (d) line[n++] = digits[--d];
  line[n] = '\0';
  blePrintln(line);
}

// --------------------------- Forward declarations -------------------------
// Explicit prototypes keep the sketch independent of Arduino's auto-prototype
// generation quirks.
void drawMenu();
void drawMenuStatus();
void drawMenuIcon(byte index, byte row, bool selected);
void drawAbout();
void drawEEG();
void drawSensorCheck();
void updateSensorCheck();
void updateHandControl();
void startHandControl();
void drawWirelessInfo();
void enterPage(byte nextPage);
void updateMenu();
void updateEEG();
void processSamples();
void sendTelemetry();
void sendBleTelemetry();

// --------------------------- OLED helpers ----------------------------------
// All constant UI text lives in flash. U8x8::drawString() only accepts a RAM
// pointer, so one 16-column row is copied into a small stack buffer at a time.
// This keeps the menu/about/prompt text out of the scarce 2 KB SRAM.
void writeRow_P(byte row, PGM_P value) {
  char buf[17];
  memset(buf, ' ', 16);
  buf[16] = '\0';
  size_t n = strlen_P(value);
  if (n > 16) n = 16;
  memcpy_P(buf, value, n);
  oled.drawString(0, row, buf);
}

// Call sites keep the old, readable spelling; the literal is moved to flash.
#define writeRow(row, text) writeRow_P((row), PSTR(text))

// Format strings also belong in flash (snprintf_P) instead of .data.
#define snprintf_PF(buf, len, fmt, ...) \
  snprintf_P((buf), (len), PSTR(fmt), ##__VA_ARGS__)

void clearRow(byte row) {
  writeRow(row, "                ");
}

// avr-libc's default printf has no floating-point support, so "%f" emits
// nothing useful on the Uno. Format two decimals with integer printf instead.
uint8_t formatFixedN(char *out, uint8_t cap, float v, uint8_t decimals) {
  bool neg = (v < 0.0f);
  if (v != v) { v = 0.0f; neg = false; }        // NaN guard
  if (neg) v = -v;
  if (v > 9999.0f) v = 9999.0f;
  uint32_t scale = (decimals >= 4) ? 10000UL : 100UL;
  uint32_t scaled = (uint32_t)(v * (float)scale + 0.5f);
  uint32_t ip = scaled / scale;
  unsigned int fp = (unsigned int)(scaled % scale);
  if (decimals >= 4) {
    snprintf_P(out, cap, neg ? PSTR("-%lu.%04u") : PSTR("%lu.%04u"),
               (unsigned long)ip, fp);
  } else {
    snprintf_P(out, cap, neg ? PSTR("-%lu.%02u") : PSTR("%lu.%02u"),
               (unsigned long)ip, fp);
  }
  return (uint8_t)strlen(out);
}

void formatFixed2(char *out, uint8_t cap, float v) {
  formatFixedN(out, cap, v, 2);
}

// --------------------------- Menu ------------------------------------------
static const char MENU_ITEM_0[] PROGMEM = "EEG Monitor";
static const char MENU_ITEM_1[] PROGMEM = "Sensor Check";
static const char MENU_ITEM_2[] PROGMEM = "Hand Control";
static const char MENU_ITEM_3[] PROGMEM = "Wireless Info";
static const char MENU_ITEM_4[] PROGMEM = "About Device";
static PGM_P const MENU_ITEMS_P[MENU_ITEMS] PROGMEM = {
  MENU_ITEM_0, MENU_ITEM_1, MENU_ITEM_2, MENU_ITEM_3, MENU_ITEM_4
};

// 8x8 menu icons (column-major tiles, bit 0 = top row). They live in flash;
// drawMenuIcon() copies one 8-byte tile into a stack buffer for U8x8.
static const uint8_t ICON_EEG[8] PROGMEM = {
  0x08, 0x04, 0x06, 0x02, 0x02, 0x06, 0x04, 0x08
};
static const uint8_t ICON_SENSOR[8] PROGMEM = {
  0x3C, 0x42, 0x99, 0xA5, 0xA5, 0x99, 0x42, 0x3C
};
static const uint8_t ICON_HAND[8] PROGMEM = {
  0x00, 0x1C, 0x7E, 0x7F, 0x7F, 0x7E, 0x1C, 0x00
};
static const uint8_t ICON_WIRELESS[8] PROGMEM = {
  0x10, 0x08, 0x44, 0x62, 0x62, 0x44, 0x08, 0x10
};
static const uint8_t ICON_INFO[8] PROGMEM = {
  0x3C, 0x42, 0x41, 0x3D, 0x3D, 0x41, 0x42, 0x3C
};

// Draw one icon tile. On a selected (inverted) row the tile is complemented so
// the icon reads as dark pixels on the lit selection bar.
void drawMenuIcon(byte index, byte row, bool selected) {
  const uint8_t *icon = ICON_EEG;
  if (index == 1) icon = ICON_SENSOR;
  else if (index == 2) icon = ICON_HAND;
  else if (index == 3) icon = ICON_WIRELESS;
  else if (index == 4) icon = ICON_INFO;

  uint8_t tile[8];
  for (byte i = 0; i < 8; i++) {
    uint8_t v = pgm_read_byte(icon + i);
    tile[i] = selected ? (uint8_t)~v : v;
  }
  oled.drawTile(0, row, 1, tile);
}

// Row 1: live electrode/contact status. Updated periodically while the menu is
// shown so the user can fix contact before starting a session.
static const char TXT_SIG[] PROGMEM        = "SIG ";
static const char TXT_NOISY[] PROGMEM      = "NOISY";
static const char TXT_CLEAN[] PROGMEM      = "CLEAN";
static const char TXT_NO_CONTACT[] PROGMEM = "SIG NO CONTACT";

void drawMenuStatus() {
  char line[17];
  memset(line, ' ', 16);
  line[16] = '\0';

  if (frontEnd.contact < 35.0f) {
    memcpy_P(line, TXT_NO_CONTACT, 14);
  } else {
    PGM_P tag = (frontEnd.contact < 62.0f || frontEnd.mains > 0.5f)
                  ? TXT_NOISY : TXT_CLEAN;
    memcpy_P(line, TXT_SIG, 4);
    memcpy_P(line + 4, tag, strlen_P(tag));

    char pct[6];
    snprintf_PF(pct, sizeof(pct), "%3u%%",
                (unsigned int)(frontEnd.contact + 0.5f));
    memcpy(line + 11, pct, 5);
  }
  oled.drawString(0, 1, line);
}

void drawMenu() {
  oled.clear();

  oled.setInverseFont(1);
  writeRow(0, " NEUROEXPLORER  ");
  oled.setInverseFont(0);

  drawMenuStatus();

  for (byte i = 0; i < MENU_ITEMS; i++) {
    byte row = 2 + i;
    bool selected = (i == menuIndex);

    if (selected) {
      oled.setInverseFont(1);
      writeRow(row, "                ");
      oled.setInverseFont(0);
    } else {
      clearRow(row);
    }

    drawMenuIcon(i, row, selected);

    char line[15];
    memset(line, ' ', 14);
    line[14] = '\0';
    PGM_P item = (PGM_P)pgm_read_word(&MENU_ITEMS_P[i]);
    size_t n = strlen_P(item);
    if (n > 14) n = 14;
    memcpy_P(line, item, n);

    if (selected) oled.setInverseFont(1);
    oled.drawString(2, row, line);
    if (selected) oled.setInverseFont(0);
  }

  oled.setInverseFont(1);
  writeRow(7, "UP/DN  OK:SELECT");
  oled.setInverseFont(0);
}

void updateMenu() {
  if (buttonPressed(BUTTON_UP)) {
    menuIndex = (menuIndex == 0) ? MENU_ITEMS - 1 : menuIndex - 1;
    drawMenu();
  }

  if (buttonPressed(BUTTON_DOWN)) {
    menuIndex = (menuIndex + 1) % MENU_ITEMS;
    drawMenu();
  }

  if (buttonPressed(BUTTON_OK)) {
    if (menuIndex == 0) {
      enterPage(PAGE_EEG);
    } else if (menuIndex == 1) {
      enterPage(PAGE_SENSOR);
    } else if (menuIndex == 2) {
      enterPage(PAGE_HAND);
    } else if (menuIndex == 3) {
      enterPage(PAGE_WIRELESS);
    } else {
      enterPage(PAGE_ABOUT);
    }
  }
}

// --------------------------- About -----------------------------------------
void drawAbout() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  ABOUT DEVICE  ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  writeRow(2, "NEUROEXPLORER");
  writeRow(3, "BioAmp EXG Pill");
  writeRow(4, "Arduino Uno R3");
  writeRow(5, "EEG EXPERIMENT");
  writeRow(6, "TEAM NERVEGEAR");
  writeRow(7, "OK: MENU");
}

// --------------------------- Sensor check ---------------------------------
void updateSensorCheck() {
  char line[17];
  char num[10];

  snprintf_PF(line, sizeof(line), "CONTACT : %3u%%",
              (unsigned int)(frontEnd.contact + 0.5f));
  oled.drawString(0, 2, line);

  formatFixed2(num, sizeof(num), frontEnd.mains * 100.0f);
  snprintf_PF(line, sizeof(line), "MAINS   :%6s%%", num);
  oled.drawString(0, 3, line);

  noInterrupts();
  uint16_t raw = latestRawSample;
  interrupts();
  snprintf_PF(line, sizeof(line), "RAW ADC : %4u", (unsigned int)raw);
  oled.drawString(0, 4, line);

  writeRow(5, "RATE    : 256 Hz");

  PGM_P tip = PSTR("CONTACT GOOD");
  if (frontEnd.contact < 35.0f) tip = PSTR("FIX ELECTRODES");
  else if (frontEnd.contact < 62.0f || frontEnd.mains > 0.5f) {
    tip = PSTR("NOISY - CHECK");
  }
  writeRow_P(6, tip);
}

void drawSensorCheck() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  SENSOR CHECK  ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  updateSensorCheck();
  writeRow(7, "OK: MENU");
}

// --------------------------- Hand control ---------------------------------
void handSend(char cmd) {
  char line[2] = {cmd, '\0'};
  blePrintln(line);
}

void finishHandBaseline() {
  if (handBaseCount < 10) {
    handBaseMean = logf(frontEnd.envBeta + 0.01f);
    handBaseSd = 0.15f;
  } else {
    handBaseMean = handBaseSum / (float)handBaseCount;
    float variance = (handBaseSumSq / (float)handBaseCount)
                   - (handBaseMean * handBaseMean);
    if (variance < 0.0025f) variance = 0.0025f;
    handBaseSd = sqrtf(variance);
  }
  handBaselineReady = true;
}

void startHandControl() {
  handBaseMean = 0.0f;
  handBaseSd = 0.15f;
  handBaseSum = 0.0f;
  handBaseSumSq = 0.0f;
  handBaseCount = 0;
  handPhaseStart = millis();
  handBaselineReady = false;
  handFist = false;

  handSend('O');

  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  HAND CONTROL  ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  updateHandControl();
  writeRow(7, "OK: MENU");
}

void updateHandControl() {
  char line[17];
  char num[10];

  if (!handBaselineReady) {
    unsigned long elapsed = millis() - handPhaseStart;
    if (elapsed >= HAND_BASELINE_MS) {
      finishHandBaseline();
    } else {
      unsigned int left = (unsigned int)((HAND_BASELINE_MS - elapsed + 999UL) / 1000UL);
      writeRow(2, "BASELINE / RELAX");
      writeRow(3, "Keep still");
      writeRow(4, "Relax face and jaw");
      snprintf_PF(line, sizeof(line), "START IN: %2us", left);
      oled.drawString(0, 5, line);
      writeRow(6, "UP:OPEN DN:FIST");
      return;
    }
  }

  float logBeta = logf(frontEnd.envBeta + 0.01f);
  float denom = (handBaseSd < 0.05f) ? 0.05f : handBaseSd;
  float z = (logBeta - handBaseMean) / denom;
  if (z < -2.0f) z = -2.0f;
  if (z > 4.0f) z = 4.0f;

  if (!handFist && z >= 1.0f) {
    handFist = true;
    handSend('F');
  } else if (handFist && z <= 0.6f) {
    handFist = false;
    handSend('O');
  }

  formatFixed2(num, sizeof(num), z);
  snprintf_PF(line, sizeof(line), "BETA Z: %6s", num);
  oled.drawString(0, 2, line);
  if (handFist) writeRow(3, "STATE : FIST");
  else writeRow(3, "STATE : OPEN");
  writeRow(4, "TRIGGER: 1.00");
  writeRow(5, "RELEASE: 0.60");
  writeRow(6, "UP:OPEN DN:FIST");
}

// --------------------------- Wireless info ----------------------------------
void drawWirelessInfo() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, " WIRELESS INFO  ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  writeRow(2, "NeuroExplorer");
  writeRow(3, "BT 38400 baud");
  writeRow(4, "USB 115200 baud");
  writeRow(5, "HC-05 9600 baud");
  writeRow(6, "Pair and bridge");
  writeRow(7, "OK: MENU");
}

// --------------------------- EEG monitor -----------------------------------
void drawEEG() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "   EEG MONITOR  ");
  oled.setInverseFont(0);
  writeRow(7, "OK: MENU");
}

void updateEEG() {
  char line[17];
  char num[10];

  formatFixed2(num, sizeof(num), frontEnd.envBeta);
  snprintf_PF(line, sizeof(line), "BETA : %6s", num);
  oled.drawString(0, 1, line);
  formatFixed2(num, sizeof(num), frontEnd.envAlpha);
  snprintf_PF(line, sizeof(line), "ALPHA: %6s", num);
  oled.drawString(0, 2, line);
  formatFixed2(num, sizeof(num), frontEnd.envTheta);
  snprintf_PF(line, sizeof(line), "THETA: %6s", num);
  oled.drawString(0, 3, line);
  formatFixed2(num, sizeof(num), frontEnd.envEmg);
  snprintf_PF(line, sizeof(line), "EMG  : %6s", num);
  oled.drawString(0, 4, line);
  formatFixed2(num, sizeof(num), frontEnd.envArt);
  snprintf_PF(line, sizeof(line), "ART  : %6s", num);
  oled.drawString(0, 5, line);
  snprintf_PF(line, sizeof(line), "CONTACT:%3d%%",
              (int)frontEnd.contact);
  oled.drawString(0, 6, line);
}

// --------------------------- Page navigation ------------------------------
void enterPage(byte nextPage) {
  currentPage = nextPage;

  if (nextPage == PAGE_MENU) drawMenu();
  else if (nextPage == PAGE_EEG) drawEEG();
  else if (nextPage == PAGE_SENSOR) drawSensorCheck();
  else if (nextPage == PAGE_HAND) startHandControl();
  else if (nextPage == PAGE_WIRELESS) drawWirelessInfo();
  else if (nextPage == PAGE_ABOUT) drawAbout();
}

// --------------------------- Signal processing -----------------------------
void processSamples() {
  while (true) {
    uint16_t sample;
    bool available = false;

    noInterrupts();
    if (rawTail != rawHead) {
      sample = rawSamples[rawTail];
      rawTail = (byte)((rawTail + 1) & 63);
      available = true;
    }
    interrupts();

    if (!available) break;

    latestRawSample = sample;
    frontEnd.push(sample);

    if (currentPage == PAGE_HAND && !handBaselineReady) {
      float logBeta = logf(frontEnd.envBeta + 0.01f);
      handBaseSum += logBeta;
      handBaseSumSq += logBeta * logBeta;
      handBaseCount++;
    }

    // Desktop monitor: raw ADC waveform on USB at 128 Hz (every second
    // 256 Hz sample). Other parsers ignore unknown line types, so the existing
    // V-telemetry contract and web UI are unaffected.
    static byte rawDecimator = 0;
    if ((rawDecimator++ & 1) == 0) {
      Serial.print(F("R,"));
      Serial.println(sample);
    }

    static byte bleRawDivider = 0;
    if (currentPage != PAGE_HAND &&
        ++bleRawDivider >= BLE_RAW_DECIMATION) {
      bleRawDivider = 0;
      bleSendRaw(sample);
    }

  }
}

void sendTelemetry() {
  unsigned long now = millis();
  if (now - lastTelemetry < (1000UL / TELEMETRY_HZ)) return;
  lastTelemetry = now;

  // Format retained for the MindGlide browser/Web Serial visualiser:
  // V,beta,alpha,theta,emg,artefact,mains,contact
  Serial.print("V,");
  Serial.print(frontEnd.envBeta, 4); Serial.print(',');
  Serial.print(frontEnd.envAlpha, 4); Serial.print(',');
  Serial.print(frontEnd.envTheta, 4); Serial.print(',');
  Serial.print(frontEnd.envEmg, 4); Serial.print(',');
  Serial.print(frontEnd.envArt, 4); Serial.print(',');
  // Browser contract: mains is a percentage (0..100), then divided by 100.
  Serial.print(frontEnd.mains * 100.0f, 2); Serial.print(',');
  Serial.println(frontEnd.contact, 1);
}

void sendBleTelemetry() {
  if (currentPage == PAGE_HAND) return;
  unsigned long now = millis();
  if (now - lastBleTelemetry < (1000UL / BLE_TELEMETRY_HZ)) return;
  lastBleTelemetry = now;

  char line[56];
  uint8_t n = 0;
  line[n++] = 'V';
  line[n++] = ',';
  n += formatFixedN(&line[n], (uint8_t)(sizeof(line) - n), frontEnd.envBeta, 2);
  line[n++] = ',';
  n += formatFixedN(&line[n], (uint8_t)(sizeof(line) - n), frontEnd.envAlpha, 2);
  line[n++] = ',';
  n += formatFixedN(&line[n], (uint8_t)(sizeof(line) - n), frontEnd.envTheta, 2);
  line[n++] = ',';
  n += formatFixedN(&line[n], (uint8_t)(sizeof(line) - n), frontEnd.envEmg, 2);
  line[n++] = ',';
  n += formatFixedN(&line[n], (uint8_t)(sizeof(line) - n), frontEnd.envArt, 2);
  line[n++] = ',';
  n += (uint8_t)snprintf_P(&line[n], (uint8_t)(sizeof(line) - n), PSTR("%u"),
                           (unsigned int)(frontEnd.mains * 100.0f + 0.5f));
  line[n++] = ',';
  n += (uint8_t)snprintf_P(&line[n], (uint8_t)(sizeof(line) - n), PSTR("%u"),
                           (unsigned int)(frontEnd.contact + 0.5f));
  line[n] = '\0';

  blePrintln(line);
}

// --------------------------- Arduino setup/loop ----------------------------
void setup() {
  pinMode(BUTTON_UP, INPUT_PULLUP);
  pinMode(BUTTON_DOWN, INPUT_PULLUP);
  pinMode(BUTTON_OK, INPUT_PULLUP);

  Serial.begin(SERIAL_BAUD);
  bleBegin();

  oled.begin();
  oled.setI2CAddress(0x3C * 2);
  oled.setFont(u8x8_font_chroma48medium8_r);
  oled.clear();

  frontEnd.init((float)SAMPLE_RATE, (float)MAINS_HZ);

  drawMenu();
  startSampler();

  Serial.println("# NEUROEXPLORER");
  Serial.println("# 256 Hz sampling; telemetry at 25 Hz");
  Serial.println("# V,beta,alpha,theta,emg,artefact,mains,contact");
  Serial.println(F("# R,<adc> raw waveform at 128 Hz"));
  blePrintln_P(PSTR("# NEUROEXPLORER BT 38400"));
}

void loop() {
  processSamples();
  sendTelemetry();
  sendBleTelemetry();

  if (currentPage == PAGE_MENU) {
    updateMenu();
    static unsigned long lastMenuStatus = 0;
    if (millis() - lastMenuStatus >= 400) {
      lastMenuStatus = millis();
      drawMenuStatus();
    }
  } else if (currentPage == PAGE_EEG) {
    static unsigned long lastEegDraw = 0;
    if (millis() - lastEegDraw >= 250) {
      lastEegDraw = millis();
      updateEEG();
    }
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  } else if (currentPage == PAGE_SENSOR) {
    static unsigned long lastSensorDraw = 0;
    if (millis() - lastSensorDraw >= 250) {
      lastSensorDraw = millis();
      updateSensorCheck();
    }
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  } else if (currentPage == PAGE_HAND) {
    static unsigned long lastHandTick = 0;
    if (millis() - lastHandTick >= 100) {
      lastHandTick = millis();
      updateHandControl();
    }
    if (buttonPressed(BUTTON_UP)) {
      handSend('O');
      handFist = false;
    }
    if (buttonPressed(BUTTON_DOWN)) {
      handSend('F');
      handFist = true;
    }
    if (buttonPressed(BUTTON_OK)) {
      handSend('O');
      enterPage(PAGE_MENU);
    }
  } else if (currentPage == PAGE_ABOUT ||
             currentPage == PAGE_WIRELESS) {
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  }
}
