#pragma once
// Serial link to the PC app (Jig Studio). 115200 baud, one line per message.
//
// The jig sends JSON lines:
//   {"s":1,...}           status, every RATE ms (default 500)
//   {"ev":"btn","b":"ok"}  events (buttons, on target, module placed/removed, saved, cal)
//   {"ok":"CMD",...}      reply to a command, or {"err":"..."}
//
// The PC sends plain text commands (case does not matter):
//   PING                  -> {"ok":"PING"}
//   INFO                  -> firmware name, version, limits
//   RATE <ms>             status every <ms> (20-5000), 0 = off
//   TARGET <volts>        set the target (1-27 V, 0.01 V grid), not saved
//   SAVE                  save the target to flash
//   CAL <factor>          set and save the calibration factor (0.8-1.2)
//   CALRESET              calibration factor back to 1.000
//   BEEP <hz> <ms>        beep (100-8000 Hz, up to 1000 ms)
//   STATUS                send one status line now
//
// Kept in its own file so the Arduino IDE's automatic declarations don't trip over it.
#include <Arduino.h>

struct LineReader {
  char buf[64];
  uint8_t len = 0;
  // Returns true when a whole line is in buf (null terminated, no newline).
  bool poll() {
    while (Serial.available()) {
      char c = Serial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        buf[len] = 0;
        bool got = len > 0;
        len = 0;
        if (got) return true;
        continue;
      }
      if (len < sizeof(buf) - 1) buf[len++] = c;
    }
    return false;
  }
};
