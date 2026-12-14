<p align="center">
  <img src="../docs/img/oat-logo.png" alt="Open Agriculture Technology" width="300">
</p>

<p align="center"><em><a href="https://openagriculturetechnology.com/">Open Agriculture Technology</a> is an open collective around one idea:<br>
appropriate technology for growing things: the right tool for the need, the budget, and the environment.</em></p>

<h1 align="center">OAT Tower Controller</h1>

<p align="center"><strong>Two towers, their pumps and their lights, on one small board and up to four smart plugs.</strong><br>
One sketch in the <a href="../">OAT Sketch Library</a>. They all share one setup flow and push the same open
<a href="https://openagriculturetechnology.com/standard/">oat-ods</a> format to an endpoint you own.</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-beta_·_flash_from_the_browser-e9c46a" alt="Status: beta, flash from the browser">
  <img src="https://img.shields.io/badge/outputs-relay_·_Tasmota_plugs-0969da" alt="Outputs: a relay and Tasmota smart plugs">
  <img src="https://img.shields.io/badge/chip-classic_ESP32-555" alt="Chip: classic ESP32">
  <img src="https://img.shields.io/badge/schema-oat--ods%2F0.3-6a994e" alt="Schema: oat-ods/0.3">
  <img src="https://img.shields.io/badge/license-Apache--2.0-blue" alt="License: Apache-2.0 (the Bluetooth image: GPL, see below)">
  <a href="https://openagriculturetechnology.com/build/sketches/tower-controller/"><img src="https://img.shields.io/badge/site-sketch_page-333" alt="Site: sketch page"></a>
</p>

---

**Flash this sketch onto an ESP32 and the board becomes a watering and lights
controller for two towers.** The controller hosts its own setup page: join its Wi-Fi
(`OAT-Timer3-…`) and set everything in your browser, with no app, no account and
no code editing. Each tower gets day and night watering patterns, lights on a
time-of-day schedule ("on 6:00, off 22:00") and a float in its reservoir. The
switching is done by a relay module on the board or by **Tasmota smart plugs** that
join the controller's own network, so the board itself never carries wall power. The
timer also joins your farm's Wi-Fi, takes the time from the internet and pushes its
readings as **oat-ods** to an endpoint you own. A live
[Test Endpoint](https://iot-test.openagriculturetechnology.com/) is ready to
catch your first reading ([Set it up](#set-it-up), step 5).

```mermaid
flowchart LR
  P["Up to 4 Tasmota plugs<br>T1 pump · T1 lights<br>T2 pump · T2 lights"] -- "the controller's own<br>Wi-Fi network" --- GW["ESP32 Gateway<br>(this firmware)"]
  S["Light sensor · floats<br>DS18B20 · SHT-30 · SCD40/41<br>Bluetooth sensors (BLE image)"] --> GW
  GW -- "the farm's Wi-Fi:<br>oat-ods over webhook or MQTT" --> E["YOUR endpoint<br>on your LAN or your cloud"]
```

It grows from the [OAT Cycle Timer](https://openagriculturetechnology.com/build/sketches/cycle-timer/)
(one tower, one relay or plug, day and night told apart by a light sensor) and adds
the second tower, the lights, the sensors and the farm's network. It was published
first as Cycle Timer 3.0, which is why its firmware counts on from 3.0.

**[Flash it from the browser](https://openagriculturetechnology.com/build/sketches/tower-controller/)**: the
site page installs either image over USB via ESP Web Tools (Chrome or Edge), with the
wiring drawing, the setup steps and a printable setup card. Or [build it](#build) with
PlatformIO.

**Status: beta.** It has run on our bench with one tower, a pump plug and a lights
plug, a Bluetooth sensor, and both networks at once (see [Bench status](#bench-status)).

## What it does

- **Two towers.** Each has day and night watering patterns ("water 4 minutes every
  30"), a lights schedule by time of day, and one float. Tower 2 is off until "A
  second tower" is ticked. Presets on each tower fill in common patterns: day 4 on /
  30 off with night 2 on / 58 off; day 10 / 50 with night 10 / 170; 5 / 45 and
  3 / 12 day and night.
- **Day and night** come from the tower's lights schedule once the clock is set, and
  from the light sensor otherwise. With a schedule, the light sensor becomes the
  **proof**: if the lights were told on and the sensor sees dark for 3 minutes, the
  page and the log say so (a dead fixture, a tripped plug or a failed driver).
- **Four plug roles:** Tower 1 pump, Tower 1 lights, Tower 2 pump, Tower 2 lights.
  The plugs take turns, one request at a time, so the page stays responsive.
  - A **pump plug** is set to keep running or to stop if the controller goes quiet. The
    plug holds that choice itself, with a watchdog, its power-up state and, for
    "stops", the longest a watering may last.
  - A **lights plug** holds the schedule as two of its own timers, with a clock the
    timer sends it (hourly, and when daylight saving moves the hour). If the controller
    goes quiet, the lights **keep the schedule** (the default), or go **on**, or
    **off**. After its own power cut a lights plug has no clock until the controller
    sends one, so it powers up **on** for "on" and **off** otherwise.
- **Floats** report "check the water" and never stop a pump. A float is read only
  after its tower's pump has rested 2 minutes, with 30 seconds of agreement, because
  a running pump pulls the level down.
- **CO2 (SCD40/41).** Self-calibration is off by default, since a grow room is not
  fresh air; "Calibrate CO2 in fresh air" sets it against 420 ppm after 3 minutes
  outdoors. Only CO2 is reported: the sensor's own temperature is warmed by its
  electronics (ours read 78 °F beside room sensors at 68 to 72 °F).
- **The clock.** Internet time on the farm's Wi-Fi. The page sends your phone's time
  zone (with "Keep standard time all year" as an option), and the phone's time when
  the board has none, which covers a power cut that takes the internet down too.
- **The Bluetooth image** also hears up to four Bluetooth sensors (Govee-class),
  chosen by address at setup. Everything else in the room is dropped before it is
  decoded.

## Wiring

| Part | ESP32 pin | Notes |
|---|---|---|
| Relay module IN (tower 1 pump) | **GPIO 16** | not needed when tower 1's pump is a plug |
| Light sensor | **GPIO 34** | ADC1 only (ADC2 is unusable while Wi-Fi is on) |
| SHT-30, SCD40/41 | **SDA 21 · SCL 22** | I²C, both on one bus |
| Tower 2 relay, DS18B20, float 1, float 2 | settings | off until set on the setup page |

Strapping pins are refused for relays (they change level while the board boots, so
the relay would click at every power-up). A float sits between its pin and GND and is
read through the pin's internal pull-up, so it needs a pin that has one: 25, 26, 27,
32 or 33 (34 to 39 have none and are refused), and "Low water when the float switch is" says which way
round yours closes.

**Plugs.** Tasmota plugs, proven on our bench with Martin Jerry V06 plugs running
Tasmota 12.1.0. A plug waiting to be paired shows an open Wi-Fi network named
`tasmota-` and some letters (press its button 6 times quickly to put it in that
mode). On the controller's page, **Find plugs**, pick what the plug is for, then **Pair**:
the controller hands it the password of its own network and the plug joins it, usually
within 20 to 40 seconds.

## Set it up

1. **Flash it from the browser** at the
   [sketch's site page](https://openagriculturetechnology.com/build/sketches/tower-controller/)
   (Chrome or Edge, ESP Web Tools), or build it yourself ([Build](#build), below).
2. Join the controller's own Wi-Fi, `OAT-Timer3-XXXXXX`, password `oatsetup` until you
   change it, and open `192.168.4.1`. That network stays up: the plugs live on it.
3. On **Setup**, give it your farm's Wi-Fi and an endpoint (webhook URL or MQTT).
4. On the controller's page, set each tower's patterns and lights schedule, then pair the
   plugs.
5. **Watch it land.** Point the controller at the live
   [Open Agriculture Technology Test Endpoint](https://iot-test.openagriculturetechnology.com/):
   enter `https://iot-test.openagriculturetechnology.com/ingest` as the endpoint
   URL, then open the console and pick your farm (the gateway name you set at
   setup). Your controller, its towers and its sensors are there, live. No account, no
   registration. It's a proof-of-life bench (readings are kept about an hour): prove
   your chain works, then point the controller at an endpoint you keep.

## What it reports

| Stream id | Measurements |
|---|---|
| `<device id>` ("Timer light sensor") | `light_level` % |
| `<device id>:tower1`, `:tower2` ("Tower 1", "Tower 2") | `pump`, `lights` (with a schedule), `water_low` (once judged): state 0/1 |
| `ds18b20:<rom>` | `temperature` |
| `sht30:<serial>` | `temperature`, `humidity` |
| `scd4x:<serial>` | `co2` |
| `<Bluetooth address>` (BLE image) | what the sensor broadcasts: temperature, humidity, battery |

This is [**oat-ods**](https://openagriculturetechnology.com/standard/); the full
contract lives in the
[developer reference](https://openagriculturetechnology.com/standard/reference/).

## The parts that matter

- **The safe state lives in the plug.** A pump plug's watchdog, power-up state and
  longest watering are written into the plug, so they hold when the board, its power
  or the Wi-Fi is gone. They are written when you change them, never per watering,
  to spare the plug's flash.
- **A lights plug carries its own schedule.** The controller is not needed to turn the
  lights on at 6:00; it sends the schedule and the clock, and the plug does the rest.
- **Two networks at once.** The controller joins the farm's Wi-Fi and keeps its own up
  for the plugs. When it joins the farm's network the radio moves to that channel,
  and the plugs follow it.
- **An update keeps your settings.** The installer manifests write around the
  settings area, so a new version keeps the Wi-Fi, the plugs, the tower settings and
  the Bluetooth list.
- **It says why.** The Status page says whether the tower settings loaded at start
  and whether each save read back the same; a memory watch keeps each new low point
  of free memory with what the controller did in the 30 seconds before it.

## Console

Over USB at 115200: `run|stop|check|resume [2]` · `pause <min> [2]` · `plug` ·
`plug find` · `plug pair <n|name> <1-4>` · `plug fail <1-4> <run|stop|keep|on|off>` ·
`plug forget <1-4>` · `tz [<POSIX TZ>|-]` · `co2` · `co2 cal [ppm]` · `mem` · BLE
image: `ble` · `ble find` · `ble use <MAC,MAC>`.

## Bench status

| | |
|---|---|
| Run on our bench (firmware 3.0.6 and 3.0.7, December 2026; 3.0.8 changes only the name) | one tower; a pump plug and a lights plug paired and switching; one Govee Bluetooth sensor; the farm's Wi-Fi and the controller's own network at once, with pushes reaching the endpoint (398 sent, none failed, over seven hours); restarts and two updates keeping every setting; 3.0.7's float-pin check refusing GPIO 34 |
| Not yet run on our bench | tower 2; four plugs at once; a lights plug keeping its schedule with the controller unplugged; the floats; DS18B20, SHT-30 and CO2 |

Prove the rest on your bench, and tell us what you find.

## Files

| File | What it is |
|---|---|
| `oat_cycle_timer_plus.ino` | The firmware source (Arduino / ESP32). |
| `timer_page.h` | The controller's page (HTML and JavaScript), beside the sketch. |
| `platformio.ini` | Build config. Two envs: `esp32` and `esp32-ble`. Pinned libs. |
| `merge_bin.py` | Post-build hook: one merged factory image per env in `out/`. |
| `make_manifest.py` | The browser-installer manifests, in two parts around the settings area. |
| `build.sh` | Builds, then copies images, manifests and source downloads to an assets folder. |
| `docker-build.sh` | The same compile with no host toolchain (Docker + PlatformIO). |
| `NOTICE` | The Bluetooth image's GPL terms. |

It links three shared libraries: [`../lib/oat_node_core/`](../lib/oat_node_core/)
(setup page, Wi-Fi, push engine), [`../lib/oat_control/`](../lib/oat_control/) (the
smart-plug output) and, in the BLE image, [`../lib/oat_ble/`](../lib/oat_ble/).

## Build

**You don't need this section to use the controller**: it flashes from the browser on
[its site page](https://openagriculturetechnology.com/build/sketches/tower-controller/).
Building it yourself:

```bash
pipx install platformio        # or: pip install --user platformio
pio run                        # both images: out/firmware-esp32.bin, out/firmware-esp32-ble.bin
```

No host toolchain?

```bash
./docker-build.sh              # compile in Docker
SKIP_BUILD=1 ./build.sh        # then the asset steps
```

Flash `out/firmware-esp32.bin` (or `-ble`) at offset 0 with esptool, or run
`pio run -e esp32 -t upload`.

## Licensing

The source is Apache-2.0. The `esp32` image links nothing else and stays Apache-2.0.
The `esp32-ble` image links Theengs Decoder (GPL-3.0) through `lib/oat_ble`, so a
**built BLE image** is distributed under GPL-3.0-or-later; see [`NOTICE`](NOTICE).

## FAQ

**Do I need smart plugs?**
No. Tower 1's pump can run from a relay module on GPIO 16, and tower 2 can have a
relay of its own. Plugs add the lights, keep wall power away from the board, and
hold their safe state when the controller is gone.

**What happens if the controller loses power?**
Each plug does what you chose for it. A pump plug keeps running or stops; a lights
plug keeps the schedule, or goes on, or goes off. The controller is not needed for any of
those.

**Why does a float only say "check the water"?**
A running pump pulls the reservoir level down, so a float can read low while
everything is fine. The controller reads it only after the pump has rested 2 minutes and
reports it; it never stops a pump on a float.

**Why is the CO2 sensor's temperature not reported?**
The SCD40/41 warms itself. Ours read 78 °F beside room sensors at 68 to 72 °F. Use an
SHT-30 or a Bluetooth sensor for the air temperature.

**More than two towers?**
Use more boards, one per pair of towers, or drive several pumps from one plug through
a contactor.

## Changelog

**3.0.8 (December 2026).** Named OAT Tower Controller; it was published as Cycle
Timer 3.0. The control page, the Status page and the installer say so. The board's own network
keeps its `OAT-Timer3` name, so plugs already paired stay joined. Nothing else changed.

**3.0.7 (December 2026).** A float pin must have a pull-up: GPIO 34 to 39, which are
input-only with none, are refused for the floats with the reason, and a saved one is
turned off at start. A float there read at random. Nothing else changed from 3.0.6.

**3.0.6 (December 2026), the first public release.** Pairing a plug no longer strands
the controller's page: page requests give up after a few seconds and reconnect, Pair says
what is happening and counts the seconds, and the controller joins the plug on the channel
its scan saw (core 1.5.3). Four chosen Bluetooth sensors are kept across a restart
(at four, the saved list outgrew the buffer that read it). The Status page says
whether the tower settings loaded at start and whether each save read back. A memory
watch keeps each new low point with what led to it. Pattern presets on each tower;
the controller labels its own streams ("Tower 1", "Tower 2", "Timer light sensor").

**3.0.0 (December 2026), first build**, from the 2.0 timer: two towers, four plug
roles, lights by time of day, lights plugs that keep the schedule, sensors (DS18B20,
SHT-30, SCD4x, floats), the farm's Wi-Fi with internet time and the phone's time
zone, oat-ods pushes, a Bluetooth image.

Made by people working with AI: the design was set on our bench, and the code was
written with Claude.

---
*Code: Apache-2.0 · Docs: CC BY 4.0 · An [OAT](https://openagriculturetechnology.com/) sketch, an OpenCDC initiative.*
