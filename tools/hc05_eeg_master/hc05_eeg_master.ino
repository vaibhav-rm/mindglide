/*
  NeuroExplorer EEG HC-05 setup

  Temporary utility sketch for the NeuroExplorer Arduino Uno. It configures
  the EEG board's HC-05 either:
    - master, for direct no-PC control of the robot hand, or
    - slave, for telemetry to a PC over Classic Bluetooth SPP (PC bridge).
  After configuring, re-flash 10-mindglide/10-mindglide.ino.

  Wiring (same D8/D9 module socket used by the EEG firmware):
    HC-05 VCC     -> 5V
    HC-05 GND     -> GND
    HC-05 TXD     -> Arduino D8
    Arduino D9    -> 1k resistor -> node -> HC-05 RXD
                         node -> 2k resistor -> GND
    HC-05 EN/KEY  -> Arduino 3.3V during AT configuration
  If the module has a button instead of an EN/KEY pin, hold it down from
  power-up through the entire configuration session. EN must stay HIGH while
  commands are sent; release it (or remove 3.3V) only after powering off.

  Usage:
    Serial Monitor at 115200 baud, line ending "Both NL & CR".
    Type: help
    Type: info
    Type: scan
    Type: master 98D3,31,049D3C
    Type: slave
    Type: AT+...            (raw single AT command)

  The HC-05 AT-mode UART is 38400 baud. The EEG firmware expects the module's
  data-mode UART at 38400 baud. The hand HC-05 remains at 9600 baud.
*/
#include <SoftwareSerial.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define HC05_RX_PIN 8
#define HC05_TX_PIN 9
#define HC05_AT_BAUD 38400
#define USB_BAUD 115200
#define DEVICE_NAME "NeuroExplorer"
#define DEVICE_PIN "1234"
#define EEG_UART_COMMAND "AT+UART=38400,0,0"
#define DEFAULT_HAND_ADDR ""

SoftwareSerial bt(HC05_RX_PIN, HC05_TX_PIN);

char usbLine[96];
uint8_t usbLen = 0;
bool usbOverflow = false;

bool commandIs(const char *line, const char *command) {
  while (*command) {
    if (tolower((unsigned char)*line) != *command) return false;
    line++;
    command++;
  }
  return *line == '\0' || *line == ' ' || *line == '\t';
}

bool containsIgnoreCase(const char *haystack, const char *needle) {
  for (; *haystack; haystack++) {
    const char *h = haystack;
    const char *n = needle;
    while (*h && *n &&
           tolower((unsigned char)*h) == tolower((unsigned char)*n)) {
      h++;
      n++;
    }
    if (!*n) return true;
  }
  return false;
}

bool parseAddress(const char *text, char *out, size_t outSize) {
  char digits[13];
  uint8_t count = 0;
  while (*text && count < 12) {
    char c = *text++;
    if (c >= '0' && c <= '9') {
      digits[count++] = c;
    } else if (c >= 'a' && c <= 'f') {
      digits[count++] = (char)(c - 'a' + 'A');
    } else if (c >= 'A' && c <= 'F') {
      digits[count++] = c;
    } else if (c == ':' || c == ',' || c == '-' || c == ' ' || c == '_') {
      continue;
    } else {
      return false;
    }
  }
  if (count != 12) return false;
  digits[12] = '\0';
  snprintf(out, outSize, "%.4s,%.2s,%.6s", digits, digits + 4, digits + 6);
  return true;
}

void printCandidate(const char *inqText) {
  char address[20];
  if (!parseAddress(inqText, address, sizeof(address))) return;
  Serial.print(F("    candidate: master "));
  Serial.println(address);
}

bool atCommand(const char *command, unsigned long timeoutMs, bool show) {
  while (bt.available()) bt.read();

  if (show) {
    Serial.print(F("> "));
    Serial.println(command);
  }
  bt.print(command);
  bt.write('\r');
  bt.write('\n');

  char line[96];
  uint8_t lineLen = 0;
  bool ok = false;
  bool error = false;
  bool failed = false;
  unsigned long start = millis();

  while (millis() - start < timeoutMs) {
    while (bt.available()) {
      char c = (char)bt.read();
      if (show && c != '\r') Serial.write(c);

      if (c == '\n') {
        line[lineLen] = '\0';
        if (strncmp(line, "OK", 2) == 0) {
          ok = true;
        } else if (strncmp(line, "ERROR", 5) == 0) {
          error = true;
        } else if (strncmp(line, "FAIL", 4) == 0) {
          failed = true;
        } else if (strncmp(line, "+INQ:", 5) == 0) {
          if (show) printCandidate(line + 5);
        }
        lineLen = 0;
      } else if (c != '\r' && lineLen < sizeof(line) - 1) {
        line[lineLen++] = c;
      }
    }
    if (ok || error || failed) break;
  }

  if (!ok && !error && !failed && show) {
    if (lineLen > 0) Serial.println();
    Serial.println(F("    (no response/timeout)"));
  }
  return ok;
}

void printHelp() {
  Serial.println(F("NeuroExplorer EEG HC-05 setup"));
  Serial.println(F("Wiring: VCC->5V, GND->GND, TXD->D8, D9->1k/2k->RXD, EN/KEY->3.3V"));
  Serial.println(F("Serial Monitor: 115200 baud, Both NL & CR"));
  Serial.println(F("Commands:"));
  Serial.println(F("  info              read module version/address/settings"));
  Serial.println(F("  scan              list nearby Classic Bluetooth addresses"));
  Serial.println(F("  master <address>  set master bound to hand (PIN 1234, UART 38400)"));
  Serial.println(F("  slave             set slave for PC bridge (PIN 1234, UART 38400)"));
  Serial.println(F("  AT...             forward one raw AT command"));
  Serial.println(F("  help              show this help"));
  Serial.println(F("Address example: 98D3:31:049D3C or 98D3,31,049D3C"));
}

void showInfo() {
  atCommand("AT", 800, true);
  atCommand("AT+VERSION?", 800, true);
  atCommand("AT+ADDR?", 800, true);
  atCommand("AT+ROLE?", 800, true);
  atCommand("AT+NAME?", 800, true);
  atCommand("AT+UART?", 800, true);
  atCommand("AT+PSWD?", 800, true);
  atCommand("AT+CMODE?", 800, true);
  atCommand("AT+BIND?", 800, true);
}

void scanDevices() {
  Serial.println(F("Scanning nearby Classic Bluetooth devices (may take ~10 s)..."));
  if (!atCommand("AT", 800, true)) {
    Serial.println(F("HC-05 did not answer. Check wiring and EN/KEY HIGH."));
    return;
  }
  atCommand("AT+ROLE=1", 1000, true);
  atCommand("AT+INIT", 1500, false);
  atCommand("AT+INQ", 15000, true);
  Serial.println(F("Then run: master <hand address>"));
}

bool setPassword() {
  if (atCommand("AT+PSWD=" DEVICE_PIN, 1200, true)) return true;
  Serial.println(F("Trying quoted password form..."));
  return atCommand("AT+PSWD=\"" DEVICE_PIN "\"", 1200, true);
}

void configureMaster(const char *args) {
  while (*args == ' ' || *args == '\t') args++;

  char address[20];
  const char *source = args;
  if (*source == '\0') {
    if (DEFAULT_HAND_ADDR[0] != '\0') {
      source = DEFAULT_HAND_ADDR;
    } else {
      Serial.println(F("Usage: master 98D3:31:049D3C"));
      Serial.println(F("Run 'scan' if you do not know the hand address."));
      return;
    }
  }
  if (!parseAddress(source, address, sizeof(address))) {
    Serial.println(F("Invalid address (need 12 hex digits, e.g. 98D3,31,049D3C)."));
    return;
  }

  Serial.print(F("Target hand: "));
  Serial.println(address);
  Serial.println(F("Expected hand: slave, 9600 baud, password 1234."));

  if (!atCommand("AT", 800, true)) {
    Serial.println(F("HC-05 did not answer. Check VCC/GND, TX/RX and EN/KEY HIGH."));
    return;
  }

  bool ok = true;
  if (!atCommand("AT+NAME=" DEVICE_NAME, 1200, true)) ok = false;
  if (!setPassword()) ok = false;
  if (!atCommand(EEG_UART_COMMAND, 1200, true)) ok = false;
  if (!atCommand("AT+CMODE=0", 1200, true)) ok = false;

  char bindCommand[40];
  snprintf(bindCommand, sizeof(bindCommand), "AT+BIND=%s", address);
  if (!atCommand(bindCommand, 1200, true)) ok = false;
  if (!atCommand("AT+ROLE=1", 1200, true)) ok = false;

  if (ok) {
    Serial.println(F("Master settings written."));
    Serial.println(F("Power off the HC-05, release EN/KEY, then power both boards on."));
    Serial.println(F("Re-flash 10-mindglide/10-mindglide.ino afterward."));
    Serial.println(F("Use USB for EEG browser telemetry while bound to the hand."));
  } else {
    Serial.println(F("Some settings failed. Run info / AT+VERSION? and check output."));
  }
}

void configureSlave() {
  if (!atCommand("AT", 800, true)) {
    Serial.println(F("HC-05 did not answer. Check VCC/GND, TX/RX and EN/KEY HIGH."));
    return;
  }

  bool ok = true;
  if (!atCommand("AT+NAME=" DEVICE_NAME, 1200, true)) ok = false;
  if (!setPassword()) ok = false;
  if (!atCommand(EEG_UART_COMMAND, 1200, true)) ok = false;
  if (!atCommand("AT+CMODE=1", 1200, true)) ok = false;
  if (!atCommand("AT+ROLE=0", 1200, true)) ok = false;

  if (ok) {
    Serial.println(F("Slave settings written."));
    Serial.println(F("Power off the HC-05, release EN/KEY, then power it on."));
    Serial.println(F("Pair 'NeuroExplorer' in Windows Bluetooth (PIN 1234)."));
    Serial.println(F("Run the bridge with --eeg-com <that COM port> --hand-com <hand COM>."));
    Serial.println(F("Re-flash 10-mindglide/10-mindglide.ino afterward."));
  } else {
    Serial.println(F("Some settings failed. Run info / AT+VERSION? and check output."));
  }
}

void handleLine(char *line) {
  while (*line == ' ' || *line == '\t') line++;
  size_t n = strlen(line);
  while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t')) {
    line[--n] = '\0';
  }
  if (*line == '\0') return;

  if (commandIs(line, "help")) {
    printHelp();
  } else if (commandIs(line, "info")) {
    showInfo();
  } else if (commandIs(line, "scan")) {
    scanDevices();
  } else if (commandIs(line, "master")) {
    configureMaster(line + 6);
  } else if (commandIs(line, "slave")) {
    configureSlave();
  } else if ((line[0] == 'A' || line[0] == 'a') &&
             (line[1] == 'T' || line[1] == 't')) {
    unsigned long timeout = 1500;
    if (containsIgnoreCase(line, "INQ") || containsIgnoreCase(line, "PAIR")) {
      timeout = 25000;
    }
    atCommand(line, timeout, true);
  } else {
    Serial.println(F("Unknown command. Type 'help'."));
  }
}

void setup() {
  Serial.begin(USB_BAUD);
  bt.begin(HC05_AT_BAUD);
  delay(200);
  printHelp();
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (usbOverflow) {
        Serial.println(F("Line too long."));
      } else if (usbLen > 0) {
        usbLine[usbLen] = '\0';
        handleLine(usbLine);
      }
      usbLen = 0;
      usbOverflow = false;
    } else if (!usbOverflow) {
      if (usbLen < sizeof(usbLine) - 1) {
        usbLine[usbLen++] = c;
      } else {
        usbOverflow = true;
      }
    }
  }
}
