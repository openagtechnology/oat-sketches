<p align="center">
  <img src="../docs/img/oat-logo.png" alt="Open Agriculture Technology" width="300">
</p>

<p align="center"><em><a href="https://openagriculturetechnology.com/">Open Agriculture Technology</a> is an open collective around one idea:<br>
appropriate technology for growing things: the right tool for the need, the budget, and the environment.</em></p>

<h1 align="center">OAT Cycle Timer</h1>

<p align="center"><strong>A recycling pump timer with one pattern while the grow lights are on and another while they are off, set from your phone.</strong><br>
One sketch in the <a href="../">OAT Sketch Library</a>. It shares the library's setup flow and its core; unlike the
sensor sketches, it sends nothing anywhere.</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-beta_·_flash_from_the_browser-e9c46a" alt="Status: beta, flash from the browser">
  <img src="https://img.shields.io/badge/outputs-relay_·_Tasmota_plug-0969da" alt="Outputs: a relay and a Tasmota smart plug">
  <img src="https://img.shields.io/badge/network-its_own_Wi--Fi_only-6a994e" alt="Network: its own Wi-Fi only">
  <img src="https://img.shields.io/badge/chip-classic_ESP32-555" alt="Chip: classic ESP32">
  <img src="https://img.shields.io/badge/license-Apache--2.0-blue" alt="License: Apache-2.0">
  <a href="https://openagriculturetechnology.com/build/sketches/cycle-timer/"><img src="https://img.shields.io/badge/site-sketch_page-333" alt="Site: sketch page"></a>
</p>

---

**Flash this sketch onto an ESP32 and the board becomes a pump timer with a day
pattern and a night pattern.** "Water 4:00, rest 30:00" while the grow lights are on
and "water 2:00, rest 58:00" while they are off, set to the second from 1 second to 12
hours. A light sensor tells day from night, so there is no clock to set. The board
hosts its own setup page: join its Wi-Fi (`OAT-Timer-…`) and set everything from your
phone, with no app, no account and no home network. The pump switches through a relay
module, a **Tasmota smart plug** on the timer's own network, or both.

```mermaid
flowchart LR
  P["Your phone"] -- "the timer's own Wi-Fi<br>OAT-Timer-XXXXXX" --- GW["ESP32 Gateway<br>(this firmware)"]
  L["Light sensor<br>(photoresistor on GPIO 34)"] --> GW
  GW -- "GPIO 16" --> R["Relay module → pump"]
  GW -- "the same Wi-Fi" --> T["Tasmota smart plug → pump"]
```

**[Flash it from the browser](https://openagriculturetechnology.com/build/sketches/cycle-timer/)**: the
site page installs it over USB via ESP Web Tools (Chrome or Edge), with the wiring
drawing, the setup steps and a printable setup card. Or [build it](#build) with
PlatformIO.

**Status: beta.** The plug's side was tested on our bench with a bench tool; the timer
with the plug inside stays beta until it has passed a bench run. For two towers, their
lights, sensors and readings sent to an endpoint you own, see the
[OAT Tower Controller](../oat-cycle-timer-plus/).

## Set it up

It raises its own network, `OAT-Timer-XXXXXX` (WPA2, password `oatsetup` until you change it,
8 characters minimum), and serves the control page at `http://192.168.4.1`. It never joins a home
network and sends nothing to the internet. If the phone, the page or the Wi-Fi go away, it keeps
timing. A paired smart plug (below) joins this same network; nothing else does.
Forgot the password? Hold BOOT for 5 seconds while it runs and it goes back to `oatsetup`.

## Failure wiring

The relay's coil is off whenever the board is unpowered, booting or dead, so the contact the pump
is wired to decides what a dead board does to it:

| Wired to | A dead board leaves the pump | Use it for |
|---|---|---|
| NC (common + normally closed) | running | towers, NFT, aeroponics: roots dry fast |
| NO (common + normally open) | off | anything that can overfill |

Tell the setup page which one you wired and the timer drives the coil the right way round.
**Check the wiring** runs the pump for 5 seconds so you can see the setting matches the wires.

## A smart plug

The relay keeps switching as before, and a paired plug follows it. Pair from the control page:
**Find plugs** lists open networks nearby, a new plug's `tasmota-…` setup hotspot first, and any
plug already on the timer's network, **Pair** joins that hotspot for a few seconds and hands the plug the timer's network
name and password. The timer's own network is down for those seconds. A Tasmota plug shows that
hotspot after 6 quick presses of its button. On the USB console: `plug find`, then `plug pair <n>`. The plug is then known by
its MAC, and it is set to keep the timer's network as its only one.

The grower chooses what the plug does **if the timer stops talking to it**, and the plug holds the
choice itself:

| Choice | The plug's settings | It does |
|---|---|---|
| Keeps running | `PowerOnState 1`; `Rule1` start-up + watchdog → `Power1 On` | turns the pump on about 2 minutes after the timer goes quiet, and after a power cut |
| Stops | `PowerOnState 0`; `Rule1` → `Power1 Off`; `PulseTime1` = the longest watering + 2 min | turns the pump off about 2 minutes after the timer goes quiet or a power cut, and never lets one watering run past the cap |

Both also get `WifiConfig 4` (keep retrying the timer's network, never open a setup hotspot) and
`SetOption0 0` (don't save the on/off state: the power-up state decides, and a save at every switch
would wear the plug's flash). Every switch and every 30-second check-in restarts the watchdog
(`RuleTimer1 120`); every second check-in reads the plug's state and puts it right if it differs.

**The limit:** a plug that dies opens, so the pump stops whatever you chose. Only the relay wired to
NC keeps a pump running through every failure.

Bench, 2026-12-12, on Martin Jerry V06 plugs (Tasmota 12.1.0, ESP8285; no power metering, and no
UL or ETL claim we could find): watchdog both ways, power pull both ways, 15 minutes without the
network (no hotspot, back 5 s after it returned), pairing a plug straight from the box in about
9 s. Those were run with a bench tool; **the timer with the plug inside is beta until it has
passed a bench run.** Shelly plugs are not supported yet.

The plug code is `lib/oat_control` (`oat_plug.h`); the radio pieces it needs (devices on the
node's network, a scan, a short visit to another network, a warning before the password changes)
are in `lib/oat_node_core`.

## Wiring (classic ESP32)

| Part | ESP32 | Note |
|---|---|---|
| Relay module IN | GPIO 16 | The IBC board's relay 1. Most modules switch on with a LOW (a setting) |
| Photoresistor + 10 kΩ resistor | GPIO 34 | 10 kΩ from 3V3 to GPIO 34, photoresistor from GPIO 34 to GND, so bright light reads low. ADC1 only (32–39): ADC2 is unusable with Wi-Fi on. Optional: without it the lights-on pattern runs all the time |

The ESP32 never touches wall power. The relay module's screw terminals can: if you put line voltage
on them, unplug the pump and the board every time you work on the wiring. A low-voltage pump or a
relay box with a low-voltage input keeps wall power off the module altogether. Strapping pins (0, 2, 5, 12, 15) are refused for the relay because they
change level while the board boots and would click it at every power-up.

## Build

```
./docker-build.sh            # compile in Docker, no host PlatformIO needed
pio run -e esp32             # or with PlatformIO installed
```

Files: `oat_cycle_timer.ino` (the timer), `timer_page.h` (the control page; kept out of the
`.ino` because the Arduino builder reads JavaScript inside a raw string as C and emits bogus
prototypes). Everything else (network, password, setup page, USB console) is `lib/oat_node_core`
in standalone mode; the smart plug is `lib/oat_control`.

## FAQ

**Does it need Wi-Fi at home or the internet?**
No. It makes its own network, and only your phone and a paired smart plug join it. There
is no cloud and no account. If the phone, the page or the Wi-Fi go away, it keeps timing.

**Can it send readings to the Test Endpoint?**
No. The Cycle Timer pushes nothing. The library's sensor sketches send to the
[Test Endpoint](https://iot-test.openagriculturetechnology.com/) or an endpoint you own,
and so does the [OAT Tower Controller](../oat-cycle-timer-plus/).

**Should a tower pump fail on or fail off?**
On, for towers, NFT and aeroponics, where roots dry out within minutes: wire the pump to the
relay's NC contact. Off for anything that can overfill: wire it to NO.

**What happened to the relay-only 1.0.0?**
It is retired. 1.1.0 does everything it did, and installing 1.1.0 over it keeps its
patterns and settings.

**Why is 1.1.0 newer than 2.0.2?**
2.0.x was the timer's working number while the smart plug was added. 1.1.0 is the same code
under the product's own number, now that the two-tower version is its own product.

## Changelog

**1.1.0 (December 2026).** The OAT Cycle Timer: the 2.0.2 code under the product's own
number, with a relay, a smart plug or both. Built on the library's current shared core. Its
page and the installer say OAT Cycle Timer. The relay-only 1.0.0 is retired; this does
everything it did, and settings carry over from 1.0.0 and 2.0.x.

**2.0.2 (December 2026).** The console lists plugs by number (`plug find`) and pairs by
number or name (`plug pair`).

**2.0.1 (December 2026).** Find plugs lists every open network, `tasmota-…` first; pairing
still proves the other end is a Tasmota plug.

**2.0.0 (December 2026).** A Tasmota smart plug as a second output, paired from the page,
with the failure state chosen by the grower and held by the plug. Console `plug` and
`plug forget`.

**1.0.0 (October 2026), first release.** The relay timer: a day pattern and a night
pattern, told apart by a light sensor.

Made by people working with AI: the design and the bench work are ours, and the code was
written with Claude.

---
*Code: Apache-2.0 · Docs: CC BY 4.0 · An [OAT](https://openagriculturetechnology.com/) sketch, an OpenCDC initiative.*
