// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
#include "oat_plug.h"
#include <HTTPClient.h>
#include <IPAddress.h>

namespace oatctl {

static String urlenc(const String& s) {
  static const char* hex = "0123456789ABCDEF";
  String o; o.reserve(s.length() * 2);
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }      // ';' and '#' MUST go encoded
  }
  return o;
}

PlugReply tasmota(uint32_t ip, const String& cmd, uint16_t timeoutMs) {
  PlugReply r{0, 0, ""};
  HTTPClient http;
  unsigned long t = millis();
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  if (!http.begin("http://" + IPAddress(ip).toString() + "/cm?cmnd=" + urlenc(cmd))) { r.code = -100; return r; }
  r.code = http.GET();
  if (r.code > 0) r.body = http.getString();
  http.end();
  r.ms = millis() - t;
  if (r.body.length() > 1200) r.body = r.body.substring(0, 1200);
  return r;
}

uint16_t pulseTimeValue(uint32_t s) {
  if (s == 0) return 0;
  if (s <= 11) return (uint16_t)(s * 10);
  if (s > 64800) s = 64800;
  return (uint16_t)(s + 100);
}

String tasmotaSetup(bool failOn, uint32_t longestRunS) {
  String safe = failOn ? "On" : "Off";
  return "Backlog WifiConfig 4; SetOption0 0; PowerOnState " + String(failOn ? 1 : 0) +
         "; PulseTime1 " + String(failOn ? 0 : pulseTimeValue(longestRunS)) +
         "; Rule1 ON System#Init DO RuleTimer1 " + String(PLUG_WATCHDOG_S) +
         " ENDON ON Rules#Timer=1 DO Power1 " + safe + " ENDON; Rule1 1";
}

static String hhmm(uint16_t m) { char b[6]; snprintf(b, sizeof b, "%02u:%02u", (unsigned)(m / 60 % 24), (unsigned)(m % 60)); return String(b); }
static String timerJson(bool enable, uint16_t at, bool on) {
  return String("{\"Enable\":") + (enable ? 1 : 0) + ",\"Mode\":0,\"Time\":\"" + hhmm(at) +
         "\",\"Window\":0,\"Days\":\"1111111\",\"Repeat\":1,\"Output\":1,\"Action\":" + (on ? 1 : 0) + "}";
}

String tasmotaLightSetup(uint8_t fail, bool sched, uint16_t onMin, uint16_t offMin) {
  return "Backlog WifiConfig 4; SetOption0 0; PowerOnState " + String(fail == LIGHT_ON ? 1 : 0) +
         "; PulseTime1 0; Timer1 " + timerJson(sched, onMin, true) + "; Timer2 " + timerJson(sched, offMin, false) +
         "; Timers 1; Rule1 1";
}

String tasmotaLightRule(uint8_t fail) {
  String act = fail == LIGHT_ON ? "Backlog Timers 0; Power1 On" : fail == LIGHT_OFF ? "Backlog Timers 0; Power1 Off" : "Timers 1";
  return "Rule1 ON System#Init DO RuleTimer1 " + String(PLUG_WATCHDOG_S) + " ENDON ON Rules#Timer=1 DO " + act + " ENDON";
}

String tasmotaClock(int tz, uint32_t epoch) {
  char z[8]; int a = tz < 0 ? -tz : tz;
  snprintf(z, sizeof z, "%c%02d:%02d", tz < 0 ? '-' : '+', a / 60, a % 60);
  return String("Backlog Timezone ") + z + "; Time " + String(epoch);
}

String tasmotaSwitch(bool on) {
  return String("Backlog Power1 ") + (on ? "On" : "Off") + "; RuleTimer1 " + String(PLUG_WATCHDOG_S);
}

String tasmotaBeat() { return "RuleTimer1 " + String(PLUG_WATCHDOG_S); }

String tasmotaJoin(const String& ssid, const String& key) {
  return "Backlog SSID1 " + ssid + "; Password1 " + key + "; SSID2 " + ssid + "; Password2 " + key;
}

bool keyFitsBacklog(const String& key) { return key.indexOf(';') < 0; }

int powerFrom(const String& b) {
  int i = b.indexOf("\"POWER");
  if (i < 0) return -1;
  int v = b.indexOf(':', i);
  if (v < 0) return -1;
  if (b.indexOf("\"ON\"", v) == v + 1) return 1;
  if (b.indexOf("\"OFF\"", v) == v + 1) return 0;
  return -1;
}

bool macParse(const String& s, uint8_t m[6]) {
  if (s.length() < 17) return false;
  for (int i = 0; i < 6; i++) {
    char hx[3] = { s[i * 3], s[i * 3 + 1], 0 };
    if (!isxdigit(hx[0]) || !isxdigit(hx[1])) return false;
    m[i] = (uint8_t)strtoul(hx, nullptr, 16);
  }
  return true;
}

bool macFrom(const String& b, uint8_t m[6]) {
  int i = b.indexOf("\"Mac\":\"");
  return i >= 0 && macParse(b.substring(i + 7, i + 24), m);
}

static String strField(const String& b, const char* key) {
  String k = String("\"") + key + "\":\"";
  int i = b.indexOf(k);
  if (i < 0) return String();
  int s = i + k.length(), e = b.indexOf('"', s);
  return e < 0 ? String() : b.substring(s, e);
}

bool ssidsFrom(const String& b, String& s1, String& s2) {
  if (b.indexOf("\"SSId1\"") < 0) return false;
  s1 = strField(b, "SSId1"); s2 = strField(b, "SSId2");
  return true;
}

bool looksTasmota(const String& b) { return b.indexOf("\"Status\"") >= 0 && b.indexOf("\"Topic\"") >= 0; }

String macStr(const uint8_t m[6]) {
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(b);
}

}  // namespace oatctl
