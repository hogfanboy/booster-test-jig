// BoosterTestJig firmware
// ESP32-C3 SuperMini with built-in 0.42" OLED (72 x 40 pixels).
//
// What it does:
//   - Shows the boost module's output voltage in big digits, with a tuning bar under it.
//   - UP / DOWN set a target voltage, OK saves it (it is remembered after power off).
//   - The bottom line says how far off you are and which way to turn the pot.
//   - Beeps once when the output lands on the target.
//   - Hold OK for 2 seconds to calibrate against a multimeter.
//   - Talks to the PC app (Jig Studio) over USB: see SerialLink.h for the commands.
//
// Board: MakerGO ESP32 C3 SuperMini (esp32:esp32:makergo_c3_supermini)
// Library: U8g2 (install it from the Arduino Library Manager)

#include <Arduino.h>
#include <U8g2lib.h>
#include <Preferences.h>
#include "Button.h"   // button debounce and hold-to-repeat
#include "SerialLink.h"  // commands from the PC app (Jig Studio)

const char *FW_VERSION = "1.2.0";

// ---------- Pins (from the PCB, PROGRESS.md) ----------
const int PIN_VOUT_SENSE = 0;   // module output through 100k / 10k divider
const int PIN_VBAT_SENSE = 1;   // battery through 10k / 10k divider
const int PIN_BUZZER     = 3;   // 2N7000 gate, passive buzzer
const int PIN_BTN_DOWN   = 4;   // buttons pull to GND
const int PIN_BTN_UP     = 7;
const int PIN_BTN_OK     = 10;
const int PIN_OLED_SDA   = 5;   // on-board OLED
const int PIN_OLED_SCL   = 6;

// ---------- Divider ratios ----------
const float VOUT_RATIO = (100.0f + 10.0f) / 10.0f;  // x11
const float VBAT_RATIO = (10.0f + 10.0f) / 10.0f;   // x2

// ---------- Settings ----------
const float TARGET_MIN   = 1.0f;    // V
const float TARGET_MAX   = 27.0f;   // V (ADC tops out near 2.5 V x 11)
const float TOLERANCE    = 0.05f;   // V: "on target" window
const float NO_MODULE_V  = 0.5f;    // below this: no module on the pins
const float LOW_BATT_V   = 3.4f;    // battery warning
const int   ADC_MAX_MV   = 2800;    // ADC reading above this is out of range

U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R2,   // R2 = turned 180 deg: USB edge away from you
                                     U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
Preferences prefs;

float target   = 5.0f;   // V, loaded from flash
float calVout  = 1.0f;   // multimeter correction factor, loaded from flash
float vout     = 0.0f;   // filtered, calibrated output voltage
float vbat     = 0.0f;   // filtered battery voltage
float voutRaw  = 0.0f;   // filtered, uncalibrated output voltage
bool  overRange = false;
bool  onTarget  = false;

int   mvOutLast = 0;    // last ADC readings in millivolts (for the PC app)
int   mvBatLast = 0;
bool  present   = false; // a module is on the pins

unsigned long statusEvery = 500;  // ms between status lines, 0 = off
LineReader serialIn;
void sendEvent(const char *ev, const char *extra = "");

enum Mode { MODE_RUN, MODE_CAL };
Mode mode = MODE_RUN;
float calWork = 1.0f;    // factor being dialed in during calibration

// ---------- Buzzer ----------
void beep(int freq, int ms) {
  tone(PIN_BUZZER, freq, ms);
}

Button btnUp{PIN_BTN_UP}, btnDown{PIN_BTN_DOWN}, btnOk{PIN_BTN_OK};

// ---------- Measuring ----------
int readMilliVolts(int pin) {
  long sum = 0;
  for (int i = 0; i < 32; i++) sum += analogReadMilliVolts(pin);
  return sum / 32;
}

void measure() {
  int mvOut = readMilliVolts(PIN_VOUT_SENSE);
  int mvBat = readMilliVolts(PIN_VBAT_SENSE);
  mvOutLast = mvOut;
  mvBatLast = mvBat;
  overRange = mvOut > ADC_MAX_MV;

  float newRaw = mvOut / 1000.0f * VOUT_RATIO;
  float newBat = mvBat / 1000.0f * VBAT_RATIO;

  // Smooth the reading, but jump straight to big changes so the display feels live.
  if (fabsf(newRaw - voutRaw) > 0.5f) voutRaw = newRaw;
  else voutRaw += (newRaw - voutRaw) * 0.3f;
  if (vbat == 0.0f) vbat = newBat;
  else vbat += (newBat - vbat) * 0.1f;

  vout = voutRaw * calVout;
}

// ---------- Screens ----------
// The 72 x 40 OLED is tiny, so each screen does one job with big digits:
//   MAIN  the module's output voltage, big, with a tuning bar under it
//   SET   the target voltage (UP / DOWN show it; pressing again changes it)
//   INFO  target, battery and calibration in readable text (short OK)
//   CAL   calibration against a multimeter (hold OK)
enum Screen { SCR_MAIN, SCR_SET, SCR_INFO };
Screen screen = SCR_MAIN;
unsigned long screenUntil = 0;   // SET / INFO go back to MAIN at this time
bool targetDirty = false;        // target changed on the SET screen, not saved yet

const uint8_t *FONT_BIG   = u8g2_font_logisoso24_tn;   // 24 px digits
const uint8_t *FONT_MID   = u8g2_font_logisoso20_tn;   // fallback if 24 px doesn't fit
const uint8_t *FONT_TEXT  = u8g2_font_7x13B_tr;        // bold, readable words
const uint8_t *FONT_SMALL = u8g2_font_6x10_tr;         // labels in strips

// Big number, centered horizontally, baseline at y.
void drawBigNumber(const char *s, int y) {
  oled.setFont(FONT_BIG);
  int w = oled.getStrWidth(s);
  if (w > 72) { oled.setFont(FONT_MID); w = oled.getStrWidth(s); }
  oled.drawStr((72 - w) / 2, y, s);
}

void drawText(int y, const char *s) {           // bold text, centered
  oled.setFont(FONT_TEXT);
  oled.drawStr((72 - oled.getStrWidth(s)) / 2, y, s);
}

// A white strip with black text across the screen, top (y = 0) or bottom (y = 30).
void drawStrip(int y, const char *s) {
  oled.setDrawColor(1);
  oled.drawBox(0, y, 72, 10);
  oled.setDrawColor(0);
  oled.setFont(FONT_SMALL);
  oled.drawStr((72 - oled.getStrWidth(s)) / 2, y + 9, s);
  oled.setDrawColor(1);
}

// Formats a voltage with 2 decimals (1 decimal for targets on the 0.1 V grid).
void fmtTarget(char *buf, size_t n, float v) {
  if (fabsf(v * 10.0f - roundf(v * 10.0f)) < 0.01f) snprintf(buf, n, "%.1f", v);
  else snprintf(buf, n, "%.2f", v);
}

// Tuning bar: the middle line is the target, the bar grows left (too low) or right (too high).
// The scale is stretched near the middle so the last 0.1 V is easy to see; full scale is 2 V.
void drawTuneBar(float err) {
  const int cx = 36, y = 30, h = 10;
  oled.drawFrame(0, y, 72, h);
  float f = sqrtf(fminf(fabsf(err) / 2.0f, 1.0f)) * 33.0f;
  int len = (int)(f + 0.5f);
  if (len < 2) len = 2;
  if (err < 0) oled.drawBox(cx - len, y + 2, len, h - 4);
  else         oled.drawBox(cx + 1, y + 2, len, h - 4);
  oled.drawVLine(cx, y - 2, h + 2);              // target mark, sticks out above the bar
  int tol = (int)(sqrtf(TOLERANCE / 2.0f) * 33.0f + 0.5f);
  oled.drawVLine(cx - tol, y - 1, 2);            // tolerance ticks
  oled.drawVLine(cx + tol, y - 1, 2);
}

bool lowBattBlink() {                            // true for 1 s out of every 3 when the battery is low
  return vbat < LOW_BATT_V && (millis() / 1000) % 3 == 0;
}

void drawMain() {
  char buf[16];
  if (overRange) {
    drawText(14, "OVER 30V");
    drawText(28, "TURN POT");
    drawStrip(30, "DOWN");
    return;
  }
  if (!present) {
    drawText(12, "NO MODULE");
    char t[10];
    fmtTarget(t, sizeof t, target);
    snprintf(buf, sizeof buf, "SET %sV", t);
    drawText(27, buf);
    if (vbat < LOW_BATT_V && (millis() / 500) % 2) drawStrip(30, "CHARGE BATT");
    return;
  }

  snprintf(buf, sizeof buf, "%.2f", vout);
  drawBigNumber(buf, 26);

  if (lowBattBlink())  drawStrip(30, "LOW BATT");
  else if (onTarget)   drawStrip(30, "ON TARGET");
  else                 drawTuneBar(vout - target);
}

void drawSet() {
  char buf[10];
  drawStrip(0, targetDirty ? "NEW TARGET" : "TARGET");
  fmtTarget(buf, sizeof buf, target);
  drawBigNumber(buf, 38);
}

void drawInfo() {
  char buf[16], t[10];
  fmtTarget(t, sizeof t, target);
  snprintf(buf, sizeof buf, "SET %sV", t);
  drawText(11, buf);
  snprintf(buf, sizeof buf, "BAT %.2fV", vbat);
  drawText(25, buf);
  snprintf(buf, sizeof buf, "CAL %.3f", calVout);
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr((72 - oled.getStrWidth(buf)) / 2, 38, buf);
}

void drawCal() {
  drawStrip(0, "CALIBRATE");
  if (voutRaw < 1.0f || overRange) {
    drawText(24, "NEED >1V");
    oled.setFont(u8g2_font_5x7_tr);
    oled.drawStr(4, 38, "HOLD OK = RESET");
    return;
  }
  char buf[10];
  snprintf(buf, sizeof buf, "%.2f", voutRaw * calWork);
  drawBigNumber(buf, 38);
}

void saveTargetIfDirty() {
  if (!targetDirty) return;
  targetDirty = false;
  prefs.putFloat("target", target);
  beep(2500, 80);
  sendEvent("save", "");
}

// ---------- Talking to the PC ----------
void sendStatus() {
  Serial.printf("{\"s\":1,\"ms\":%lu,\"vout\":%.3f,\"raw\":%.3f,\"vbat\":%.3f,\"target\":%.2f,"
                "\"cal\":%.4f,\"mvOut\":%d,\"mvBat\":%d,\"present\":%d,\"on\":%d,\"over\":%d,\"mode\":\"%s\"}\n",
                millis(), vout, voutRaw, vbat, target, calVout, mvOutLast, mvBatLast,
                present ? 1 : 0, onTarget ? 1 : 0, overRange ? 1 : 0, mode == MODE_RUN ? "run" : "cal");
}

void sendEvent(const char *ev, const char *extra) {
  Serial.printf("{\"ev\":\"%s\",\"ms\":%lu,\"vout\":%.3f%s}\n", ev, millis(), vout, extra);
}

void sendInfo() {
  Serial.printf("{\"ok\":\"INFO\",\"fw\":\"BoosterTestJig\",\"ver\":\"%s\",\"board\":\"ESP32-C3 SuperMini\","
                "\"vmax\":%.1f,\"tmin\":%.1f,\"tmax\":%.1f,\"tol\":%.3f,\"noModule\":%.2f,\"lowBatt\":%.2f,"
                "\"ratio\":%.2f,\"rate\":%lu}\n",
                FW_VERSION, ADC_MAX_MV / 1000.0f * VOUT_RATIO, TARGET_MIN, TARGET_MAX, TOLERANCE,
                NO_MODULE_V, LOW_BATT_V, VOUT_RATIO, statusEvery);
}

void handleCommand(char *line) {
  char *cmd = strtok(line, " \t");
  if (!cmd) return;
  for (char *c = cmd; *c; c++) *c = toupper(*c);
  char *a1 = strtok(nullptr, " \t");
  char *a2 = strtok(nullptr, " \t");

  if (!strcmp(cmd, "PING")) {
    Serial.println("{\"ok\":\"PING\"}");
  } else if (!strcmp(cmd, "INFO")) {
    sendInfo();
  } else if (!strcmp(cmd, "STATUS")) {
    sendStatus();
  } else if (!strcmp(cmd, "RATE") && a1) {
    long ms = atol(a1);
    if (ms != 0 && (ms < 20 || ms > 5000)) { Serial.println("{\"err\":\"RATE 20-5000 or 0\"}"); return; }
    statusEvery = ms;
    Serial.printf("{\"ok\":\"RATE\",\"rate\":%ld}\n", ms);
  } else if (!strcmp(cmd, "TARGET") && a1) {
    float v = atof(a1);
    if (v < TARGET_MIN || v > TARGET_MAX) { Serial.println("{\"err\":\"TARGET out of range\"}"); return; }
    target = roundf(v * 100.0f) / 100.0f;
    onTarget = false;
    Serial.printf("{\"ok\":\"TARGET\",\"target\":%.2f}\n", target);
  } else if (!strcmp(cmd, "SAVE")) {
    prefs.putFloat("target", target);
    Serial.printf("{\"ok\":\"SAVE\",\"target\":%.2f}\n", target);
  } else if (!strcmp(cmd, "CAL") && a1) {
    float f = atof(a1);
    if (f < 0.8f || f > 1.2f) { Serial.println("{\"err\":\"CAL must be 0.8-1.2\"}"); return; }
    calVout = f;
    prefs.putFloat("calVout", calVout);
    Serial.printf("{\"ok\":\"CAL\",\"cal\":%.4f}\n", calVout);
  } else if (!strcmp(cmd, "CALRESET")) {
    calVout = 1.0f;
    prefs.putFloat("calVout", calVout);
    Serial.println("{\"ok\":\"CALRESET\",\"cal\":1.0000}");
  } else if (!strcmp(cmd, "BEEP")) {
    int hz = a1 ? constrain(atoi(a1), 100, 8000) : 2000;
    int ms = a2 ? constrain(atoi(a2), 10, 1000) : 100;
    beep(hz, ms);
    Serial.println("{\"ok\":\"BEEP\"}");
  } else if (!strcmp(cmd, "SHOT")) {
    // Screenshot: the display buffer as hex (5 rows of 72 bytes, each byte = 8 pixels down, LSB on top).
    uint8_t *b = oled.getBufferPtr();
    int n = oled.getBufferTileWidth() * 8 * oled.getBufferTileHeight();
    Serial.printf("{\"ok\":\"SHOT\",\"w\":%d,\"h\":%d,\"hex\":\"", oled.getBufferTileWidth() * 8, oled.getBufferTileHeight() * 8);
    for (int i = 0; i < n; i++) Serial.printf("%02x", b[i]);
    Serial.println("\"}");
  } else if (!strcmp(cmd, "SCREEN") && a1) {
    // Show a screen as if a button was pressed: SCREEN MAIN / SET / INFO
    for (char *c = a1; *c; c++) *c = toupper(*c);
    screen = !strcmp(a1, "SET") ? SCR_SET : !strcmp(a1, "INFO") ? SCR_INFO : SCR_MAIN;
    screenUntil = millis() + 4000;
    Serial.printf("{\"ok\":\"SCREEN\",\"screen\":\"%s\"}\n", a1);
  } else {
    Serial.printf("{\"err\":\"unknown command %s\"}\n", cmd);
  }
}

// ---------- Setup and loop ----------
void setup() {
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_BTN_UP, INPUT_PULLUP);
  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
  pinMode(PIN_BTN_OK, INPUT_PULLUP);

  Serial.begin(115200);

  analogReadResolution(12);   // default 11 dB range: about 0-2.5 V on the ESP32-C3

  prefs.begin("jig", false);
  target  = prefs.getFloat("target", 5.0f);
  calVout = prefs.getFloat("calVout", 1.0f);
  if (calVout < 0.8f || calVout > 1.2f) calVout = 1.0f;   // ignore nonsense

  oled.begin();
  oled.setContrast(255);

  beep(2000, 60);
  sendInfo();
}

void loop() {
  bool upP, upR, dnP, dnR, okP, okR;
  updateButton(btnUp, upP, upR);
  updateButton(btnDown, dnP, dnR);
  updateButton(btnOk, okP, okR);

  measure();

  while (serialIn.poll()) handleCommand(serialIn.buf);

  if (upP) sendEvent("btn", ",\"b\":\"up\"");
  if (dnP) sendEvent("btn", ",\"b\":\"down\"");
  if (okP) sendEvent("btn", ",\"b\":\"ok\"");

  // Module placed / removed (with hysteresis so it doesn't flicker at the threshold).
  bool nowPresent = present ? voutRaw >= NO_MODULE_V * 0.8f : voutRaw >= NO_MODULE_V;
  if (nowPresent != present) {
    present = nowPresent;
    sendEvent(present ? "placed" : "removed");
  }

  // OK held for 2 seconds: enter calibration (or, in calibration, reset it).
  bool okLong = false;
  if (btnOk.down && !btnOk.longFired && millis() - btnOk.pressedAt > 2000) {
    btnOk.longFired = true;
    okLong = true;
  }
  bool okShort = okR && !btnOk.longFired;

  if (mode == MODE_RUN) {
    unsigned long now = millis();
    if (upP || dnP) {
      if (screen != SCR_SET) {
        // First press only shows the target, so a glance never changes it.
        screen = SCR_SET;
        btnUp.nextRepeat = btnDown.nextRepeat = now + 500;
        upP = dnP = false;
      }
    }
    if (screen == SCR_SET) {
      bool stepUp = repeatStep(btnUp, upP), stepDn = repeatStep(btnDown, dnP);
      if (stepUp) target += stepSize(btnUp, 0.1f, 0.5f);
      if (stepDn) target -= stepSize(btnDown, 0.1f, 0.5f);
      if (stepUp || stepDn) {
        target = constrain(target, TARGET_MIN, TARGET_MAX);
        target = roundf(target * 10.0f) / 10.0f;   // buttons keep it on a 0.1 V grid (the PC can set 0.01 V)
        targetDirty = true;
        onTarget = false;
      }
      if (btnUp.down || btnDown.down || upP || dnP) screenUntil = now + 2500;
    }

    if (okShort) {
      if (screen == SCR_SET)       { saveTargetIfDirty(); screen = SCR_MAIN; }
      else if (screen == SCR_INFO) { screen = SCR_MAIN; }
      else                         { screen = SCR_INFO; screenUntil = now + 4000; }
    }
    if (screen != SCR_MAIN && (long)(now - screenUntil) >= 0) {
      if (screen == SCR_SET) saveTargetIfDirty();   // leaving SET saves the new target
      screen = SCR_MAIN;
    }
    if (okLong) {
      saveTargetIfDirty();
      screen = SCR_MAIN;
      mode = MODE_CAL;
      calWork = calVout;
      sendEvent("calmode");
      beep(1500, 150);
    }

    // On-target beep, with a little hysteresis so it doesn't chatter.
    bool inRange = present && !overRange;
    float err = fabsf(target - vout);
    if (!onTarget && inRange && err <= TOLERANCE) {
      onTarget = true;
      beep(3000, 120);
      sendEvent("ontarget");
    } else if (onTarget && (!inRange || err > TOLERANCE * 2)) {
      onTarget = false;
      sendEvent("offtarget");
    }
  } else {  // MODE_CAL
    // Each step moves the shown voltage by 0.01 V (0.1 V when held), so it follows the pot live.
    if (voutRaw >= 1.0f) {
      if (repeatStep(btnUp, upP))   calWork += stepSize(btnUp, 0.01f, 0.1f) / voutRaw;
      if (repeatStep(btnDown, dnP)) calWork -= stepSize(btnDown, 0.01f, 0.1f) / voutRaw;
    }

    if (okShort && voutRaw >= 1.0f && !overRange) {
      float f = calWork;
      if (f >= 0.8f && f <= 1.2f) {
        calVout = f;
        prefs.putFloat("calVout", calVout);
        sendEvent("cal", "");
        beep(2500, 80);
        delay(100);
        beep(3000, 80);
      } else {
        beep(400, 300);   // more than 20% off: something is wrong, not saved
      }
      mode = MODE_RUN;
    } else if (okShort) {
      mode = MODE_RUN;    // nothing to calibrate against, just leave
    }
    if (okLong) {
      calVout = 1.0f;
      prefs.putFloat("calVout", calVout);
      beep(800, 300);
      mode = MODE_RUN;
    }
  }

  oled.clearBuffer();
  if (mode == MODE_CAL)        drawCal();
  else if (screen == SCR_SET)  drawSet();
  else if (screen == SCR_INFO) drawInfo();
  else                         drawMain();
  oled.sendBuffer();

  static unsigned long lastPrint = 0;
  if (statusEvery && millis() - lastPrint >= statusEvery) {
    lastPrint = millis();
    sendStatus();
  }

  delay(20);
}
