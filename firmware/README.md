# Firmware: BoosterTestJig

One Arduino sketch: `BoosterTestJig/BoosterTestJig.ino`.

## Using the jig
The screen is tiny, so it shows one thing at a time, always in big digits.

![The three screens](../docs/img/oled-screens.png)

| Screen | What you see | How to get there |
|---|---|---|
| **Normal** | The module's output voltage, big. Under it a tuning bar: the middle line is your target, the bar grows **left when the output is too low** and **right when it's too high**. It's stretched near the middle, so the last 0.1 V is easy to see. When you're within 0.05 V the bar turns into a white **ON TARGET** strip and the jig beeps. | Always, unless another screen is up |
| **No module** | `NO MODULE` and your target, e.g. `SET 5.0V` | Nothing on the pogo pins |
| **Target** | White `TARGET` strip and the target in big digits | Press **UP** or **DOWN** once. That first press only *shows* the target, it never changes it |
| **New target** | Same, the strip says `NEW TARGET` | While the target screen is up, **UP / DOWN** change it by 0.1 V (hold to repeat; after 2 s it moves 0.5 V). It saves itself when you press **OK** or after 2.5 s of not touching it (one beep) |
| **Info** | `SET 5.0V`, battery voltage and calibration factor | Short press **OK**. Goes away after 4 s or with another OK |
| **Low battery** | The bottom strip flashes `LOW BATT` (`CHARGE BATT` with no module) | Battery under 3.4 V |
| **Over range** | `OVER 30V` / `TURN POT` / `DOWN` | Output above what the jig can measure |

## Calibrating (do this once per board)
1. Put a module on the pins and set its output to something like 12 V. Hold a multimeter on the output pads.
2. Hold **OK** for 2 seconds. A white `CALIBRATE` strip appears (long beep).
3. Press **UP** / **DOWN** until the big number matches the multimeter (0.01 V per press).
4. Short press **OK** to save (two beeps). A low buzz means it was more than 20 % off and nothing was saved.
5. To undo a bad calibration: in `CAL`, hold **OK** for 2 seconds again (low beep, back to factor 1.000).

## Uploading (Arduino IDE)
1. **Board support:** File > Preferences > "Additional boards manager URLs", add
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`. Then Tools > Board > Boards Manager,
   search "esp32", install **esp32 by Espressif Systems**.
2. **Library:** Tools > Manage Libraries, search **U8g2**, install it (by oliver).
3. Open `BoosterTestJig.ino`. Tools > Board > esp32 > **MakerGO ESP32 C3 SuperMini**.
   Tools > USB CDC On Boot > **Enabled** (so the Serial Monitor works).
4. Plug in the ESP32 by its own USB-C, pick its port under Tools > Port, press Upload.
   If upload doesn't start: hold the BOOT button, tap RESET, let go of BOOT, then Upload again.

## Uploading (Arduino CLI, Windows Git Bash)
```
CLI=/c/Users/hogfa/AppData/Local/Programs/arduino-cli/arduino-cli.exe
$CLI lib install U8g2
$CLI compile --fqbn esp32:esp32:makergo_c3_supermini firmware/BoosterTestJig
$CLI upload  --fqbn esp32:esp32:makergo_c3_supermini -p COM5 firmware/BoosterTestJig   # your COM port
```

## Serial link (115200 baud)
The jig prints one JSON line twice a second, for example
`{"s":1,"ms":6120,"vout":12.004,"raw":11.950,"vbat":3.91,"target":12.00,"cal":1.0045,"mvOut":1086,"mvBat":1955,"present":1,"on":1,"over":0,"mode":"run"}`,
plus event lines such as `{"ev":"ontarget",...}`, `{"ev":"placed",...}` and `{"ev":"btn","b":"ok",...}`.

It also takes text commands, one per line. The PC app ([Jig Studio](../docs/README.md)) uses these, and you can type them
into the Arduino Serial Monitor too:

| Command | What it does |
|---|---|
| `PING` | Replies `{"ok":"PING"}` |
| `INFO` | Firmware name, version and limits |
| `RATE 100` | Status line every 100 ms (20-5000), `RATE 0` stops it |
| `STATUS` | One status line now |
| `TARGET 12.34` | Sets the target (1-27 V, 0.01 V steps). Not saved |
| `SAVE` | Saves the target to flash |
| `CAL 1.0123` | Sets and saves the calibration factor (0.8-1.2) |
| `CALRESET` | Calibration factor back to 1.000 |
| `BEEP 2000 100` | Beeps (Hz, ms) |
| `SCREEN SET` | Shows a screen (`MAIN`, `SET`, `INFO`) for 4 s |
| `SHOT` | Screenshot: the display buffer as hex (72 x 40, stored upside down because the OLED is turned 180 degrees) |
