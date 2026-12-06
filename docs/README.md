# Jig Studio

The PC app for the Booster Test Jig. It's one web page (`index.html`) that talks to the jig over USB with
Web Serial, so there is nothing to install. It needs **Chrome or Edge** (Firefox and Safari have no Web Serial).

## Start it
1. Plug the jig's ESP32 into the PC by USB. It needs firmware 1.1.0 or newer (see `firmware/README.md`).
2. Double-click `docs/index.html` so it opens in Chrome or Edge.
3. Press **Connect jig**, pick the ESP32 port (it shows up as "USB JTAG/serial debug unit" or similar), press Connect.
   Close the Arduino Serial Monitor first: only one program can use the port at a time.

No jig handy? Press **Demo mode**. A simulated jig speaks the same protocol: drag the virtual pot (or use the arrow keys)
and press **M** to put a module on or take it off.

## What's in it
| Tab | Key | What it's for |
|---|---|---|
| Live | 1 | Big readout, a dial zoomed in around your target with the tolerance band, a live trace, and ripple / noise stats. Set or save the jig's target, with presets. |
| Batch run | 2 | Tune a stack of modules. Set the module type, target, tolerance, ripple limit and quantity, then just place, tune, lift. Each unit is recorded automatically once it's held steady on target (or when you press OK on the jig / Space). |
| Reports | 3 | Every batch with yield, mean error, spread, average tune time, an error histogram and the unit list. Export CSV or JSON, or print a report with a sheet of labels for the passed modules. |
| Calibrate | 4 | Type in your multimeter reading and the app works out the factor and saves it on the jig. Also shows the jig's health (battery, ADC readings, firmware). |
| Console | 5 | Raw serial traffic and a box to type commands. |

Batch keys: **Space** records the current unit, **F** marks it as a dud (fails it), **U** undoes the last one.

Batches are kept in the browser's storage on this PC, so they survive closing the page. A batch that was running when
the page closed carries on when you reopen it. Export the ones you want to keep.

## Pass / fail rules
A unit passes when its average output over the last second is within the tolerance of the target, the ripple
(peak to peak over that second) is under the limit, and the reading isn't over range.
"Tune time" is from placing the module to recording it.

## Hosting
The page also works from GitHub Pages (Settings > Pages > branch `main`, folder `/docs`), which would give it a
fixed web address. Web Serial needs https or a local file, which both of those are.
