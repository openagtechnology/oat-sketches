<p align="center">
  <img src="../docs/img/oat-logo.png" alt="Open Agriculture Technology" width="300">
</p>

<p align="center"><em><a href="https://openagriculturetechnology.com/">Open Agriculture Technology</a> is an open collective around one idea:<br>
appropriate technology for growing things: the right tool for the need, the budget, and the environment.</em></p>

<h1 align="center">OAT Night Eyes</h1>

<p align="center"><strong>Two pixel LEDs become a pair of glowing eyes, run from your phone. Garden Guard turns them into a red predator-eye light for the garden.</strong><br>
One sketch in the <a href="../">OAT Sketch Library</a>. It shares the library's setup flow and its core; unlike the
sensor sketches, it sends nothing anywhere.</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-beta_·_flash_from_the_browser-e9c46a" alt="Status: beta, flash from the browser">
  <img src="https://img.shields.io/badge/outputs-pixel_LEDs-0969da" alt="Outputs: pixel LEDs">
  <img src="https://img.shields.io/badge/network-its_own_Wi--Fi_only-6a994e" alt="Network: its own Wi-Fi only">
  <img src="https://img.shields.io/badge/chip-classic_ESP32-555" alt="Chip: classic ESP32">
  <img src="https://img.shields.io/badge/license-Apache--2.0-blue" alt="License: Apache-2.0">
  <a href="https://openagriculturetechnology.com/build/sketches/night-eyes/"><img src="https://img.shields.io/badge/site-sketch_page-333" alt="Site: sketch page"></a>
</p>

---

**Flash this sketch onto an ESP32 and two pixel LEDs become a pair of eyes that
blink, wink, breathe, flare and vanish.** The board hosts its own setup page: it
raises its own Wi-Fi network (`OAT-Eyes-XXXXXX`), you join it from your phone, and
the control page opens at `http://192.168.4.1`. No app, no account, no home network.
Up to four pairs run on one data wire, each living its own life. An optional motion
sensor keeps them dark until someone walks by, and an optional photoresistor wakes
them at dusk.

```mermaid
flowchart LR
  P["Your phone"] -- "the board's own Wi-Fi<br>OAT-Eyes-XXXXXX" --- GW["ESP32 Gateway<br>(this firmware)"]
  S["Motion sensor · photoresistor<br>(both optional)"] --> GW
  GW -- "one data wire, GPIO 23" --> E["Up to 4 pairs of eyes<br>5 mm pixel LEDs"]
```

**[Flash it from the browser](https://openagriculturetechnology.com/build/sketches/night-eyes/)**: the
site page installs it over USB via ESP Web Tools (Chrome or Edge), with the wiring
drawing, the setup steps and a printable setup card. Or [build it](#build) with
PlatformIO.

**Status: beta.** It compiles and runs on the same shared core as every other sketch
in the library, and stays beta until a pair of eyes has blinked on our bench.

## What it does

- **Blinks and winks** at uneven gaps, with the odd double blink. The lids close fast
  and open slower, like a real eye.
- **Moods:** a slow breath, a ghostly flicker, a demon's flare.
- **Vanishing:** a pair fades out, stays gone for a few seconds, and fades back. With
  two or more pairs they vanish separately, so the eyes seem to move.
- **Up to four pairs** on the same wire, each blinking and vanishing on its own schedule.
- **Motion and dusk:** the motion sensor can keep the eyes dark until someone comes;
  the light sensor can wake them at dusk.
- **A visitor count:** how many came tonight, and when, in your phone's own clock.

### Characters

A character is a color, a mood and a way of blinking. Pick one and every pair takes it on.

| Character | Looks like | Behavior |
|---|---|---|
| Wolf | amber | Steady, slow breath, blinks every few seconds, now and then twice |
| Demon | red | Flares to a hot glow on its own every half minute or so |
| Cat | yellow-green | The slow cat blink: lids down, a long pause, lids up |
| Ghost | pale blue | Flickers and drops out, rarely blinks |
| Owl | wide amber | Often closes one eye, then the other |
| Toxic | green | Quick breath, twitchy blinks, lots of doubles |
| Garden Guard | red | Short flashes at uneven gaps, a volley on motion |
| Custom | any color | Your color, your mood, and a blink rate from never to constantly |

A new character is one row in the table near the top of `oat_night_eyes.ino`: name,
color, mood, blink timing, wink and double-blink chances, breathing speed. Add a row
and it appears on the page.

## Wiring

Classic ESP32 dev board. Power off while you wire.

| Part | ESP32 | Note |
|---|---|---|
| First eye DIN, through 470 Ω | GPIO 23 | DOUT → next eye's DIN: left, right, left, right |
| Every eye VDD / GND | 5V / GND | USB supply; two eyes draw about 120 mA at full white |
| PIR motion OUT (optional) | GPIO 32 | AM312 at 3.3 V, or HC-SR501 at 5 V (its output is 3.3 V) |
| Photoresistor + 10 kΩ resistor (optional) | GPIO 34 | 10 kΩ from 3V3 to GPIO 34, photoresistor from GPIO 34 to GND, so bright light reads low. ADC1 pins only (32 to 39): ADC2 cannot be read while Wi-Fi is on |

5 mm PL9823 pixels take colors in RGB order; WS2812D and WS2812B take GRB. The control
page's **Color check** lights every eye pure red for 3 s: if they show green, set color
order to `grb`. A PL9823 wants about 3.5 V for a data "high" and the ESP32 gives 3.3;
it nearly always works. If an eye flickers or ignores commands, a 1N4001 in the eyes'
5 V line runs them at about 4.3 V and lowers that bar to about 3.0 V.

The old IBC board, versions 1.01 and 1.02, already has the pixel pin on GPIO 23 with
its 470 Ω resistor, and a photoresistor on GPIO 34 (version 1.00 has the pixel on 15).

## Set it up

| | |
|---|---|
| Network | `OAT-Eyes-XXXXXX` (the last six are the board's own) |
| Password | `oatsetup`, until you change it (8 characters minimum) |
| Control page | `http://192.168.4.1` |
| Forgot the password | Hold the board's BOOT button for 5 seconds while it runs |

The control page picks the character, brightness, when the eyes run and what the
motion sensor does. Settings (pins, pairs, color order, the light sensor's direction)
are at `/setup`.

**When.** Always, Dusk to dawn, or From dusk for a few hours (one to twelve). Dusk comes
from the light sensor, not a clock. "It's dusk now, use this light" sets the threshold
to the light you are standing in. The light has to stay past the line for thirty
seconds, so a flashlight or headlights never wake the eyes or put them to sleep.

**Motion.** Ignore it; count visitors only; or stay dark until someone comes, then open
for five seconds to five minutes after the last movement. "Stare harder" opens the eyes
at half brightness and climbs to full over about eight seconds. A PIR settles for up to
a minute after power-on: the eyes ignore it for the first twenty seconds.

**Visitors.** Motion after thirty quiet seconds is a new visitor. The page shows how
many tonight and since you last reset, with the time of each in your phone's clock.

## Garden Guard

Many nocturnal animals, deer, raccoons and foxes among them, are wary of a pair of eyes
that seems to be watching. Garden Guard flashes red at uneven gaps (under a second to
nearly three, the occasional double), runs dusk to dawn with the light sensor, fires a
volley from every pair when the motion sensor trips, and counts visits.

Flashing lights are a widely used nonlethal deterrent, and the evidence for them is
mixed: they tend to work best at first and fade as animals learn the light never does
anything. Uneven timing, a motion burst and moving the eyes every few days all slow
that learning. Treat it as one layer next to a fence or netting, and let the visitor
count tell you whether it is working.

## What it does not do

It does not join a home network and sends nothing anywhere. It keeps no clock: visitor
times are worked out on your phone from "this many seconds ago". The visitor count lives
in memory and starts again after a power cut. Settings are saved a few seconds after the
last change and survive a power cut and a new install; tick **Erase device** in the
installer to wipe everything, the Wi-Fi password included.

## Console

USB serial at 115200. Besides the shared core's commands (`help`, `status`, `set`,
`reboot`, …) Night Eyes adds: `blink`, `wink`, `vanish`, `flare` (Garden Guard: a
volley), `motion` (pretend someone walked by), `test` (color check), `mode auto|on|off`,
and `char <name>`.

## Files

| File | What it is |
|---|---|
| `oat_night_eyes.ino` | The eyes: characters, blinking, motion, dusk, visitors |
| `eyes_page.h` | The control page (HTML and JavaScript). Kept out of the `.ino` because the Arduino builder reads JavaScript inside a raw string as C and emits bogus prototypes |
| `platformio.ini` | One environment, `esp32` (classic ESP32) |
| `build.sh`, `docker-build.sh`, `merge_bin.py`, `make_manifest.py` | Build in Docker, merge the image, write the browser-flasher manifest |

Everything else (network, password, setup page, USB console) is
[`lib/oat_node_core`](../lib/oat_node_core/) in standalone mode.

## Build

```
./docker-build.sh            # compile in Docker, no host PlatformIO needed
pio run -e esp32             # or with PlatformIO installed
```

The Arduino IDE needs `oat_night_eyes.ino` and `eyes_page.h` side by side in one folder
named `oat_night_eyes`, plus the shared libraries in [`lib/`](../lib/) and Adafruit NeoPixel.

## Licensing

The source is Apache-2.0. A built image links Adafruit NeoPixel (LGPL-3.0). The exact source
of each published image is the project zip on its
[site page](https://openagriculturetechnology.com/build/sketches/night-eyes/), so the
library can be replaced and the image rebuilt. See the root [`NOTICE`](../NOTICE).

## FAQ

**Does it need Wi-Fi at home?**
No. It makes its own network and never joins another. There is no cloud and no account.

**Can it send readings to the Test Endpoint?**
No. Night Eyes pushes nothing. The library's sensor sketches send to the
[Test Endpoint](https://iot-test.openagriculturetechnology.com/) or an endpoint you own;
this one stays on its own network.

**The eyes show green when they should be red.**
Your pixels take GRB. Set color order to `grb` in Settings, or run the Color check.

**There is a lit LED on the board that gives the prop away.**
Since 1.0.1 the blue LED on GPIO 2 is held off. A red power LED is wired straight to
the supply on many boards and no firmware can turn it off: cover it with tape or face
it away.

**Can I build and sell these?**
Yes. Build a batch for a school, a haunted trail or a garden club, and sell or give them
away. That is the point.

## Changelog

**1.0.1 (October 2026).** The blue LED on GPIO 2 is held off unless the eyes or the
motion sensor use that pin, so the board shows no light of its own in the dark.

**1.0.0 (October 2026), first release.** Up to four pairs of eyes on one data wire;
blink, wink, breathe, flare and vanish; eight characters including Garden Guard; motion
and dusk wake; a visitor count; a color check; standalone on its own Wi-Fi.

Made by people working with AI: the design and the board came from our bench, and the
code was written with Claude.

---
*Code: Apache-2.0 · Docs: CC BY 4.0 · An [OAT](https://openagriculturetechnology.com/) sketch, an OpenCDC initiative.*
