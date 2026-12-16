/*
  NEUROEXPLORER / MINDGLIDE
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
    - The beta trainer is an experimental signal-feedback exercise, not a
      medical/diagnostic tool. Muscle tension, eye movement and electrode
      artefacts can affect the displayed beta-band envelope.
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
#define PAGE_GAME       1
#define PAGE_TRAINER    2
#define PAGE_EEG        3
#define PAGE_ABOUT      4
#define PAGE_GAME_OVER  5
#define PAGE_TRAIN_DONE 6
#define PAGE_CAL_NOTICE 7
#define PAGE_SIGNAL     8

byte currentPage = PAGE_MENU;
byte menuIndex = 0;
const byte MENU_ITEMS = 5;

// --------------------------- Timer sampling -------------------------------
volatile uint16_t rawSamples[64];
volatile byte rawHead = 0;
volatile byte rawTail = 0;
volatile uint16_t droppedSamples = 0;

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

// --------------------------- Signal metrics --------------------------------
// Only beta is used for control/display; alpha/theta remain available in the
// DSP front-end and telemetry, so their log values are not computed here.
float betaLog = 0.0f;
float betaZ = 0.0f;
float baselineMean = 0.0f;
float baselineSd = 0.0f;
float betaTarget = 0.0f;
bool baselineReady = false;

float baselineSum = 0.0f;
float baselineSumSq = 0.0f;
unsigned long baselineCount = 0;

// --------------------------- Trainer state ---------------------------------
#define TRAIN_BASELINE 0
#define TRAIN_PUSH     1
#define TRAIN_REST     2

byte trainerPhase = TRAIN_BASELINE;
byte trainerRound = 0;
const byte TRAIN_ROUNDS = 5;
unsigned long trainerPhaseStart = 0;
unsigned long trainerLastTick = 0;
unsigned long trainerDrawTick = 0;
unsigned long trainerPushQualifiedMs = 0;
byte trainerScores[TRAIN_ROUNDS] = {0, 0, 0, 0, 0};

// --------------------------- Game state ------------------------------------
char gameGrid[8][17];
byte shipRow = 4;
byte gameScore = 0;
unsigned long gameLastMove = 0;
unsigned long gameLastDraw = 0;
unsigned long gameLastControl = 0;
byte obstacleGap = 3;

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
void drawSignalInfo();
void drawGame();
void drawGameOver();
void drawTrainer();
void drawTrainerDone();
void drawCalibrationNotice();
void enterPage(byte nextPage);
void updateMenu();
void updateGame();
void updateTrainer();
void updateEEG();
void processSamples();
void updateSignalMetrics();
void sendTelemetry();
void sendBleTelemetry();
void startGame();
void startTrainer();
void finishBaseline();
void finishTrainerRound();
void gameOver();
void trainerTick();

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
static const char MENU_ITEM_0[] PROGMEM = "MindGlide Game";
static const char MENU_ITEM_1[] PROGMEM = "Beta Trainer";
static const char MENU_ITEM_2[] PROGMEM = "EEG Monitor";
static const char MENU_ITEM_3[] PROGMEM = "Signal Graph";
static const char MENU_ITEM_4[] PROGMEM = "About Device";
static PGM_P const MENU_ITEMS_P[MENU_ITEMS] PROGMEM = {
  MENU_ITEM_0, MENU_ITEM_1, MENU_ITEM_2, MENU_ITEM_3, MENU_ITEM_4
};

// 8x8 menu icons (column-major tiles, bit 0 = top row). They live in flash;
// drawMenuIcon() copies one 8-byte tile into a stack buffer for U8x8.
static const uint8_t ICON_GAME[8] PROGMEM  = {
  0x08, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x08, 0x00
};
static const uint8_t ICON_TRAIN[8] PROGMEM = {
  0x1C, 0x22, 0x41, 0x5D, 0x5D, 0x41, 0x22, 0x1C
};
static const uint8_t ICON_EEG[8] PROGMEM   = {
  0x08, 0x04, 0x06, 0x02, 0x02, 0x06, 0x04, 0x08
};
static const uint8_t ICON_GRAPH[8] PROGMEM = {
  0x80, 0xE0, 0x80, 0xF8, 0x80, 0xFE, 0x80, 0x80
};
static const uint8_t ICON_INFO[8] PROGMEM  = {
  0x3C, 0x42, 0x41, 0x3D, 0x3D, 0x41, 0x42, 0x3C
};

// Draw one icon tile. On a selected (inverted) row the tile is complemented so
// the icon reads as dark pixels on the lit selection bar.
void drawMenuIcon(byte index, byte row, bool selected) {
  const uint8_t *icon = ICON_GAME;
  if (index == 1) icon = ICON_TRAIN;
  else if (index == 2) icon = ICON_EEG;
  else if (index == 3) icon = ICON_GRAPH;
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
  writeRow(0, "  MINDGLIDE v2 ");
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
    if (menuIndex == 0 && !baselineReady) {
      enterPage(PAGE_CAL_NOTICE);
    } else if (menuIndex == 0) {
      enterPage(PAGE_GAME);
    } else if (menuIndex == 1) {
      enterPage(PAGE_TRAINER);
    } else if (menuIndex == 2) {
      enterPage(PAGE_EEG);
    } else if (menuIndex == 3) {
      enterPage(PAGE_SIGNAL);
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
  writeRow(2, "MINDGLIDE BCI");
  writeRow(3, "BioAmp EXG Pill");
  writeRow(4, "Arduino Uno R3");
  writeRow(5, "EEG EXPERIMENT");
  writeRow(6, "BY VAIBHAV RATHOD");
  writeRow(7, "OK: MENU");
}

// --------------------------- Signal graph hint ------------------------------
void drawSignalInfo() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  SIGNAL GRAPH  ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  writeRow(2, "Open signal/");
  writeRow(3, "index.html in");
  writeRow(4, "Chrome or Edge");
  writeRow(5, "Connect USB/BT");
  writeRow(6, "RAW+BANDS LIVE");
  writeRow(7, "OK: MENU");
}

// --------------------------- Calibration notice ---------------------------
void drawCalibrationNotice() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  TRAIN FIRST   ");
  oled.setInverseFont(0);
  writeRow(1, "----------------");
  writeRow(2, "Run Beta Trainer");
  writeRow(3, "to establish your");
  writeRow(4, "baseline before");
  writeRow(5, "playing MindGlide.");
  writeRow(6, "No baseline yet.");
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

// --------------------------- MindGlide game --------------------------------
void startGame() {
  for (byte r = 0; r < 8; r++) {
    for (byte c = 0; c < 16; c++) gameGrid[r][c] = ' ';
    gameGrid[r][16] = '\0';
  }
  shipRow = 4;
  gameScore = 0;
  gameLastMove = millis();
  gameLastDraw = 0;
  gameLastControl = 0;
  obstacleGap = 3;
  drawGame();
}

void drawGame() {
  char header[17];
  snprintf_PF(header, sizeof(header), "MINDGLIDE  %3u", (unsigned int)gameScore);
  oled.drawString(0, 0, header);

  for (byte r = 1; r <= 6; r++) {
    char line[17];
    for (byte c = 0; c < 16; c++) line[c] = gameGrid[r][c];
    line[16] = '\0';
    if (r == shipRow) line[2] = '>';
    oled.drawString(0, r, line);
  }
  writeRow(7, "BETA: RISE  OK:X");
}

void gameOver() {
  currentPage = PAGE_GAME_OVER;
  drawGameOver();
}

void drawGameOver() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "    GAME OVER   ");
  oled.setInverseFont(0);
  char line[17];
  snprintf_PF(line, sizeof(line), "SCORE: %u", (unsigned int)gameScore);
  oled.drawString(0, 2, line);
  writeRow(4, "BETA TRAINING");
  writeRow(5, "IMPROVES CONTROL");
  writeRow(7, "OK: MENU");
}

void updateGame() {
  unsigned long now = millis();

  // Map relative beta-band activity to vertical ship movement.
  if (now - gameLastControl >= 140) {
    gameLastControl = now;
    if (betaZ > 0.75f && shipRow > 1) shipRow--;
    else if (betaZ < 0.15f && shipRow < 6) shipRow++;
  }

  if (now - gameLastMove >= 390) {
    gameLastMove = now;

    for (byte r = 1; r <= 6; r++) {
      for (byte c = 0; c < 15; c++) gameGrid[r][c] = gameGrid[r][c + 1];
      gameGrid[r][15] = ' ';
    }

    // One vertical obstacle with a three-row opening.
    byte gap = random(1, 5);
    for (byte r = 1; r <= 6; r++) {
      if (r < gap || r > gap + 2) gameGrid[r][15] = '#';
    }

    bool wallAtShip = (gameGrid[shipRow][2] == '#');
    if (wallAtShip) {
      gameOver();
      return;
    }

    if (gameGrid[1][2] == '#' || gameGrid[2][2] == '#' ||
        gameGrid[3][2] == '#' || gameGrid[4][2] == '#' ||
        gameGrid[5][2] == '#' || gameGrid[6][2] == '#') {
      gameScore++;
    }
  }

  if (now - gameLastDraw >= 120) {
    gameLastDraw = now;
    drawGame();
  }
}

// --------------------------- Beta trainer ----------------------------------
void startTrainer() {
  trainerPhase = TRAIN_BASELINE;
  trainerRound = 0;
  trainerPhaseStart = millis();
  trainerLastTick = trainerPhaseStart;
  trainerDrawTick = 0;
  trainerPushQualifiedMs = 0;
  baselineSum = 0.0f;
  baselineSumSq = 0.0f;
  baselineCount = 0;
  baselineReady = false;
  betaTarget = 0.0f;
  for (byte i = 0; i < TRAIN_ROUNDS; i++) trainerScores[i] = 0;
  oled.clear();
  drawTrainer();
}

void finishBaseline() {
  if (baselineCount < 10) {
    baselineMean = logf(frontEnd.envBeta + 0.01f);
    baselineSd = 0.15f;
  } else {
    baselineMean = baselineSum / (float)baselineCount;
    float variance = (baselineSumSq / (float)baselineCount)
                   - (baselineMean * baselineMean);
    if (variance < 0.0025f) variance = 0.0025f;
    baselineSd = sqrtf(variance);
  }

  betaTarget = baselineMean + ((baselineSd > 0.15f) ? baselineSd : 0.15f);
  baselineReady = true;
  trainerPhase = TRAIN_PUSH;
  trainerPhaseStart = millis();
  trainerLastTick = trainerPhaseStart;
  trainerPushQualifiedMs = 0;
}

void finishTrainerRound() {
  unsigned long total = 20000UL;
  byte score = (byte)((trainerPushQualifiedMs * 100UL) / total);
  if (score > 100) score = 100;
  trainerScores[trainerRound] = score;

  trainerRound++;
  if (trainerRound >= TRAIN_ROUNDS) {
    currentPage = PAGE_TRAIN_DONE;
    drawTrainerDone();
    return;
  }

  trainerPhase = TRAIN_REST;
  trainerPhaseStart = millis();
  trainerLastTick = trainerPhaseStart;

  // Small adaptive adjustment: make the next round achievable but progressive.
  if (score >= 60) betaTarget += 0.05f;
  else if (score < 25) betaTarget -= 0.03f;
  if (betaTarget < baselineMean + 0.08f) betaTarget = baselineMean + 0.08f;
}

void drawTrainer() {
  oled.clear();
  writeRow(0, " BETA TRAINER");
  char line[17];
  char num[10];

  if (trainerPhase == TRAIN_BASELINE) {
    writeRow(2, "RELAX / BASELINE");
    writeRow(4, "Keep still and");
    writeRow(5, "relax your face.");
    unsigned long elapsed = millis() - trainerPhaseStart;
    unsigned int left = (elapsed >= 10000UL) ? 0 :
                        (unsigned int)((10000UL - elapsed + 999UL) / 1000UL);
    snprintf_PF(line, sizeof(line), "START IN: %2us", left);
    oled.drawString(0, 6, line);
  } else if (trainerPhase == TRAIN_PUSH) {
    snprintf_PF(line, sizeof(line), "ROUND %u/%u",
             (unsigned int)(trainerRound + 1), (unsigned int)TRAIN_ROUNDS);
    oled.drawString(0, 2, line);
    writeRow(3, "RAISE BETA");
    unsigned long elapsed = millis() - trainerPhaseStart;
    unsigned int left = (elapsed >= 20000UL) ? 0 :
                        (unsigned int)((20000UL - elapsed + 999UL) / 1000UL);
    snprintf_PF(line, sizeof(line), "TIME LEFT: %2us", left);
    oled.drawString(0, 4, line);
    formatFixed2(num, sizeof(num), betaZ);
    snprintf_PF(line, sizeof(line), "BETA: %s", num);
    oled.drawString(0, 5, line);
    snprintf_PF(line, sizeof(line), "TIME IN ZONE:%2u",
             (unsigned int)(trainerPushQualifiedMs / 1000UL));
    oled.drawString(0, 6, line);
  } else {
    snprintf_PF(line, sizeof(line), "ROUND %u COMPLETE",
             (unsigned int)trainerRound);
    oled.drawString(0, 2, line);
    writeRow(4, "REST / RELAX");
    unsigned long elapsed = millis() - trainerPhaseStart;
    unsigned int left = (elapsed >= 8000UL) ? 0 :
                        (unsigned int)((8000UL - elapsed + 999UL) / 1000UL);
    snprintf_PF(line, sizeof(line), "NEXT IN: %2us", left);
    oled.drawString(0, 6, line);
  }
  writeRow(7, "OK: EXIT");
}

void drawTrainerDone() {
  oled.clear();
  oled.setInverseFont(1);
  writeRow(0, "  TRAINING DONE ");
  oled.setInverseFont(0);
  writeRow(1, "ROUND SCORES:");
  for (byte i = 0; i < TRAIN_ROUNDS; i++) {
    char line[17];
    snprintf_PF(line, sizeof(line), "%u: %3u%%",
             (unsigned int)(i + 1), (unsigned int)trainerScores[i]);
    oled.drawString(0, 2 + i, line);
  }
  writeRow(7, "OK: MENU");
}

void trainerTick() {
  unsigned long now = millis();
  unsigned long dt = now - trainerLastTick;
  trainerLastTick = now;

  if (trainerPhase == TRAIN_BASELINE) {
    if (now - trainerPhaseStart >= 10000UL) {
      finishBaseline();
    }
    return;
  }

  if (trainerPhase == TRAIN_PUSH) {
    if (betaLog >= betaTarget) trainerPushQualifiedMs += dt;
    if (now - trainerPhaseStart >= 20000UL) finishTrainerRound();
    return;
  }

  if (trainerPhase == TRAIN_REST) {
    if (now - trainerPhaseStart >= 8000UL) {
      trainerPhase = TRAIN_PUSH;
      trainerPhaseStart = now;
      trainerLastTick = now;
      trainerPushQualifiedMs = 0;
    }
  }
}

void updateTrainer() {
  trainerTick();
  unsigned long now = millis();
  if (now - trainerDrawTick >= 250) {
    trainerDrawTick = now;
    if (currentPage == PAGE_TRAINER) drawTrainer();
  }
}

// --------------------------- Page navigation ------------------------------
void enterPage(byte nextPage) {
  currentPage = nextPage;

  if (nextPage == PAGE_MENU) drawMenu();
  else if (nextPage == PAGE_GAME) startGame();
  else if (nextPage == PAGE_TRAINER) startTrainer();
  else if (nextPage == PAGE_EEG) drawEEG();
  else if (nextPage == PAGE_SIGNAL) drawSignalInfo();
  else if (nextPage == PAGE_ABOUT) drawAbout();
  else if (nextPage == PAGE_CAL_NOTICE) drawCalibrationNotice();
  else if (nextPage == PAGE_GAME_OVER) drawGameOver();
  else if (nextPage == PAGE_TRAIN_DONE) drawTrainerDone();
}

// --------------------------- Signal processing -----------------------------
void updateSignalMetrics() {
  // Log envelope compresses the large dynamic range of the analogue front end.
  betaLog = logf(frontEnd.envBeta + 0.01f);

  if (baselineReady) {
    float denom = (baselineSd < 0.05f) ? 0.05f : baselineSd;
    betaZ = (betaLog - baselineMean) / denom;
    if (betaZ < -2.0f) betaZ = -2.0f;
    if (betaZ > 4.0f) betaZ = 4.0f;
    // Map the useful range to 0..1 for the game controls.
    betaZ = (betaZ + 0.5f) / 2.0f;
    if (betaZ < 0.0f) betaZ = 0.0f;
    if (betaZ > 1.0f) betaZ = 1.0f;
  } else {
    betaZ = 0.0f;
  }
}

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

    frontEnd.push(sample);
    updateSignalMetrics();

    // Desktop signal graph: raw ADC waveform on USB at 128 Hz (every second
    // 256 Hz sample). Other parsers ignore unknown line types, so the existing
    // V-telemetry contract and the game are unaffected.
    static byte rawDecimator = 0;
    if ((rawDecimator++ & 1) == 0) {
      Serial.print(F("R,"));
      Serial.println(sample);
    }

    static byte bleRawDivider = 0;
    if (++bleRawDivider >= BLE_RAW_DECIMATION) {
      bleRawDivider = 0;
      bleSendRaw(sample);
    }

    // Baseline samples are accumulated once per new ADC sample, not once per
    // loop iteration. Reuse betaLog from updateSignalMetrics() above instead
    // of evaluating the same logf() a second time for every sample.
    if (currentPage == PAGE_TRAINER && trainerPhase == TRAIN_BASELINE) {
      baselineSum += betaLog;
      baselineSumSq += betaLog * betaLog;
      baselineCount++;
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

  randomSeed(analogRead(A1));
  drawMenu();
  startSampler();

  Serial.println("# NEUROEXPLORER MINDGLIDE");
  Serial.println("# 256 Hz sampling; telemetry at 25 Hz");
  Serial.println("# V,beta,alpha,theta,emg,artefact,mains,contact");
  Serial.println(F("# R,<adc> raw waveform at 128 Hz"));
  blePrintln_P(PSTR("# NEUROEXPLORER MINDGLIDE BT 38400"));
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
  } else if (currentPage == PAGE_GAME) {
    updateGame();
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  } else if (currentPage == PAGE_TRAINER) {
    updateTrainer();
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  } else if (currentPage == PAGE_EEG) {
    static unsigned long lastEegDraw = 0;
    if (millis() - lastEegDraw >= 250) {
      lastEegDraw = millis();
      updateEEG();
    }
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  } else if (currentPage == PAGE_ABOUT ||
             currentPage == PAGE_CAL_NOTICE ||
             currentPage == PAGE_SIGNAL ||
             currentPage == PAGE_GAME_OVER ||
             currentPage == PAGE_TRAIN_DONE) {
    if (buttonPressed(BUTTON_OK)) enterPage(PAGE_MENU);
  }
}
