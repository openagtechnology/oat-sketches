// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
/* =============================================================================
   oat_control / oat_plug — a smart plug as an output (the "network plug")
   -----------------------------------------------------------------------------
   The board does the thinking; a listed plug does the switching, so nothing the
   grower handles carries wall power. The plug joins the node's OWN network and no
   other (a second saved network takes it away for good: bench 2026-12-12).

   The safe state lives IN THE PLUG, so it holds when the board, its power or the
   Wi-Fi is gone. Written once by setup():
     PowerOnState   the chosen state after a power cut
     Rule1          ON System#Init (3 s after boot, before Wi-Fi) start the watchdog;
                    ON Rules#Timer=1 go to the chosen state
     RuleTimer1     the watchdog: every command restarts it; silence trips it
     PulseTime1     "stops" only: the longest a watering can last, a hard cap the plug
                    keeps on its own (Mark: "I love the PulseTime feature")
     SetOption0 0   don't save the on/off state: PowerOnState decides after a power
                    cut, and a save at every switch would wear the plug's flash
     WifiConfig 4   keep retrying our network; never open a setup hotspot
   PulseTime and the rest are flash settings: write them when they CHANGE, never per
   watering. RuleTimer is RAM.

   Tasmota first: proven on Martin Jerry V06 plugs (ESP8285, Tasmota 12.1.0). Shelly
   (RPC + toggle_after) is a later kind behind the same calls.
   ============================================================================= */
#pragma once
#include <Arduino.h>

namespace oatctl {

static const uint32_t PLUG_WATCHDOG_S = 120;   // silence this long = the plug goes to its safe state
static const uint32_t PLUG_BEAT_MS    = 30000; // how often the board checks in

struct PlugReply { int code; uint32_t ms; String body; };

// One Tasmota command over HTTP (/cm?cmnd=). code 200 = the plug answered.
PlugReply tasmota(uint32_t ip, const String& cmd, uint16_t timeoutMs = 2500);

// The commands, built in one place so the sketch never spells Tasmota.
String tasmotaSetup(bool failOn, uint32_t longestRunS);       // one Backlog, written once
String tasmotaSwitch(bool on);                                  // switch + restart the watchdog
String tasmotaBeat();                                           // restart the watchdog only
String tasmotaJoin(const String& ssid, const String& key);     // both Wi-Fi slots = our network

// A LIGHTS plug (0.2.0, Cycle Timer 3). The schedule lives in the plug too, as two
// Tasmota timers, so the lights keep it if the board goes quiet. What the plug does
// when the watchdog trips is the grower's choice:
//   LIGHT_KEEP  keep the schedule (its own timers carry on)
//   LIGHT_ON    lights on, timers off
//   LIGHT_OFF   lights off, timers off
// After the plug's OWN power cut it has no clock until the board sends one, so its
// power-up state is: on for LIGHT_ON, off otherwise (off is the photoperiod-safe one).
enum LightFail : uint8_t { LIGHT_KEEP = 0, LIGHT_ON = 1, LIGHT_OFF = 2 };
String tasmotaLightSetup(uint8_t fail, bool sched, uint16_t onMin, uint16_t offMin);  // one Backlog
String tasmotaLightRule(uint8_t fail);          // Rule1, sent ALONE: its action may hold a Backlog of its own
String tasmotaClock(int tzMinutes, uint32_t epochUtc);   // the plug's zone and UTC time (Time <epoch> turns its NTP off)

// PulseTime's encoding: 1-111 = tenths of a second, 112+ = seconds + 100 (max 64900).
uint16_t pulseTimeValue(uint32_t seconds);

// Reading replies.
int  powerFrom(const String& body);                    // 1 on, 0 off, -1 not a Power reply
bool macFrom(const String& body, uint8_t mac[6]);      // "Mac":"24:62:AB:5A:03:56" in Status 5
bool ssidsFrom(const String& body, String& s1, String& s2);   // {"SSId1":"..","SSId2":".."}
bool looksTasmota(const String& statusBody);           // a Status reply

String macStr(const uint8_t m[6]);
bool   macParse(const String& s, uint8_t m[6]);
bool   keyFitsBacklog(const String& key);              // Backlog splits on ';'

}  // namespace oatctl
