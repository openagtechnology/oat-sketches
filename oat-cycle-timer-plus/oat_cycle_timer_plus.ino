// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
/* =============================================================================
   OAT Tower Controller  —  the OAT Cycle Timer grown up: two towers' pumps
   and lights, smart plugs, sensors and the farm's Wi-Fi
   OpenAgricultureTechnology.com  ·  the Sketch Library
   -----------------------------------------------------------------------------
   The OAT Cycle Timer (2.0), plus:

   TWO TOWERS per board. Each has its own day and night watering patterns, its own
     pump (the relay for tower 1 and/or a smart plug; tower 2 a plug or a second relay),
     its own lights on a TIME-OF-DAY schedule ("on 6:00, off 22:00", not a timer), and
     one float in its reservoir. More towers: more boards, or contactors.

   FOUR SMART PLUGS, each with a role: Tower 1 pump, Tower 1 lights, Tower 2 pump,
     Tower 2 lights. Tasmota plugs on the board's OWN network, as in 2.0, and each
     keeps its failure state itself. A pump plug: keeps running, or stops (2.0's
     watchdog, power-up state and longest-watering cap). A lights plug carries its
     schedule as two Tasmota timers, so if the board goes quiet the lights keep the
     schedule (default), or go on, or go off: the grower's choice.

   DAY AND NIGHT come from the lights schedule when the clock is set, and from the
     light sensor otherwise (2.0's way). Once the timer switches the lights, the light
     sensor becomes PROOF: "lights should be on, the sensor sees dark" is a dead
     fixture, a tripped plug or a failed driver (command, then proof).

   THE FARM'S WI-FI. The board joins it and pushes readings to an endpoint the grower
     owns (oat-ods, like every OAT sensor node). It gets the time from the internet;
     the page also hands it the phone's time and time zone, which covers a power cut
     that takes the internet down too. Its own network stays up for the plugs, with
     a password; a phone on it is not asked again, a computer on the farm's network is.

   SENSORS (all optional, every pin a setting):
     DS18B20 1-Wire  water temperature, one probe per reservoir (up to 4 on one wire)
     SHT-30 (I2C)    air temperature and humidity
     SCD40/41 (I2C)  CO2. Self-calibration is OFF by default (a grow room is not fresh
                     air); "calibrate in fresh air" sets it against 420 ppm. Only CO2
                     is reported: its temperature is warmed by its own electronics
                     (a bench SCD40, 2026-12-12: 78 F beside a Govee at 68-72 F).
     Floats          one per reservoir, MONITORING ONLY: "check the water". Judged
                     only when that tower's pump has rested 2 minutes, because a
                     running pump pulls the level down.
     Light sensor    as 2.0
   The Bluetooth image (-DOAT_CT_BLE) also hears up to four Bluetooth sensors (Govees),
   chosen by address at setup; everything else in the room is dropped by the radio
   code before it is decoded.

   WIRING (classic ESP32; the IBC bucket controller board has the first two)
     GPIO 16  relay module IN (tower 1 pump)     GPIO 34  light sensor (ADC1 only)
     21 / 22  I2C SDA / SCL (SHT-30, SCD4x)      the rest are settings, off until set

   CHANGELOG
     3.0.8  Named OAT Tower Controller (it was published as Cycle Timer 3.0): the
            control page, the Status page and the installer say so. The board's own
            network keeps its OAT-Timer3 name, so paired plugs stay joined. Nothing
            else changed.
     3.0.7  A float pin must have a pull-up: GPIO 34 to 39 (input-only, with none)
            are refused for the floats, with the reason, and a saved one is turned
            off at start. A float there read at random. Nothing else changed.
     3.0.6  First public release, after running on our bench. Pairing a plug no
            longer strands the timer's page: page requests give up after a few
            seconds and reconnect, Pair says what is happening and counts the
            seconds, and the timer joins the plug on the channel its scan saw
            (core 1.5.3). Four chosen Bluetooth sensors are kept across a restart
            (the saved list outgrew its buffer at four). The Status page says
            whether the tower settings loaded at start and each save read back.
            A memory watch keeps each new low point with what led to it. Pattern
            presets on each tower; the timer labels its own streams ("Tower 1").
     3.0.0  First build, from the 2.0 timer: two towers, four plug roles, lights
            by time of day, lights plugs that keep the schedule, sensors, the
            farm's Wi-Fi with internet time, oat-ods pushes, a Bluetooth image.
   ============================================================================= */

#include <oat_node_core.h>
#include <esp_task_wdt.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <time.h>
#include <oat_plug.h>        // oat_control: the smart-plug output
#if defined(OAT_CT_BLE)
#include <oat_ble_scan.h>    // the BLE Listener's scan + Theengs decode (GPL-family: the -ble image only)
#endif
#include "timer_page.h"       // the control page (HTML + JS)

// ---------------------------------------------------------------------------
// 1. Identity
// ---------------------------------------------------------------------------
#define TIER        "oat-cycle-timer-plus"   // an identifier (folder, readings): kept through the 3.0.8 rename
#define FW_SEMVER   "3.0.8"
#if defined(OAT_CT_BLE)
#define FW_VERSION  "OAT-Tower-Controller/3.0.8+ble"
#else
#define FW_VERSION  "OAT-Tower-Controller/3.0.8"
#endif
#define NVS_NS      "oattimer3"       // its own: a 2.0 board reflashed to 3.0 starts clean

// Types the functions below take or return. Declared up here because the Arduino
// builder writes prototypes above the first function, and they name these types.
enum Phase : uint8_t { PH_RUN, PH_REST, PH_ALWAYS, PH_OFF, PH_PAUSE, PH_IDLE };
enum PatMode : uint8_t { PAT_CYCLE, PAT_ALWAYS, PAT_OFF };
enum LightChg : uint8_t { CHG_NOW, CHG_FINISH };
enum PowerUp  : uint8_t { PWR_RUN, PWR_REST };
enum Role : uint8_t { R_PUMP1, R_LIGHT1, R_PUMP2, R_LIGHT2, N_ROLES };
enum DaySrc : uint8_t { SRC_SCHEDULE, SRC_SENSOR, SRC_NONE };
struct Pattern { uint8_t mode; uint32_t runS, restS; };
struct Tower {
  Pattern  day, night;
  uint16_t onMin, offMin;   // lights on / off, minutes after local midnight
  uint8_t  sched;           // 1 = the lights run on that schedule (and day/night follows it)
};
struct Plan {
  uint16_t magic;
  Tower    t[2];
  uint8_t  towers;          // 1 or 2
  uint8_t  dusk, change, power;
};
struct PlugSet { uint16_t magic; uint8_t mac[6]; uint8_t have; uint8_t fail; };
struct PlugRt {
  uint32_t ip; bool up, setDone; uint8_t setStep; uint32_t setSig; int sent;
  unsigned long okAt, tryAt, beatAt, lostSince, clockAt; bool lostLogged; uint8_t beats; int tzSent;
};
struct Cyc {
  Phase phase; unsigned long stepStart, stepLen; bool stepNight, pumpOn, night, nightKnown;
  unsigned long lastSwitch, pauseUntil; uint8_t manual; uint32_t runs, runSecs;
};
struct Ev { unsigned long t; uint8_t kind; uint8_t tower; uint32_t a; };
struct FoundNet { char ssid[33]; int8_t rssi; bool tas; uint8_t channel; uint8_t bssid[6]; };
// Bluetooth sensors (the -ble image). Declared in every image: the Arduino builder
// writes prototypes for the BLE functions above everything, whatever the #if says.
struct BleVal { char mac[18]; char name[24]; char brand[16]; char model[24]; char meas[20]; char unit[8]; uint8_t kind; bool mapped; float v; int16_t rssi; };
struct BleDev { bool used; char mac[18]; char name[24]; char brand[16]; char model[24]; float t, h; int batt; int16_t rssi; unsigned long at; int slot; };

static const uint32_t MIN_RUN_S  = 1;
static const uint32_t MIN_REST_S = 5;                  // never chatter a pump on and off
static const uint32_t MAX_STEP_S = 12UL * 3600UL;      // 12 hours
static const uint16_t PLAN_MAGIC = 0xC7C3;
static const uint16_t PLUG_MAGIC = 0x9A73;
static Plan plan;

static void planDefaults() {
  plan = Plan();
  plan.magic = PLAN_MAGIC;
  for (int i = 0; i < 2; i++) {
    plan.t[i].day   = { PAT_CYCLE, 4 * 60, 30 * 60 };  // a grower's towers: 4 on / 30 off with the lights on
    plan.t[i].night = { PAT_CYCLE, 2 * 60, 58 * 60 };  //                 2 on / 58 off with them off
    plan.t[i].onMin = 6 * 60; plan.t[i].offMin = 22 * 60; plan.t[i].sched = 0;
  }
  plan.towers = 1; plan.dusk = 30; plan.change = CHG_NOW; plan.power = PWR_RUN;
}
static bool patValid(const Pattern& p) {
  return p.mode <= PAT_OFF && p.runS >= MIN_RUN_S && p.runS <= MAX_STEP_S && p.restS >= MIN_REST_S && p.restS <= MAX_STEP_S;
}
static bool planValid(const Plan& p) {
  for (int i = 0; i < 2; i++)
    if (!patValid(p.t[i].day) || !patValid(p.t[i].night) || p.t[i].onMin >= 1440 || p.t[i].offMin >= 1440 || p.t[i].sched > 1) return false;
  return p.towers >= 1 && p.towers <= 2 && p.dusk >= 2 && p.dusk <= 90 && p.change <= CHG_FINISH && p.power <= PWR_REST;
}
static unsigned long g_saveAt = 0;
static void planChanged() { g_saveAt = millis() + 3000; if (!g_saveAt) g_saveAt = 1; }
// What happened to the plan at boot and at the last save (3.0.4). On the 3.0.3 bench the
// tower settings did not survive a restart and nothing said why.
static String g_planLoad = "not read yet", g_planSave = "nothing to save yet";
static String nvsText() { return oatcore::settingsMemory(); }

// ---------------------------------------------------------------------------
// 2. Hardware settings (the setup page and `set`). set() validates and stores;
//    hwApply() opens the pins. The core loads fields BEFORE begin().
// ---------------------------------------------------------------------------
static int  g_relayPin  = 16;      // tower 1 pump
static int  g_relay2Pin = -1;      // tower 2 pump (or off: a plug)
static bool g_coilLow   = true;
static bool g_wiredNC   = true;
static int  g_ldrPin    = 34;
static bool g_brightLow = true;
static int  g_dsPin     = -1;
static int  g_sda = 21, g_scl = 22;
static int  g_floatPin[2] = { -1, -1 };
static bool g_lowWhenOpen = true;  // the float switch is OPEN when the water is low
static bool g_co2Asc = false;      // the CO2 sensor's self-calibration
#if defined(OAT_CT_BLE)
static String g_bleMacs;           // up to four Bluetooth sensors, by address
#endif

static int  g_relayLive[2] = { -1, -1 };
static String g_hwNote;

static String pinWhyNot(int p, bool needOutput) {
  if (p >= 6 && p <= 11) return "is wired to the flash chip the firmware runs from";
  if (p == 1 || p == 3)  return "is the USB console (UART0)";
  if (p == 0)            return "is the BOOT button (hold it 5 s to reset the Wi-Fi password)";
  if (p == 20 || p == 24 || (p >= 28 && p <= 31) || p > 39 || p < 0) return "does not exist on a classic ESP32";
  if (needOutput && p >= 34) return "is input-only";
  if (needOutput && (p == 2 || p == 5 || p == 12 || p == 15))
    return "is a strapping pin: it changes level while the board boots, so the relay would click at every power-up";
  if (p == 12) return "is a strapping pin that sets flash voltage at boot";
  return "";
}
static bool parsePinOrOff(const String& v, int& out, bool allowOff, bool needOutput, bool adc1Only, String& why) {
  String s = v; s.trim(); s.toLowerCase();
  if (allowOff && (s == "off" || s == "none" || s == "-1" || s == "")) { out = -1; return true; }
  if (!s.length() || !isDigit(s[0])) { why = "'" + v + "' is not a pin number" + String(allowOff ? " (or off)" : ""); return false; }
  int p = s.toInt();
  String no = pinWhyNot(p, needOutput);
  if (no.length()) { why = "GPIO " + String(p) + " " + no + "."; return false; }
  if (adc1Only && !(p == 32 || p == 33 || (p >= 34 && p <= 39))) {
    why = "GPIO " + String(p) + " is not an ADC1 pin. Use 32-39: ADC2 cannot be read while Wi-Fi is on."; return false;
  }
  out = p; return true;
}
static String pinStr(int p) { return p < 0 ? String("off") : String(p); }
static bool lowHigh(const String& v, bool& lowOut, const char* what, String& why) {
  String s = v; s.trim(); s.toLowerCase();
  if (s == "low") lowOut = true; else if (s == "high") lowOut = false;
  else { why = String(what) + " must be low or high."; return false; }
  return true;
}
#define PINFIELD(name, var, off, out, adc, label) \
  static String get_##name() { return pinStr(var); } \
  static bool set_##name(const String& v, String& why) { int p; if (!parsePinOrOff(v, p, off, out, adc, why)) { why = String(label) + ": " + why; return false; } var = p; return true; }
PINFIELD(relay,  g_relayPin,  false, true,  false, "Relay pin")
PINFIELD(relay2, g_relay2Pin, true,  true,  false, "Tower 2 relay pin")
PINFIELD(ldr,    g_ldrPin,    true,  false, true,  "Light pin")
PINFIELD(ds,     g_dsPin,     true,  true,  false, "Water probe pin")
PINFIELD(sda,    g_sda,       true,  true,  false, "SDA pin")
PINFIELD(scl,    g_scl,       true,  true,  false, "SCL pin")
// A float switch closes to GND and is read through the pin's internal pull-up, so it needs a
// pin that has one: GPIO 34-39 are input-only with no pull-up, and a float there floats
// (3.0.7; 3.0.6 accepted them). A saved 34-39 is refused at start too, so the float turns off.
#define FLOATFIELD(name, var, label) \
  static String get_##name() { return pinStr(var); } \
  static bool set_##name(const String& v, String& why) { int p; \
    if (!parsePinOrOff(v, p, true, false, false, why)) { why = String(label) + ": " + why; return false; } \
    if (p >= 34) { why = String(label) + ": GPIO " + String(p) + " has no pull-up (34 to 39 are input-only, with none), so a float switch there would read at random. Use 25, 26, 27, 32 or 33."; \
                   Serial.println("[timer] " + why); return false; } \
    var = p; return true; }
FLOATFIELD(fl1, g_floatPin[0], "Tower 1 float pin")
FLOATFIELD(fl2, g_floatPin[1], "Tower 2 float pin")
static String getCoil()  { return g_coilLow ? "low" : "high"; }
static bool   setCoil(const String& v, String& why) { return lowHigh(v, g_coilLow, "The relay switches on with", why); }
static String getWired() { return g_wiredNC ? "nc" : "no"; }
static bool   setWired(const String& v, String& why) {
  String s = v; s.trim(); s.toLowerCase();
  if (s == "nc") g_wiredNC = true; else if (s == "no") g_wiredNC = false;
  else { why = "The pumps are wired to must be nc or no."; return false; }
  return true;
}
static String getLdrDir(){ return g_brightLow ? "low" : "high"; }
static bool   setLdrDir(const String& v, String& why) { return lowHigh(v, g_brightLow, "Bright light reads", why); }
static String getFloatLow() { return g_lowWhenOpen ? "open" : "closed"; }
static bool   setFloatLow(const String& v, String& why) {
  String s = v; s.trim(); s.toLowerCase();
  if (s == "open") g_lowWhenOpen = true; else if (s == "closed") g_lowWhenOpen = false;
  else { why = "Low water when the float switch is must be open or closed."; return false; }
  return true;
}
static String getAsc() { return g_co2Asc ? "on" : "off"; }
static bool   setAsc(const String& v, String& why) {
  String s = v; s.trim(); s.toLowerCase();
  if (s == "on") g_co2Asc = true; else if (s == "off") g_co2Asc = false;
  else { why = "CO2 self-calibration must be on or off."; return false; }
  return true;
}
#if defined(OAT_CT_BLE)
static String normMacs(const String& in, String& why);   // the list is kept by the page and `ble use`, in one place (a blob)
#endif

static const oatcore::Field FIELDS[] = {
  { "relay_pin", "Tower 1 relay pin", "GPIO 16 on the IBC board (its relay 1). Strapping pins are refused: they click the relay at boot.", get_relay, set_relay },
  { "relay2_pin","Tower 2 relay pin (or off)", "Off = tower 2's pump is on a smart plug. Same rules as the first relay.", get_relay2, set_relay2 },
  { "relay_on",  "The relays switch on with (low or high)", "low for most relay modules and the IBC board.", getCoil, setCoil },
  { "wired",     "The pumps are wired to (nc or no)", "nc = a dead board leaves the pump RUNNING (towers). no = it leaves it OFF (anything that can overfill).", getWired, setWired },
  { "ldr_pin",   "Light sensor pin (or off)", "GPIO 34 on the IBC board. ADC1 pins only (32-39).", get_ldr, set_ldr },
  { "ldr_dir",   "Bright light reads (low or high)", "low on the IBC board.", getLdrDir, setLdrDir },
  { "ds_pin",    "Water probe pin, DS18B20 (or off)", "One wire for up to 4 probes, a 4.7 k&Omega; pull-up to 3V3. One probe per reservoir.", get_ds, set_ds },
  { "sda_pin",   "I2C SDA pin (or off)", "21 is the ESP32's usual. The SHT-30 (air) and the SCD40/41 (CO2) share it.", get_sda, set_sda },
  { "scl_pin",   "I2C SCL pin (or off)", "22 is the ESP32's usual.", get_scl, set_scl },
  { "float1_pin","Tower 1 float pin (or off)", "The float switch between this pin and GND: 25, 26, 27, 32 or 33 (34-39 have no pull-up). For the page only: it never stops a pump.", get_fl1, set_fl1 },
  { "float2_pin","Tower 2 float pin (or off)", "Same, for tower 2's reservoir.", get_fl2, set_fl2 },
  { "float_low", "Low water when the float switch is (open or closed)", "Try it: lift the float by hand and see which way the page goes.", getFloatLow, setFloatLow },
  { "co2_asc",   "CO2 self-calibration (on or off)", "Off: it assumes it sees fresh air every week, which a grow room is not. Calibrate in fresh air from the timer page instead.", getAsc, setAsc },
};

// ---------------------------------------------------------------------------
// 3. Runtime state
// ---------------------------------------------------------------------------
static Cyc cy[2];

// light sensor (2.0's logic)
static float         g_light = -1;
static unsigned long g_lastLight = 0;
static bool          g_dark = false;
static unsigned long g_darkCandidateSince = 0;
static unsigned long g_lightChangedAt = 0;
static float         g_lightLo = 101, g_lightHi = -1;
static const unsigned long DARK_CONFIRM_MS = 30000UL;
static const float         DARK_HYST = 8.0f;
static const unsigned long STUCK_MS = 26UL * 3600000UL;

// the clock
static String g_tz;                 // POSIX TZ from the phone (a blob, not a field: the page sets it)

// the log
enum EvKind : uint8_t { EV_BOOT, EV_RUN, EV_LIGHTS_ON, EV_LIGHTS_OFF, EV_PAUSE, EV_RESUME, EV_GUARD, EV_CHANGED,
                        EV_PLUG_PAIRED, EV_PLUG_LOST, EV_PLUG_BACK, EV_PLUG_FIXED, EV_PLUG_FORGOT,
                        EV_WATER_LOW, EV_WATER_OK, EV_LIGHTS_DARK, EV_CLOCK, EV_CO2_CAL };
static const int LOG_N = 40;
static Ev   g_log[LOG_N];
static int  g_logHead = 0, g_logN = 0;
static String g_why[2];
static void logEv(uint8_t kind, uint8_t tower = 0, uint32_t a = 0) {
  int last = (g_logHead - 1 + LOG_N) % LOG_N;
  if (kind == EV_CHANGED && g_logN && g_log[last].kind == EV_CHANGED && millis() - g_log[last].t < 60000UL) { g_log[last].t = millis(); return; }
  g_log[g_logHead] = { millis(), kind, tower, a };
  g_logHead = (g_logHead + 1) % LOG_N;
  if (g_logN < LOG_N) g_logN++;
}

// ---------------------------------------------------------------------------
// 4. Small helpers and the clock
// ---------------------------------------------------------------------------
static inline bool due(unsigned long now, unsigned long at) { return (long)(now - at) >= 0; }
static bool active(int i) { return i == 0 || plan.towers == 2; }
static String hms(uint32_t s) {
  char b[16];
  if (s >= 3600) snprintf(b, sizeof(b), "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
  else snprintf(b, sizeof(b), "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
  return String(b);
}
static String hhmm(uint16_t m) { char b[6]; snprintf(b, sizeof b, "%u:%02u", (unsigned)(m / 60), (unsigned)(m % 60)); return String(b); }
static uint32_t clampRun(uint32_t s)  { return s < MIN_RUN_S ? MIN_RUN_S : (s > MAX_STEP_S ? MAX_STEP_S : s); }
static uint32_t clampRest(uint32_t s) { return s < MIN_REST_S ? MIN_REST_S : (s > MAX_STEP_S ? MAX_STEP_S : s); }

// The schedule needs a set clock AND a time zone: "lights on at 6:00" means local 6:00.
static bool clockOk() { return oatcore::clockValid() && g_tz.length(); }
static int nowMin() { time_t t = time(nullptr); struct tm lt; localtime_r(&t, &lt); return lt.tm_hour * 60 + lt.tm_min; }
static String clockText() {
  if (!oatcore::clockValid()) return "not set";
  time_t t = time(nullptr); struct tm lt; localtime_r(&t, &lt);
  char b[24]; strftime(b, sizeof b, "%H:%M", &lt);
  return String(b) + (g_tz.length() ? "" : " UTC (no time zone yet)");
}
// Minutes east of UTC right now, from the zone's rules (Tasmota's Timezone wants it).
static int tzMinutes() {
  time_t t = time(nullptr); struct tm lt, gt; localtime_r(&t, &lt); gmtime_r(&t, &gt);
  int d = (lt.tm_hour * 60 + lt.tm_min) - (gt.tm_hour * 60 + gt.tm_min);
  int dy = lt.tm_yday - gt.tm_yday;
  if (dy > 1) dy = -1; else if (dy < -1) dy = 1;       // across New Year
  return d + dy * 1440;
}
static bool inWindow(int m, int on, int off) { if (on == off) return true; return on < off ? (m >= on && m < off) : (m >= on || m < off); }
static uint8_t daySrc(int i) {
  if (plan.t[i].sched && clockOk()) return SRC_SCHEDULE;
  if (g_ldrPin >= 0 && g_light >= 0) return SRC_SENSOR;
  return SRC_NONE;
}
static bool computeNight(int i) {
  switch (daySrc(i)) {
    case SRC_SCHEDULE: return !inWindow(nowMin(), plan.t[i].onMin, plan.t[i].offMin);
    case SRC_SENSOR:   return g_dark;
    default:           return false;
  }
}
static const Pattern& pat(int i, bool isNight) { return isNight ? plan.t[i].night : plan.t[i].day; }
// What a tower's lights should be doing now: 1 on, 0 off, -1 no schedule or no clock.
static int lightsWant(int i) { if (!active(i) || !plan.t[i].sched || !clockOk()) return -1; return inWindow(nowMin(), plan.t[i].onMin, plan.t[i].offMin) ? 1 : 0; }

// ---------------------------------------------------------------------------
// 5. The relays. "Pump on" becomes a coil level through the wiring settings. The
//    level is written BEFORE the pin becomes an output (the IBC v3 boot blip).
// ---------------------------------------------------------------------------
static int coilLevel(bool coilOn) { return coilOn == g_coilLow ? LOW : HIGH; }
static bool coilFor(bool pumpOn) { return g_wiredNC ? !pumpOn : pumpOn; }
static int relayPin(int i) { return i == 0 ? g_relayPin : g_relay2Pin; }
static void drive(int i) { int p = relayPin(i); if (p >= 0) digitalWrite(p, coilLevel(coilFor(cy[i].pumpOn))); }
static void setPump(int i, bool on) { if (on != cy[i].pumpOn) cy[i].lastSwitch = millis(); cy[i].pumpOn = on; drive(i); }

static void sensorsOpen();
static void hwApply() {
  g_hwNote = "";
  int used[] = { g_relayPin, g_relay2Pin };
  if (g_relay2Pin >= 0 && g_relay2Pin == g_relayPin) { g_hwNote += "Tower 2 relay pin is tower 1's: tower 2 relay off. "; g_relay2Pin = -1; }
  if (g_ldrPin >= 0 && (g_ldrPin == used[0] || g_ldrPin == g_relay2Pin)) { g_hwNote += "Light pin is a relay pin: light sensor off. "; g_ldrPin = -1; }
  for (int i = 0; i < 2; i++) {
    int p = relayPin(i);
    if (g_relayLive[i] >= 0 && g_relayLive[i] != p) pinMode(g_relayLive[i], INPUT);   // the module's pull sits the coil off
    if (p >= 0) {
      gpio_set_level((gpio_num_t)p, coilLevel(coilFor(cy[i].pumpOn)));
      pinMode(p, OUTPUT);
      digitalWrite(p, coilLevel(coilFor(cy[i].pumpOn)));
    }
    g_relayLive[i] = p;
  }
  if (g_ldrPin >= 0) { pinMode(g_ldrPin, INPUT); analogSetPinAttenuation(g_ldrPin, ADC_11db); }
  for (int i = 0; i < 2; i++) if (g_floatPin[i] >= 0) pinMode(g_floatPin[i], INPUT_PULLUP);
  g_light = -1; g_lastLight = 0;
  sensorsOpen();
  Serial.printf("[timer] relays %s / %s (on with %s, pumps on %s), light %s, water probes %s, I2C %s/%s, floats %s/%s\n",
                pinStr(g_relayPin).c_str(), pinStr(g_relay2Pin).c_str(), getCoil().c_str(), g_wiredNC ? "NC" : "NO",
                pinStr(g_ldrPin).c_str(), pinStr(g_dsPin).c_str(), pinStr(g_sda).c_str(), pinStr(g_scl).c_str(),
                pinStr(g_floatPin[0]).c_str(), pinStr(g_floatPin[1]).c_str());
}

// ---------------------------------------------------------------------------
// 6. Sensors. Each claims a core slot under its OWN hardware id (oat-ods §3): a probe's
//    ROM, a chip's serial, a Bluetooth address. Towers report under <device>:tower1/2.
// ---------------------------------------------------------------------------
static const int MAX_DS = 4;
static OneWire* g_ow = nullptr;
static DallasTemperature* g_dt = nullptr;
struct DsProbe { DeviceAddress rom; int slot; bool ok; float t; };
static DsProbe g_ds[MAX_DS]; static int g_nDs = 0;
static bool g_dsPending = false; static unsigned long g_dsAt = 0;

struct Sht { uint8_t addr; bool present; uint8_t serial[4]; int slot; bool ok; float t, h; };
static Sht g_sht[2] = { {0x44, false, {0}, -1, false, 0, 0}, {0x45, false, {0}, -1, false, 0, 0} };
static bool g_i2c = false;

struct Scd { bool present; uint8_t serial[6]; int slot; bool ok; uint16_t co2; float t, h; unsigned long since, readAt; int16_t lastCal; bool calOk; };
static Scd g_scd = { false, {0}, -1, false, 0, 0, 0, 0, 0, 0, false };
static const uint8_t SCD_ADDR = 0x62;

static int g_lightSlot = -1, g_towerSlot[2] = { -1, -1 };

// ---------------------------------------------------------------------------
// Memory watch (3.0.3). On the 3.0.1 bench the lowest free memory fell to ~1 KB and
// nothing said what the timer was doing then. Each new low point is kept with what
// had happened in the 30 seconds before it, so the next low point names its cause.
// ---------------------------------------------------------------------------
enum Act : uint8_t { A_WEB, A_PLUG, A_PAIR, A_SCAN, A_SAMPLE, N_ACT };
static const char* ACT_NAME[N_ACT] = { "a page or button", "a plug request", "pairing a plug", "Find plugs", "reading the sensors" };
static unsigned long g_actAt[N_ACT];
static void mark(uint8_t a) { g_actAt[a] = millis() | 1; }
static uint32_t g_lowSeen = UINT32_MAX, g_lowFree = 0, g_lowBig = 0;
static unsigned long g_lowAt = 0;
static String g_lowWhat;
static bool webAuth() { mark(A_WEB); return oatcore::requireAuth(); }

// floats: -1 not judged yet, 0 water ok, 1 low
static int8_t g_water[2] = { -1, -1 };
static unsigned long g_floatSince[2] = { 0, 0 }; static int8_t g_floatCand[2] = { -1, -1 };
static const unsigned long FLOAT_SETTLE_MS = 120000UL, FLOAT_CONFIRM_MS = 30000UL;

static uint8_t crc8(const uint8_t* d, int n) {
  uint8_t c = 0xFF;
  for (int i = 0; i < n; i++) { c ^= d[i]; for (int b = 0; b < 8; b++) c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x31) : (uint8_t)(c << 1); }
  return c;
}
static bool i2cCmd(uint8_t addr, uint16_t cmd) {
  Wire.beginTransmission(addr); Wire.write((uint8_t)(cmd >> 8)); Wire.write((uint8_t)(cmd & 0xFF));
  return Wire.endTransmission() == 0;
}
static bool i2cCmdArg(uint8_t addr, uint16_t cmd, uint16_t arg) {
  uint8_t a[2] = { (uint8_t)(arg >> 8), (uint8_t)(arg & 0xFF) };
  Wire.beginTransmission(addr); Wire.write((uint8_t)(cmd >> 8)); Wire.write((uint8_t)(cmd & 0xFF));
  Wire.write(a[0]); Wire.write(a[1]); Wire.write(crc8(a, 2));
  return Wire.endTransmission() == 0;
}
// n words of (2 bytes + CRC); false on a short read or a bad CRC
static bool i2cWords(uint8_t addr, uint16_t* w, int n) {
  uint8_t b[18];
  if (n > 6 || Wire.requestFrom((int)addr, n * 3) != n * 3) return false;
  for (int i = 0; i < n * 3; i++) b[i] = Wire.read();
  for (int i = 0; i < n; i++) { if (crc8(b + i * 3, 2) != b[i * 3 + 2]) return false; w[i] = ((uint16_t)b[i * 3] << 8) | b[i * 3 + 1]; }
  return true;
}
static bool i2cHere(uint8_t addr) { Wire.beginTransmission(addr); return Wire.endTransmission() == 0; }

static void scdStart() {
  i2cCmd(SCD_ADDR, 0x21B1);                                  // start periodic measurement (one every 5 s)
  g_scd.since = millis(); g_scd.readAt = millis() + 5500;
}
static void scdOpen() {
  g_scd.present = false; g_scd.ok = false;
  if (!g_i2c || !i2cHere(SCD_ADDR)) return;
  i2cCmd(SCD_ADDR, 0x3F86); delay(500);                     // stop: it keeps measuring across an ESP32 reset
  uint16_t w[3];
  bool sn = i2cCmd(SCD_ADDR, 0x3682) && (delay(2), i2cWords(SCD_ADDR, w, 3));
  for (int i = 0; i < 3; i++) { g_scd.serial[i * 2] = sn ? w[i] >> 8 : 0; g_scd.serial[i * 2 + 1] = sn ? w[i] & 0xFF : 0; }
  i2cCmdArg(SCD_ADDR, 0x2416, g_co2Asc ? 1 : 0); delay(2);   // self-calibration, as set (RAM only: never persisted, no flash wear)
  g_scd.present = true;
  char id[32]; snprintf(id, sizeof id, "scd4x:%02x%02x%02x%02x%02x%02x", g_scd.serial[0], g_scd.serial[1], g_scd.serial[2], g_scd.serial[3], g_scd.serial[4], g_scd.serial[5]);
  g_scd.slot = oatcore::slotFor(id, id);
  oatcore::slotMeta(g_scd.slot, "Sensirion", "SCD4x");
  oatcore::slotLink(g_scd.slot, -1, -1);
  scdStart();
  Serial.printf("[timer] CO2 sensor %s, self-calibration %s\n", id, g_co2Asc ? "on" : "off");
}
static void scdPoll(unsigned long now) {
  if (!g_scd.present || !due(now, g_scd.readAt)) return;
  g_scd.readAt = now + 5000;
  uint16_t w[3];
  if (!i2cCmd(SCD_ADDR, 0xE4B8)) { g_scd.ok = false; return; }
  delay(2);
  if (!i2cWords(SCD_ADDR, w, 1) || !(w[0] & 0x07FF)) return;      // no new reading yet
  if (!i2cCmd(SCD_ADDR, 0xEC05)) return;
  delay(2);
  if (!i2cWords(SCD_ADDR, w, 3)) { g_scd.ok = false; oatcore::countRead(false, true); return; }
  g_scd.co2 = w[0]; g_scd.t = -45.0f + 175.0f * w[1] / 65535.0f; g_scd.h = 100.0f * w[2] / 65535.0f; g_scd.ok = true;
  oatcore::countRead(true, false);
}
// Forced recalibration against a known level (fresh outdoor air is about 420 ppm). The
// sensor must have been measuring for 3 minutes in that air first (Sensirion's rule).
static String scdCalibrate(uint16_t ppm) {
  if (!g_scd.present) return "No CO2 sensor found.";
  if (ppm < 300 || ppm > 2000) return "Give the level of the air it is in, 300 to 2000 ppm (fresh outdoor air is about 420).";
  if (millis() - g_scd.since < 180000UL) return "It needs 3 minutes measuring in that air first: " + hms((180000UL - (millis() - g_scd.since)) / 1000) + " to go.";
  i2cCmd(SCD_ADDR, 0x3F86); delay(500);
  bool sent = i2cCmdArg(SCD_ADDR, 0x362F, ppm);
  delay(420);
  uint16_t w[1]; bool got = sent && i2cWords(SCD_ADDR, w, 1);
  scdStart();
  if (!got || w[0] == 0xFFFF) { g_scd.calOk = false; return "The CO2 sensor refused the calibration. Leave it measuring in fresh air for 3 minutes and try again."; }
  g_scd.lastCal = (int16_t)(w[0] - 0x8000); g_scd.calOk = true;
  logEv(EV_CO2_CAL, 0, ppm);
  return "Calibrated to " + String(ppm) + " ppm (a correction of " + String(g_scd.lastCal) + " ppm).";
}

static void shtOpen() {
  for (int i = 0; i < 2; i++) {
    Sht& s = g_sht[i]; s.present = false; s.ok = false;
    if (!g_i2c || !i2cHere(s.addr)) continue;
    s.present = true;
    uint16_t w[2];
    if (i2cCmd(s.addr, 0x3780) && (delay(2), i2cWords(s.addr, w, 2))) { s.serial[0] = w[0] >> 8; s.serial[1] = w[0]; s.serial[2] = w[1] >> 8; s.serial[3] = w[1]; }
    else { s.serial[0] = s.serial[1] = s.serial[2] = 0; s.serial[3] = s.addr; }
    char id[24]; snprintf(id, sizeof id, "sht30:%02x%02x%02x%02x", s.serial[0], s.serial[1], s.serial[2], s.serial[3]);
    s.slot = oatcore::slotFor(id, id);
    oatcore::slotMeta(s.slot, "Sensirion", "SHT30");
    oatcore::slotLink(s.slot, -1, -1);
  }
}
static void shtRead() {
  for (int i = 0; i < 2; i++) {
    Sht& s = g_sht[i]; s.ok = false;
    if (!s.present || !i2cCmd(s.addr, 0x2400)) continue;      // high repeatability, no clock stretch
    delay(20);
    uint16_t w[2];
    if (!i2cWords(s.addr, w, 2)) { oatcore::countRead(false, true); continue; }
    s.t = -45.0f + 175.0f * w[0] / 65535.0f; s.h = 100.0f * w[1] / 65535.0f; s.ok = true;
    oatcore::countRead(true, false);
  }
}

static void dsOpen() {
  if (g_dt) { delete g_dt; g_dt = nullptr; } if (g_ow) { delete g_ow; g_ow = nullptr; }
  g_nDs = 0; g_dsPending = false;
  if (g_dsPin < 0) return;
  pinMode(g_dsPin, INPUT_PULLUP); delay(5);
  g_ow = new OneWire(g_dsPin); g_dt = new DallasTemperature(g_ow);
  g_dt->begin(); g_dt->setWaitForConversion(false); g_dt->setResolution(12);
  int n = g_dt->getDeviceCount();
  if (n == 0) { g_ow->reset(); delay(10); g_dt->begin(); n = g_dt->getDeviceCount(); }
  for (int i = 0; i < n && g_nDs < MAX_DS; i++) {
    DeviceAddress a;
    if (!g_dt->getAddress(a, i) || (a[0] != 0x28 && a[0] != 0x10)) continue;
    DsProbe& p = g_ds[g_nDs++];
    memcpy(p.rom, a, 8); p.ok = false;
    char id[32]; snprintf(id, sizeof id, "ds18b20:%02x%02x%02x%02x%02x%02x%02x%02x", a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
    p.slot = oatcore::slotFor(id, id);
    oatcore::slotMeta(p.slot, "Analog Devices", "DS18B20");
    oatcore::slotLink(p.slot, -1, -1);
  }
}

static void sensorsOpen() {
  // Slots are claimed afresh: a sensor unplugged since the last look must not keep one.
  for (int i = 0; i < MAX_DS; i++) if (i < g_nDs && g_ds[i].slot >= 0) oatcore::release(g_ds[i].slot);
  for (int i = 0; i < 2; i++) if (g_sht[i].present && g_sht[i].slot >= 0) oatcore::release(g_sht[i].slot);
  if (g_scd.present && g_scd.slot >= 0) oatcore::release(g_scd.slot);
  dsOpen();
  static bool wireUp = false;
  if (wireUp) { Wire.end(); wireUp = false; }
  g_i2c = g_sda >= 0 && g_scl >= 0 && g_sda != g_scl;
  if (g_i2c) { wireUp = Wire.begin(g_sda, g_scl, 100000); Wire.setTimeOut(50); g_i2c = wireUp; }
  shtOpen();
  scdOpen();
}

// A reading, on the core's sample timer: start the water probes' 750 ms conversion,
// read everything else, and fold it all. The probes finish in collect().
static void foldTowers();
static void timerSample() {
  mark(A_SAMPLE);
  if (g_dt && g_nDs) { g_dt->requestTemperatures(); g_dsPending = true; g_dsAt = millis() + 800; }
  shtRead();
  for (int i = 0; i < 2; i++) if (g_sht[i].ok) {
    oatcore::fold(g_sht[i].slot, "temperature", "Cel", oat::KIND_CONTINUOUS, g_sht[i].t);
    oatcore::fold(g_sht[i].slot, "humidity", "%RH", oat::KIND_CONTINUOUS, g_sht[i].h);
  }
  if (g_scd.ok) oatcore::fold(g_scd.slot, "co2", "ppm", oat::KIND_CONTINUOUS, g_scd.co2);
  if (g_lightSlot >= 0 && g_light >= 0) oatcore::fold(g_lightSlot, "light_level", "%", oat::KIND_CONTINUOUS, g_light);
  foldTowers();
}
static void dsCollect(unsigned long now) {
  if (!g_dsPending || !due(now, g_dsAt)) return;
  g_dsPending = false;
  for (int i = 0; i < g_nDs; i++) {
    float t = g_dt->getTempC(g_ds[i].rom);
    // -127 = no answer; 85.0 exactly = the power-on value, never a reading
    g_ds[i].ok = t > -55.0f && t < 125.0f && t != 85.0f;
    oatcore::countRead(g_ds[i].ok, false);
    if (g_ds[i].ok) { g_ds[i].t = t; oatcore::fold(g_ds[i].slot, "temperature", "Cel", oat::KIND_CONTINUOUS, t); }
  }
}

// Floats: monitoring only. Judged after the tower's pump has rested 2 minutes; a
// running pump (or one just stopped) pulls the level down, so its reading then is
// not the reservoir's. 30 seconds of agreement before a change counts.
static void floatsPoll(unsigned long now) {
  for (int i = 0; i < 2; i++) {
    if (g_floatPin[i] < 0 || !active(i)) { g_water[i] = -1; g_floatCand[i] = -1; continue; }
    bool resting = !cy[i].pumpOn && now - cy[i].lastSwitch >= FLOAT_SETTLE_MS;
    if (!resting) { g_floatCand[i] = -1; continue; }
    bool open = digitalRead(g_floatPin[i]) == HIGH;            // pull-up: an open switch reads HIGH
    int8_t low = (open == g_lowWhenOpen) ? 1 : 0;
    if (low == g_water[i]) { g_floatCand[i] = -1; continue; }
    if (g_floatCand[i] != low) { g_floatCand[i] = low; g_floatSince[i] = now; continue; }
    if (now - g_floatSince[i] < FLOAT_CONFIRM_MS) continue;
    bool first = g_water[i] < 0;
    g_water[i] = low; g_floatCand[i] = -1;
    if (!first || low) logEv(low ? EV_WATER_LOW : EV_WATER_OK, i);
    Serial.printf("[timer] tower %d water %s\n", i + 1, low ? "LOW: check and refill" : "ok");
  }
}

// ---------------------------------------------------------------------------
// 7. Bluetooth sensors (the -ble image). The decode worker hands each value to
//    onBle(), which copies it onto a queue; collect() files it. Only the chosen
//    addresses are decoded at all (oat_ble drops the rest before decoding). "Find"
//    opens the list for 30 seconds and shows what the room holds.
// ---------------------------------------------------------------------------
#if defined(OAT_CT_BLE)
static QueueHandle_t g_bleQ = nullptr;
static bool g_bleOn = false;
static BleDev g_bleDev[4];                 // the chosen ones
static BleDev g_heard[8];                  // what "find" heard
static unsigned long g_findUntil = 0;
static const char* BLE_NOBODY = "00:00:00:00:00:00";   // an allow-list nobody matches: decode nothing

static String normMacs(const String& in, String& why) {
  why = "";
  String s = in; s.trim(); s.toUpperCase();
  if (s == "" || s == "NONE" || s == "-") return "";
  String out; int n = 0, from = 0;
  while (from <= (int)s.length()) {
    int c = s.indexOf(',', from); if (c < 0) c = s.length();
    String t = s.substring(from, c); t.trim(); from = c + 1;
    if (!t.length()) continue;
    uint8_t m[6];
    if (t.length() != 17 || !oatctl::macParse(t, m)) { why = "'" + t + "' is not a Bluetooth address (AA:BB:CC:DD:EE:FF)."; return ""; }
    if (++n > 4) { why = "Four Bluetooth sensors at most on one timer."; return ""; }
    if (out.length()) out += ",";
    out += t;
  }
  return out;
}
static void bleAllow() {
  if (g_findUntil) oatble::setAllowList("");                       // finding: every real sensor
  else oatble::setAllowList(g_bleMacs.length() ? g_bleMacs.c_str() : BLE_NOBODY);
}
static void bleChosen() {
  for (int k = 0; k < 4; k++) { if (g_bleDev[k].used && g_bleDev[k].slot >= 0) oatcore::release(g_bleDev[k].slot); g_bleDev[k] = BleDev(); g_bleDev[k].slot = -1; }
  int k = 0, from = 0;
  while (k < 4 && from < (int)g_bleMacs.length()) {
    int c = g_bleMacs.indexOf(',', from); if (c < 0) c = g_bleMacs.length();
    String t = g_bleMacs.substring(from, c); from = c + 1;
    if (t.length() != 17) continue;
    BleDev& d = g_bleDev[k++];
    d.used = true; strlcpy(d.mac, t.c_str(), sizeof d.mac); d.t = d.h = NAN; d.batt = -1; d.slot = -1;
  }
  if (g_bleOn) bleAllow();
}
static void onBle(const oatble::Value& x) {                         // the decode worker's task
  if (!g_bleQ) return;
  BleVal b; memset(&b, 0, sizeof b);
  strlcpy(b.mac, x.mac, sizeof b.mac); strlcpy(b.name, x.name, sizeof b.name);
  strlcpy(b.brand, x.brand, sizeof b.brand); strlcpy(b.model, x.modelId && x.modelId[0] ? x.modelId : x.model, sizeof b.model);
  strlcpy(b.meas, x.measurement, sizeof b.meas); strlcpy(b.unit, x.unit, sizeof b.unit);
  b.kind = x.kind; b.mapped = x.mapped; b.v = (float)x.value; b.rssi = (int16_t)x.rssi;
  xQueueSend(g_bleQ, &b, 0);
}
static void bleNote(BleDev& d, const BleVal& b) {
  d.at = millis(); d.rssi = b.rssi;
  if (b.name[0]) strlcpy(d.name, b.name, sizeof d.name);
  if (b.brand[0]) strlcpy(d.brand, b.brand, sizeof d.brand);
  if (b.model[0]) strlcpy(d.model, b.model, sizeof d.model);
  if (!strcmp(b.meas, "temperature")) d.t = b.v;
  else if (!strcmp(b.meas, "humidity")) d.h = b.v;
  else if (!strcmp(b.meas, "battery")) d.batt = (int)b.v;
}
static void blePoll(unsigned long now) {
  if (!g_bleQ) return;
  if (g_findUntil && due(now, g_findUntil)) { g_findUntil = 0; bleAllow(); Serial.println("[timer] Bluetooth find finished: `ble` lists what it heard"); }
  BleVal b;
  for (int n = 0; n < 16 && xQueueReceive(g_bleQ, &b, 0) == pdTRUE; n++) {
    if (g_findUntil) {                                               // finding: note it in the heard list
      int k = -1, f = -1;
      for (int i = 0; i < 8; i++) { if (g_heard[i].used && !strcasecmp(g_heard[i].mac, b.mac)) { k = i; break; } if (!g_heard[i].used && f < 0) f = i; }
      if (k < 0 && f >= 0) { k = f; g_heard[k] = BleDev(); g_heard[k].used = true; strlcpy(g_heard[k].mac, b.mac, sizeof g_heard[k].mac); g_heard[k].t = g_heard[k].h = NAN; g_heard[k].batt = -1; }
      if (k >= 0) bleNote(g_heard[k], b);
    }
    for (int k = 0; k < 4; k++) {
      BleDev& d = g_bleDev[k];
      if (!d.used || strcasecmp(d.mac, b.mac)) continue;
      if (d.slot < 0) {
        d.slot = oatcore::slotFor(d.mac, d.mac);
        if (b.brand[0] || b.model[0]) oatcore::slotMeta(d.slot, b.brand, b.model);
        if (b.name[0]) oatcore::slotName(d.slot, b.name);
      }
      bleNote(d, b);
      if (!strcmp(b.meas, "rssi")) oatcore::slotLink(d.slot, b.rssi, d.batt);
      else if (b.mapped) oatcore::fold(d.slot, b.meas, b.unit, b.kind, b.v);
    }
  }
}
static void bleBegin() {
  g_bleQ = xQueueCreate(8, sizeof(BleVal));          // four sensors at most: small queues keep heap for the web and the push
  oatble::Options o; o.intervalMs = 160; o.windowMs = 40; o.queueLen = 16;          // listen a quarter of the time: the plugs share this radio
  oatble::setAllowList(g_bleMacs.length() ? g_bleMacs.c_str() : BLE_NOBODY);   // before the first advert
  g_bleOn = g_bleQ && oatble::begin(onBle, o);
  bleChosen();
  Serial.printf("[timer] Bluetooth: %s, %s\n", g_bleOn ? "listening" : "FAILED to start", g_bleMacs.length() ? g_bleMacs.c_str() : "no sensors chosen yet (`ble find`)");
}
static String bleFind() {
  if (!g_bleOn) return "Bluetooth did not start on this board.";
  for (int i = 0; i < 8; i++) g_heard[i] = BleDev();
  g_findUntil = millis() + 30000UL; if (!g_findUntil) g_findUntil = 1;
  bleAllow();
  return "Listening for Bluetooth sensors for 30 seconds.";
}
#endif

// ---------------------------------------------------------------------------
// 8. The smart plugs. Four slots, one per role. Every call to plugService() makes
//    at most ONE request, and the slots take turns, so four plugs never arrive at the
//    page as a burst. A plug that does not answer costs at most 2.5 s.
// ---------------------------------------------------------------------------
static PlugSet g_ps[N_ROLES];
static PlugRt  g_pr[N_ROLES];
static String  g_plugNote[N_ROLES];
static String  g_pairSsid; static uint8_t g_pairRole = R_PUMP1;
static String  g_pairMsg;
static FoundNet g_found[10];
static int      g_nFound = 0;
// 3.0.6: pairing starts 1.5 s after the request, so the answer reaches the page before the
// radio leaves; it joins on the channel the scan saw; and it times each part for the bench.
static unsigned long g_pairAt = 0, g_pairDoneAt = 0, g_pairWaitFrom = 0;
static int8_t g_pairWaitRole = -1;
static int     g_rr = 0;
static const char* ROLE_NAME[N_ROLES] = { "Tower 1 pump", "Tower 1 lights", "Tower 2 pump", "Tower 2 lights" };
static bool isLight(int k) { return k == R_LIGHT1 || k == R_LIGHT2; }
static int  towerOf(int k) { return k >= R_PUMP2 ? 1 : 0; }

static void plugsSave() { for (int k = 0; k < N_ROLES; k++) g_ps[k].magic = PLUG_MAGIC; oatcore::blobSave("plugs", g_ps, sizeof(g_ps)); }
static void plugReset(int k) { g_pr[k] = PlugRt(); g_pr[k].sent = -1; g_pr[k].tzSent = 99999; }

// The longest a watering can last under a tower's plan, plus two minutes: the cap a
// pump plug keeps on its own in "stops" mode. None while a pattern is Always on.
static uint32_t pumpCap(int i, bool failOn) {
  if (failOn) return 0;
  const Tower& t = plan.t[i];
  if (t.day.mode == PAT_ALWAYS || t.night.mode == PAT_ALWAYS) return 0;
  uint32_t m = 60;
  if (t.day.mode == PAT_CYCLE   && t.day.runS   > m) m = t.day.runS;
  if (t.night.mode == PAT_CYCLE && t.night.runS > m) m = t.night.runS;
  return m + 120;
}
// What the plug's stored settings depend on; a change means "send them again".
static uint32_t plugSig(int k) {
  int i = towerOf(k);
  if (!isLight(k)) return pumpCap(i, g_ps[k].fail) * 4 + g_ps[k].fail;
  return ((uint32_t)plan.t[i].onMin << 16) ^ ((uint32_t)plan.t[i].offMin << 4) ^ (plan.t[i].sched << 3) ^ g_ps[k].fail ^ 0x80000000UL;
}
static int plugWant(int k) {
  int i = towerOf(k);
  if (isLight(k)) return lightsWant(i);
  return active(i) && cy[i].pumpOn ? 1 : 0;
}
static uint32_t plugFind(const uint8_t* mac) {
  oatcore::Neighbour nb[10];
  int n = oatcore::neighbours(nb, 10);
  for (int i = 0; i < n; i++) if (!memcmp(nb[i].mac, mac, 6)) return nb[i].ip;
  return 0;
}
static bool plugCmd(int k, const String& c, oatctl::PlugReply* out = nullptr) {
  PlugRt& r = g_pr[k];
  mark(A_PLUG);
  oatctl::PlugReply rep = oatctl::tasmota(r.ip, c);
  if (out) *out = rep;
  bool ok = rep.code == 200;
  unsigned long now = millis();
  if (ok) {
    r.okAt = now;
    if (!r.up && r.lostLogged) logEv(EV_PLUG_BACK, towerOf(k), k);
    r.up = true; r.lostSince = 0; r.lostLogged = false;
  } else {
    r.up = false; r.ip = 0; r.tryAt = now + 5000; r.setDone = false;
    if (!r.lostSince) r.lostSince = now;
  }
  return ok;
}
// One step for one plug. Returns true if it sent a request.
static bool plugService(int k, unsigned long now) {
  PlugSet& s = g_ps[k]; PlugRt& r = g_pr[k];
  if (!s.have) { g_plugNote[k] = ""; return false; }
  if (r.tryAt && !due(now, r.tryAt)) return false;
  r.tryAt = 0;
  if (!r.ip) {
    r.ip = plugFind(s.mac);
    if (!r.ip) {
      r.up = false; r.setDone = false;
      if (!r.lostSince) r.lostSince = now;
      if (!r.lostLogged && now - r.lostSince > 60000UL) { r.lostLogged = true; logEv(EV_PLUG_LOST, towerOf(k), k); }
      g_plugNote[k] = "Not on this timer's network. It holds its own safe state until it is back.";
      r.tryAt = now + 5000;
      return false;
    }
    r.setStep = 0; r.setDone = false; r.clockAt = 0; r.tzSent = 99999;   // back (or new): everything again
    g_plugNote[k] = "";
    if (g_pairWaitRole == k) {
      g_pairMsg = String(ROLE_NAME[k]) + " plug is on this timer's network, " + String((now - g_pairWaitFrom + 500) / 1000) + " s after pairing. Done.";
      g_pairWaitRole = -1; g_pairDoneAt = now; if (!g_pairDoneAt) g_pairDoneAt = 1;
    }
  }
  // 1. Settings: our network only, then the safe state (and for lights, the schedule).
  if (!r.setDone || r.setSig != plugSig(k)) {
    if (r.setDone) { r.setDone = false; r.setStep = 1; }                 // only the safe state changed
    if (r.setStep == 0) {
      oatctl::PlugReply rep;
      if (!plugCmd(k, "SSID", &rep)) return true;
      String s1, s2, name = oatcore::networkName();
      if (oatctl::ssidsFrom(rep.body, s1, s2) && (s1 != name || s2 != name)) {
        String key = oatcore::networkKey();
        if (!oatctl::keyFitsBacklog(key)) { g_plugNote[k] = "This timer's Wi-Fi password contains ';', which a plug cannot be sent. Change it on Setup."; r.tryAt = now + 30000; return true; }
        plugCmd(k, oatctl::tasmotaJoin(name, key));
        r.ip = 0; r.tryAt = now + 8000;
        g_plugNote[k] = "Setting the plug to this timer's network only.";
        return true;
      }
      r.setStep = 1; return true;
    }
    int i = towerOf(k);
    if (!isLight(k)) {
      if (!plugCmd(k, oatctl::tasmotaSetup(s.fail, pumpCap(i, s.fail)))) return true;
    } else if (r.setStep == 1) {
      if (!plugCmd(k, oatctl::tasmotaLightSetup(s.fail, plan.t[i].sched, plan.t[i].onMin, plan.t[i].offMin))) return true;
      r.setStep = 2; return true;
    } else {
      if (!plugCmd(k, oatctl::tasmotaLightRule(s.fail))) return true;
    }
    r.setDone = true; r.setSig = plugSig(k); r.sent = -1; r.setStep = 0;
    Serial.printf("[timer] %s plug %s set\n", ROLE_NAME[k], oatctl::macStr(s.mac).c_str());
    return true;
  }
  // 2. A lights plug keeps its own clock for its timers: our zone and the time, hourly
  //    and whenever the zone's offset changes (daylight saving).
  if (isLight(k) && clockOk() && (r.tzSent != tzMinutes() || !r.clockAt || now - r.clockAt > 3600000UL)) {
    int tz = tzMinutes();
    if (plugCmd(k, oatctl::tasmotaClock(tz, (uint32_t)time(nullptr)))) { r.tzSent = tz; r.clockAt = now; }
    return true;
  }
  // 3. Follow what it should be doing (a lights plug with no schedule or no clock is left alone).
  int want = plugWant(k);
  if (want >= 0 && r.sent != want) {
    if (plugCmd(k, oatctl::tasmotaSwitch(want == 1))) { r.sent = want; r.beatAt = now + oatctl::PLUG_BEAT_MS; }
    g_plugNote[k] = "";
    return true;
  }
  // 4. Check in. Every second check-in asks what it is doing, and puts it right.
  if (!r.beatAt || due(now, r.beatAt)) {
    r.beatAt = now + oatctl::PLUG_BEAT_MS;
    if (want >= 0 && ++r.beats % 2 == 0) {
      oatctl::PlugReply rep;
      if (!plugCmd(k, "Power1", &rep)) return true;
      int p = oatctl::powerFrom(rep.body);
      if (p >= 0 && p != want) { logEv(EV_PLUG_FIXED, towerOf(k), k); r.sent = -1; }
      return true;
    }
    plugCmd(k, oatctl::tasmotaBeat());
    return true;
  }
  return false;
}
static void plugsService(unsigned long now) {
  for (int j = 0; j < N_ROLES; j++) {
    int k = (g_rr + j) % N_ROLES;
    if (plugService(k, now)) { g_rr = (k + 1) % N_ROLES; return; }
  }
}

// Our password is changing: every plug must learn it while it can still hear us.
static void timerRekey(const String& ssid, const String& key) {
  if (!oatctl::keyFitsBacklog(key)) { Serial.println("[timer] the new password contains ';': the plugs cannot be told it"); return; }
  for (int k = 0; k < N_ROLES; k++) {
    if (!g_ps[k].have) continue;
    if (!g_pr[k].ip) g_pr[k].ip = plugFind(g_ps[k].mac);
    if (!g_pr[k].ip) continue;
    feedLoopWDT();
    if (plugCmd(k, oatctl::tasmotaJoin(ssid, key))) Serial.printf("[timer] %s plug told the new Wi-Fi password\n", ROLE_NAME[k]);
    g_pr[k].ip = 0; g_pr[k].tryAt = millis() + 8000;
  }
}

// Pairing: join a new plug's setup hotspot, learn its MAC, hand it our network.
struct PairCtx { uint8_t mac[6]; bool gotMac; String msg; };
static bool pairJob(uint32_t gw, void* vctx) {
  PairCtx* c = (PairCtx*)vctx;
  oatctl::PlugReply r = oatctl::tasmota(gw, "Status 5", 3000);
  if (r.code != 200 || !oatctl::macFrom(r.body, c->mac)) { c->msg = "Joined that network, but nothing there answered as a Tasmota plug. Nothing was changed."; return false; }
  c->gotMac = true;
  String key = oatcore::networkKey();
  if (!oatctl::keyFitsBacklog(key)) { c->msg = "This timer's Wi-Fi password contains ';', which a plug cannot be sent. Change it on Setup first."; return false; }
  r = oatctl::tasmota(gw, oatctl::tasmotaJoin(oatcore::networkName(), key), 3000);
  if (r.code != 200) { c->msg = "The plug did not take this network's name and password."; return false; }
  return true;
}
static void usePlug(int role, const uint8_t* mac) {
  for (int k = 0; k < N_ROLES; k++) if (k != role && g_ps[k].have && !memcmp(g_ps[k].mac, mac, 6)) { g_ps[k].have = 0; plugReset(k); }   // one plug, one role
  memcpy(g_ps[role].mac, mac, 6); g_ps[role].have = 1;
  plugsSave(); plugReset(role);
  logEv(EV_PLUG_PAIRED, towerOf(role), role);
}
static void runPairing() {
  mark(A_PAIR);
  String ssid = g_pairSsid; g_pairSsid = "";
  PairCtx c; c.gotMac = false;
  String why;
  uint8_t ch = 0; const uint8_t* bs = nullptr;
  for (int i = 0; i < g_nFound; i++) if (ssid == g_found[i].ssid) { ch = g_found[i].channel; bs = g_found[i].bssid; break; }
  unsigned long t0 = millis();
  bool ok = oatcore::visitNetwork(ssid, "", pairJob, &c, why, ch, bs);
  unsigned long took = (millis() - t0 + 500) / 1000;
  if (ok) {
    usePlug(g_pairRole, c.mac);
    g_pr[g_pairRole].tryAt = millis() + 8000;                      // it restarts, then joins us
    g_pairWaitFrom = millis(); g_pairWaitRole = g_pairRole;
    g_pairMsg = "Paired " + oatctl::macStr(c.mac) + " as " + ROLE_NAME[g_pairRole] + " (" + String(took) + " s with the plug). Waiting for it to restart and join this timer's network, usually 20 to 40 seconds.";
  } else g_pairMsg = (c.msg.length() ? c.msg : why) + " (" + String(took) + " s)";
  g_pairDoneAt = millis(); if (!g_pairDoneAt) g_pairDoneAt = 1;
  Serial.println("[timer] pairing: " + g_pairMsg);
  mark(A_PAIR);
}

// ---------------------------------------------------------------------------
// 9. The cycle, per tower (2.0's, with a tower index).
// ---------------------------------------------------------------------------
static void startStep(int i, Phase ph, bool isNight, unsigned long now) {
  Cyc& c = cy[i];
  c.stepNight = isNight; c.stepStart = now; c.manual = 0;
  if (!active(i)) { c.phase = PH_IDLE; c.stepLen = 0; setPump(i, false); return; }
  const Pattern& p = pat(i, isNight);
  if (p.mode == PAT_ALWAYS) { c.phase = PH_ALWAYS; c.stepLen = 0; setPump(i, true);  return; }
  if (p.mode == PAT_OFF)    { c.phase = PH_OFF;    c.stepLen = 0; setPump(i, false); return; }
  c.phase = ph;
  c.stepLen = (ph == PH_RUN ? clampRun(p.runS) : clampRest(p.restS)) * 1000UL;
  setPump(i, ph == PH_RUN);
}
static void endRun(int i, unsigned long now) {
  Cyc& c = cy[i];
  if (c.manual == 2) return;                                      // a wiring check is not a watering
  uint32_t s = (now - c.stepStart + 500) / 1000;
  c.runs++; c.runSecs += s;
  logEv(EV_RUN, i, s);
}
static void dayChanged(int i, unsigned long now) {
  Cyc& c = cy[i];
  logEv(c.night ? EV_LIGHTS_OFF : EV_LIGHTS_ON, i);
  if (c.phase == PH_PAUSE || c.phase == PH_IDLE) return;
  const Pattern& p = pat(i, c.night);
  bool endless = c.phase == PH_ALWAYS || c.phase == PH_OFF;
  if (plan.change == CHG_NOW || endless || p.mode != PAT_CYCLE) {
    if (c.phase == PH_RUN) endRun(i, now);
    startStep(i, PH_RUN, c.night, now);
  }
}
// Day and night, per tower, from whichever source it has now. A change of SOURCE (the
// clock came back) that lands on the same answer changes nothing.
static void dayNightPoll(unsigned long now) {
  static unsigned long last = 0;
  if (last && now - last < 1000) return;
  last = now;
  for (int i = 0; i < 2; i++) {
    bool n = computeNight(i);
    if (!cy[i].nightKnown) { cy[i].night = n; cy[i].nightKnown = true; continue; }
    if (n != cy[i].night) { cy[i].night = n; dayChanged(i, now); }
  }
}
static void tick(int i, unsigned long now) {
  Cyc& c = cy[i];
  if (!active(i)) { if (c.phase != PH_IDLE) startStep(i, PH_REST, c.night, now); return; }
  if (c.phase == PH_IDLE) { startStep(i, PH_RUN, c.night, now); return; }
  if (c.phase == PH_PAUSE) {
    if (due(now, c.pauseUntil)) { logEv(EV_RESUME, i); startStep(i, PH_RUN, c.night, now); }
    return;
  }
  if (c.phase == PH_ALWAYS || c.phase == PH_OFF) {
    if (pat(i, c.night).mode != (c.phase == PH_ALWAYS ? PAT_ALWAYS : PAT_OFF)) startStep(i, PH_RUN, c.night, now);
    return;
  }
  if (c.stepLen && now - c.stepStart >= c.stepLen) {
    if (c.phase == PH_RUN) { endRun(i, now); startStep(i, PH_REST, c.night, now); }
    else startStep(i, PH_RUN, c.night, now);
    return;
  }
  if (now - c.stepStart > (MAX_STEP_S + 60) * 1000UL) {
    logEv(EV_GUARD, i, c.phase);
    if (c.phase == PH_RUN) endRun(i, now);
    startStep(i, c.phase == PH_RUN ? PH_REST : PH_RUN, c.night, now);
  }
}

// ---------------------------------------------------------------------------
// 10. The light sensor (2.0's: smoothed, a switch point, a gap above it, and 30
//     seconds of agreement before it believes a change)
// ---------------------------------------------------------------------------
static void readLight(unsigned long now) {
  if (g_ldrPin < 0) { g_light = -1; g_dark = false; return; }
  if (g_lastLight && now - g_lastLight < 500) return;
  g_lastLight = now;
  float pct = analogRead(g_ldrPin) * 100.0f / 4095.0f;
  if (g_brightLow) pct = 100.0f - pct;
  bool first = g_light < 0;
  g_light = first ? pct : g_light * 0.8f + pct * 0.2f;
  if (g_light < g_lightLo) g_lightLo = g_light;
  if (g_light > g_lightHi) g_lightHi = g_light;
  bool looksDark  = g_light < plan.dusk;
  bool looksLight = g_light > fminf(plan.dusk + DARK_HYST, 99.0f);
  if (first) { g_dark = looksDark; g_darkCandidateSince = 0; return; }
  bool wantFlip = g_dark ? looksLight : looksDark;
  if (!wantFlip) { g_darkCandidateSince = 0; return; }
  if (!g_darkCandidateSince) { g_darkCandidateSince = now; return; }
  if (now - g_darkCandidateSince < DARK_CONFIRM_MS) return;
  g_dark = !g_dark; g_darkCandidateSince = 0;
  g_lightChangedAt = now; g_lightLo = 101; g_lightHi = -1;
  Serial.println(g_dark ? "[timer] the light sensor sees dark" : "[timer] the light sensor sees light");
}
static bool lightStuck(unsigned long now) { return g_ldrPin >= 0 && g_light >= 0 && now - g_lightChangedAt >= STUCK_MS; }

// Proof: a tower's lights plug should be on, it said so, and the sensor has seen dark
// for 3 minutes. One sensor watches the room, so any tower's lights count.
static bool g_proofBad = false; static unsigned long g_proofSince = 0;
static void proofPoll(unsigned long now) {
  bool told = false;
  for (int i = 0; i < 2; i++) { int k = i == 0 ? R_LIGHT1 : R_LIGHT2; if (g_ps[k].have && g_pr[k].up && g_pr[k].sent == 1) told = true; }
  bool bad = told && g_ldrPin >= 0 && g_light >= 0 && g_dark;
  if (!bad) { g_proofSince = 0; g_proofBad = false; return; }
  if (!g_proofSince) g_proofSince = now;
  if (!g_proofBad && now - g_proofSince > 180000UL) { g_proofBad = true; logEv(EV_LIGHTS_DARK); Serial.println("[timer] the lights should be on, but the light sensor sees dark"); }
}

// ---------------------------------------------------------------------------
// 11. What each tower is doing, in words (the page shows these lines)
// ---------------------------------------------------------------------------
static void describe(int i, unsigned long now) {
  const Cyc& c = cy[i];
  if (!active(i)) { g_why[i] = "Not in use"; return; }
  uint8_t src = daySrc(i);
  String lights = src == SRC_SCHEDULE ? String(c.night ? "Lights off (schedule)" : "Lights on (schedule)")
                : src == SRC_SENSOR   ? String(c.night ? "Lights off (sensor)" : "Lights on (sensor)")
                : g_ldrPin < 0 ? String("No light schedule or sensor, day pattern") : String("Reading the light");
  switch (c.phase) {
    case PH_PAUSE:  g_why[i] = "Snoozed · pump off · " + hms(due(now, c.pauseUntil) ? 0 : (c.pauseUntil - now + 999) / 1000) + " left"; return;
    case PH_ALWAYS: g_why[i] = lights + " · pump on (always on)"; return;
    case PH_OFF:    g_why[i] = lights + " · pump off (off for this pattern)"; return;
    case PH_IDLE:   g_why[i] = "Not in use"; return;
    default: break;
  }
  uint32_t left = c.stepLen > now - c.stepStart ? (c.stepLen - (now - c.stepStart) + 999) / 1000 : 0;
  if (c.phase == PH_RUN) g_why[i] = lights + " · watering, " + hms(left) + " left of " + hms(c.stepLen / 1000) + (c.manual == 1 ? " (water now)" : (c.manual == 2 ? " (wiring check)" : ""));
  else                   g_why[i] = lights + " · resting, next watering in " + hms(left);
  if (c.stepNight != c.night && plan.change == CHG_FINISH) g_why[i] += " · then the " + String(c.night ? "night" : "day") + " pattern";
}

// The towers as readings: pump and lights state, and the water once judged.
static void foldTowers() {
  for (int i = 0; i < 2; i++) {
    if (!active(i) || g_towerSlot[i] < 0) continue;
    oatcore::fold(g_towerSlot[i], "pump", "", oat::KIND_STATE, cy[i].pumpOn ? 1 : 0);
    int lw = lightsWant(i);
    if (lw >= 0) oatcore::fold(g_towerSlot[i], "lights", "", oat::KIND_STATE, lw);
    if (g_water[i] >= 0) oatcore::fold(g_towerSlot[i], "water_low", "", oat::KIND_STATE, g_water[i]);
  }
}

// ---------------------------------------------------------------------------
// 12. Actions (the page's buttons and the Console)
// ---------------------------------------------------------------------------
static String doAction(const String& a, int i, uint32_t arg) {
  unsigned long now = millis();
  if (i < 0 || i > 1) i = 0;
  Cyc& c = cy[i];
  String t = plan.towers == 2 ? "Tower " + String(i + 1) + ": " : String("");
  if (!active(i)) return "Tower 2 is not in use. Turn it on under Tower 2.";
  if (a == "run" || a == "check") {
    if (c.phase == PH_RUN) endRun(i, now);
    if (c.phase == PH_PAUSE) logEv(EV_RESUME, i);
    const Pattern& p = pat(i, c.night);
    uint32_t s = a == "check" ? 5 : (p.mode == PAT_CYCLE ? p.runS : (plan.t[i].day.mode == PAT_CYCLE ? plan.t[i].day.runS : 60));
    c.phase = PH_RUN; c.stepNight = c.night; c.stepStart = now; c.stepLen = clampRun(s) * 1000UL; c.manual = a == "check" ? 2 : 1;
    setPump(i, true);
    if (a == "check") return t + (p.mode == PAT_ALWAYS ? "The pump runs for 5 seconds now. This pattern is Always on, so it stays on afterwards: use Snooze to see it stop."
                                                       : "The pump should run for 5 seconds now, then stop.");
    return t + "Watering now for " + hms(clampRun(s)) + ".";
  }
  if (a == "stop") {
    if (c.phase == PH_ALWAYS) return t + "This pattern is Always on, so the pump stays on. Use Snooze to stop it for a while.";
    if (c.phase != PH_RUN) return t + "Not watering right now.";
    endRun(i, now); startStep(i, PH_REST, c.night, now);
    if (c.phase == PH_ALWAYS) return t + "Stopped the watering, but this pattern is Always on, so the pump stays on. Use Snooze to stop it.";
    return t + "Stopped. Resting until the next watering.";
  }
  if (a == "pause") {
    uint32_t m = arg < 5 ? 30 : (arg > 240 ? 240 : arg);
    if (c.phase == PH_RUN) endRun(i, now);
    c.phase = PH_PAUSE; c.pauseUntil = now + m * 60000UL; c.stepStart = now; c.stepLen = 0;
    setPump(i, false);
    logEv(EV_PAUSE, i, m);
    return t + "Snoozed for " + String(m) + " minutes. The pump comes back by itself, starting with a watering.";
  }
  if (a == "resume") {
    if (c.phase != PH_PAUSE) return t + "Not paused.";
    logEv(EV_RESUME, i); startStep(i, PH_RUN, c.night, now);
    return t + "Resumed, starting with a watering.";
  }
  return "unknown action";
}

// ---------------------------------------------------------------------------
// 13. Web: the control page and its small JSON API. Every handler asks the core
//     first: a phone on the timer's own network is let in, a computer on the
//     farm's network gives the admin password.
// ---------------------------------------------------------------------------
static String jsonEsc(const String& s) {
  String o; o.reserve(s.length() + 4);
  for (size_t i = 0; i < s.length(); i++) { char c = s[i]; if (c == '"' || c == '\\') o += '\\'; if ((uint8_t)c >= 0x20) o += c; }
  return o;
}
static String jb(bool b) { return b ? "true" : "false"; }
static String jf(float v, int d = 1) { return isnan(v) ? String("null") : String(v, d); }
static String patJson(const Pattern& p) { return "{\"m\":" + String(p.mode) + ",\"run\":" + String(p.runS) + ",\"rest\":" + String(p.restS) + "}"; }

static String stateJson() {
  unsigned long now = millis();
  String j; j.reserve(5200);
  oatcore::NodeStatus ns = oatcore::status();
  j += "{\"fw\":\"" FW_SEMVER "\",\"ble\":";
#if defined(OAT_CT_BLE)
  j += "true";
#else
  j += "false";
#endif
  j += ",\"towers\":" + String(plan.towers) + ",\"dusk\":" + String(plan.dusk) + ",\"change\":" + String(plan.change) + ",\"power\":" + String(plan.power);
  j += ",\"clock\":{\"ok\":" + jb(clockOk()) + ",\"set\":" + jb(oatcore::clockValid()) + ",\"tz\":" + jb(g_tz.length() > 0) + ",\"now\":\"" + jsonEsc(clockText()) + "\"}";
  j += ",\"net\":{\"wifi\":" + jb(ns.wifi) + ",\"ip\":\"" + ns.ip + "\",\"own\":\"" + jsonEsc(ns.apSsid) + "\",\"pushok\":" + String(ns.pushOk) + ",\"pushfail\":" + String(ns.pushFail) +
       ",\"lastok\":" + jb(ns.lastPushOk) + ",\"pushago\":" + String(ns.lastPushMs ? (long)((now - ns.lastPushMs) / 1000) : -1) + ",\"msg\":\"" + jsonEsc(ns.lastPushMsg) + "\"}";
  j += ",\"t\":[";
  for (int i = 0; i < 2; i++) {
    describe(i, now);
    const Cyc& c = cy[i]; const Tower& t = plan.t[i];
    if (i) j += ",";
    j += "{\"day\":" + patJson(t.day) + ",\"night\":" + patJson(t.night) + ",\"on\":" + String(t.onMin) + ",\"off\":" + String(t.offMin) + ",\"sched\":" + String(t.sched);
    j += ",\"why\":\"" + jsonEsc(g_why[i]) + "\",\"pump\":" + jb(c.pumpOn) + ",\"phase\":" + String(c.phase) + ",\"isnight\":" + jb(c.night);
    j += ",\"src\":" + String(daySrc(i)) + ",\"lights\":" + String(lightsWant(i)) + ",\"water\":" + String(g_water[i]) + ",\"float\":" + jb(g_floatPin[i] >= 0);
    j += ",\"resting\":" + jb(!c.pumpOn && now - c.lastSwitch >= FLOAT_SETTLE_MS);
    j += ",\"relay\":" + String(relayPin(i)) + ",\"runs\":" + String(c.runs) + ",\"runsecs\":" + String(c.runSecs) + "}";
  }
  j += "],\"light\":" + String(g_light < 0 ? -1 : (int)(g_light + 0.5f)) + ",\"ldr\":" + jb(g_ldrPin >= 0) + ",\"dark\":" + jb(g_dark);
  j += ",\"stuck\":" + jb(lightStuck(now)) + ",\"proof\":" + jb(g_proofBad);
  j += ",\"lo\":" + String(g_lightHi < 0 ? -1 : (int)(g_lightLo + 0.5f)) + ",\"hi\":" + String(g_lightHi < 0 ? -1 : (int)(g_lightHi + 0.5f));
  j += ",\"nc\":" + jb(g_wiredNC) + ",\"up\":" + String(now);
  j += ",\"plugs\":[";
  for (int k = 0; k < N_ROLES; k++) {
    const PlugSet& s = g_ps[k]; const PlugRt& r = g_pr[k];
    if (k) j += ",";
    j += "{\"have\":" + jb(s.have) + ",\"mac\":\"" + (s.have ? oatctl::macStr(s.mac) : String("")) + "\",\"ip\":\"" + (r.ip ? IPAddress(r.ip).toString() : String("")) +
         "\",\"up\":" + jb(r.up) + ",\"ago\":" + String(r.okAt ? (long)((now - r.okAt) / 1000) : -1) + ",\"fail\":" + String(s.fail) +
         ",\"set\":" + jb(r.setDone) + ",\"sent\":" + String(r.sent) + ",\"note\":\"" + jsonEsc(g_plugNote[k]) + "\"}";
  }
  j += "],\"pairing\":" + jb(g_pairSsid.length() > 0) + ",\"pairmsg\":\"" + jsonEsc(g_pairMsg) + "\",\"pairago\":" + String(g_pairDoneAt ? (long)((millis() - g_pairDoneAt) / 1000) : -1) + ",\"pairwait\":" + jb(g_pairWaitRole >= 0);
  j += ",\"s\":{\"ds\":[";
  for (int i = 0; i < g_nDs; i++) j += String(i ? "," : "") + "{\"id\":\"" + String(oatcore::slotId(g_ds[i].slot)) + "\",\"t\":" + (g_ds[i].ok ? String(g_ds[i].t, 2) : String("null")) + "}";
  j += "],\"sht\":[";
  bool first = true;
  for (int i = 0; i < 2; i++) if (g_sht[i].present) { j += String(first ? "" : ",") + "{\"id\":\"" + String(oatcore::slotId(g_sht[i].slot)) + "\",\"t\":" + (g_sht[i].ok ? String(g_sht[i].t, 2) : String("null")) + ",\"h\":" + (g_sht[i].ok ? String(g_sht[i].h, 1) : String("null")) + "}"; first = false; }
  j += "],\"co2\":" + String(g_scd.present ? "{\"ppm\":" + (g_scd.ok ? String(g_scd.co2) : String("null")) + ",\"asc\":" + jb(g_co2Asc) + ",\"warm\":" + String((long)((now - g_scd.since) / 1000)) +
       ",\"cal\":" + (g_scd.calOk ? String(g_scd.lastCal) : String("null")) + "}" : String("null"));
  j += ",\"bt\":[";
#if defined(OAT_CT_BLE)
  first = true;
  for (int k = 0; k < 4; k++) if (g_bleDev[k].used) {
    const BleDev& d = g_bleDev[k];
    j += String(first ? "" : ",") + "{\"mac\":\"" + d.mac + "\",\"name\":\"" + jsonEsc(d.name) + "\",\"t\":" + jf(d.t) + ",\"h\":" + jf(d.h) + ",\"batt\":" + String(d.batt) +
         ",\"rssi\":" + String(d.rssi) + ",\"ago\":" + String(d.at ? (long)((now - d.at) / 1000) : -1) + "}";
    first = false;
  }
#endif
  j += "]},\"note\":\"" + jsonEsc(g_hwNote) + "\",\"plan\":{\"load\":\"" + jsonEsc(g_planLoad) + "\",\"save\":\"" + jsonEsc(g_planSave) + "\",\"nvs\":\"" + jsonEsc(nvsText()) + "\"},\"mem\":{\"free\":" + String(ESP.getFreeHeap()) + ",\"big\":" + String(ESP.getMaxAllocHeap()) +
       ",\"low\":" + String(g_lowSeen == UINT32_MAX ? 0 : g_lowSeen) + ",\"at\":" + String(g_lowAt) + ",\"what\":\"" + jsonEsc(g_lowWhat) + "\"},\"log\":[";
  for (int k = 0; k < g_logN; k++) {
    const Ev& e = g_log[(g_logHead - 1 - k + LOG_N) % LOG_N];
    if (k) j += ",";
    j += "[" + String(e.t) + "," + String(e.kind) + "," + String(e.tower) + "," + String(e.a) + "]";
  }
  j += "]}";
  return j;
}

static uint32_t argU(const String& k, uint32_t lo, uint32_t hi, uint32_t cur) {
  if (!oatcore::web().hasArg(k)) return cur;
  long v = oatcore::web().arg(k).toInt();
  return v < (long)lo ? lo : (v > (long)hi ? hi : (uint32_t)v);
}

static void apiSet() {
  if (!webAuth()) return;
  Plan before = plan;
  int i = (int)argU("t", 0, 1, 0);
  Tower& t = plan.t[i];
  t.day.mode    = argU("dm", 0, 2, t.day.mode);
  t.day.runS    = argU("drun", MIN_RUN_S, MAX_STEP_S, t.day.runS);
  t.day.restS   = argU("drest", MIN_REST_S, MAX_STEP_S, t.day.restS);
  t.night.mode  = argU("nm", 0, 2, t.night.mode);
  t.night.runS  = argU("nrun", MIN_RUN_S, MAX_STEP_S, t.night.runS);
  t.night.restS = argU("nrest", MIN_REST_S, MAX_STEP_S, t.night.restS);
  t.onMin       = argU("on", 0, 1439, t.onMin);
  t.offMin      = argU("off", 0, 1439, t.offMin);
  t.sched       = argU("sched", 0, 1, t.sched);
  plan.towers   = argU("towers", 1, 2, plan.towers);
  plan.dusk     = argU("dusk", 2, 90, plan.dusk);
  plan.change   = argU("change", 0, 1, plan.change);
  plan.power    = argU("power", 0, 1, plan.power);
  if (memcmp(&plan, &before, sizeof(Plan)) != 0) {
    planChanged();
    unsigned long now = millis();
    // A pattern's mode changed under the running step: start afresh. A changed time
    // applies to the step under way, like turning the dial on a box timer.
    const Cyc& c = cy[i];
    const Pattern& b = c.stepNight ? before.t[i].night : before.t[i].day;
    const Pattern& a = pat(i, c.stepNight);
    if (c.phase != PH_PAUSE && c.phase != PH_IDLE && b.mode != a.mode) { if (c.phase == PH_RUN) endRun(i, now); startStep(i, PH_RUN, cy[i].night, now); }
    else if (c.phase == PH_RUN && c.manual == 0 && a.runS != b.runS) cy[i].stepLen = clampRun(a.runS) * 1000UL;
    else if (c.phase == PH_REST && a.restS != b.restS) cy[i].stepLen = clampRest(a.restS) * 1000UL;
    if (plan.dusk != before.dusk) g_darkCandidateSince = 0;
    logEv(EV_CHANGED, i);
  }
  oatcore::web().send(200, "application/json", stateJson());
}
static void apiDo() {
  if (!webAuth()) return;
  auto& w = oatcore::web();
  String r = doAction(w.arg("a"), (int)w.arg("t").toInt(), (uint32_t)w.arg("m").toInt());
  w.send(200, "application/json", "{\"result\":\"" + jsonEsc(r) + "\"}");
}
static void apiState() { if (!webAuth()) return; oatcore::web().send(200, "application/json", stateJson()); }

// The phone's clock and zone. The zone is kept; the time is taken only when the board
// has none (internet time wins whenever it has it).
static void apiClock() {
  if (!webAuth()) return;
  auto& w = oatcore::web();
  String tz = w.arg("tz"); tz.trim();
  String r;
  if (tz.length() && tz.length() < 60) {
    if (tz != g_tz) { g_tz = tz; oatcore::blobSave("tz", g_tz.c_str(), g_tz.length() + 1); oatcore::setTimeZone(g_tz); logEv(EV_CLOCK); r = "Time zone set from this phone."; }
  }
  uint32_t ep = (uint32_t)strtoul(w.arg("epoch").c_str(), nullptr, 10);
  if (ep && !oatcore::clockValid()) { oatcore::setClock(ep); r += String(r.length() ? " " : "") + "Clock set from this phone."; }
  w.send(200, "application/json", "{\"result\":\"" + jsonEsc(r) + "\"}");
}

// Find plugs (2.0.2): open networks in the air, "tasmota-" first, and devices on our
// network that answer as Tasmota.
static int plugScan() {
  mark(A_SCAN);
  oatcore::SeenNet seen[20];
  int n = oatcore::scanNetworks(seen, 20);
  String mine = oatcore::networkName();
  g_nFound = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < n && g_nFound < 10; i++) {
      String id = seen[i].ssid;
      bool tas = id.startsWith("tasmota-");
      if (!seen[i].open || !id.length() || id == mine || id.startsWith("OAT-") || tas != (pass == 0)) continue;   // OAT-: another board's setup network
      FoundNet& f = g_found[g_nFound++];
      strlcpy(f.ssid, seen[i].ssid, sizeof(f.ssid)); f.rssi = seen[i].rssi; f.tas = tas;
      f.channel = seen[i].channel; memcpy(f.bssid, seen[i].bssid, 6);
    }
  return g_nFound;
}
static int plugNear(uint8_t macs[][6], uint32_t* ips, int max) {
  oatcore::Neighbour nb[10];
  int m = oatcore::neighbours(nb, 10), k = 0;
  for (int i = 0; i < m && i < 8 && k < max; i++) {
    if (!nb[i].ip) continue;
    feedLoopWDT();
    oatctl::PlugReply r = oatctl::tasmota(nb[i].ip, "Status", 1500);
    if (r.code != 200 || !oatctl::looksTasmota(r.body)) continue;
    memcpy(macs[k], nb[i].mac, 6); ips[k] = nb[i].ip; k++;
  }
  return k;
}
static String pairStart(const String& ssid, int role) {
  if (!ssid.length() || ssid.length() > 32 || ssid == oatcore::networkName()) return "That is not a plug's setup hotspot.";
  if (role < 0 || role >= N_ROLES) return "Pair it as which plug? 1 = tower 1 pump, 2 = tower 1 lights, 3 = tower 2 pump, 4 = tower 2 lights.";
  g_pairSsid = ssid; g_pairRole = role; g_pairMsg = "Pairing " + ssid + " as " + ROLE_NAME[role] + "...";
  g_pairAt = millis() + 1500; g_pairWaitRole = -1;
  return "Pairing. This timer's Wi-Fi goes away for about 10 seconds: if your phone moves to another network, join this one again.";
}
static void apiPlugFind() {
  if (!webAuth()) return;
  plugScan();
  String j = "{\"hot\":[";
  for (int i = 0; i < g_nFound; i++)
    j += String(i ? "," : "") + "{\"ssid\":\"" + jsonEsc(g_found[i].ssid) + "\",\"rssi\":" + String(g_found[i].rssi) + ",\"tas\":" + jb(g_found[i].tas) + "}";
  j += "],\"near\":[";
  uint8_t macs[8][6]; uint32_t ips[8];
  int k = plugNear(macs, ips, 8);
  for (int i = 0; i < k; i++) {
    int role = -1;
    for (int r = 0; r < N_ROLES; r++) if (g_ps[r].have && !memcmp(g_ps[r].mac, macs[i], 6)) role = r;
    j += String(i ? "," : "") + "{\"mac\":\"" + oatctl::macStr(macs[i]) + "\",\"ip\":\"" + IPAddress(ips[i]).toString() + "\",\"role\":" + String(role) + "}";
  }
  j += "]}";
  oatcore::web().send(200, "application/json", j);
}
static void apiPlug() {
  if (!webAuth()) return;
  auto& w = oatcore::web();
  String a = w.arg("a"), r;
  int role = w.hasArg("role") ? (int)w.arg("role").toInt() : -1;
  bool okRole = role >= 0 && role < N_ROLES;
  if (a == "pair") r = pairStart(w.arg("ssid"), role);
  else if (a == "use") {
    uint8_t m[6];
    if (!okRole) r = "Which plug?";
    else if (!oatctl::macParse(w.arg("mac"), m)) r = "Not a plug address.";
    else { usePlug(role, m); r = "Using the plug " + oatctl::macStr(m) + " as " + ROLE_NAME[role] + "."; }
  } else if (a == "forget" && okRole) {
    if (g_ps[role].have) logEv(EV_PLUG_FORGOT, towerOf(role), role);
    g_ps[role].have = 0; plugsSave(); plugReset(role); g_plugNote[role] = "";
    r = String(ROLE_NAME[role]) + " forgotten. The plug keeps its last settings until you pair it again or reset it.";
  } else if (a == "fail" && okRole) {
    uint8_t v = (uint8_t)w.arg("v").toInt();
    g_ps[role].fail = isLight(role) ? (v > 2 ? 0 : v) : (v ? 1 : 0); plugsSave();
    r = isLight(role) ? (g_ps[role].fail == oatctl::LIGHT_KEEP ? "If the timer goes quiet, these lights keep their schedule." : g_ps[role].fail == oatctl::LIGHT_ON ? "If the timer goes quiet, these lights stay on." : "If the timer goes quiet, these lights go off.")
                      : (g_ps[role].fail ? "If the timer goes quiet, this pump keeps running." : "If the timer goes quiet, this pump stops.");
  } else r = "unknown";
  w.send(200, "application/json", "{\"result\":\"" + jsonEsc(r) + "\"}");
}
static void apiCo2() {
  if (!webAuth()) return;
  auto& w = oatcore::web();
  String r = scdCalibrate((uint16_t)w.arg("ppm").toInt());
  w.send(200, "application/json", "{\"result\":\"" + jsonEsc(r) + "\"}");
}
#if defined(OAT_CT_BLE)
static void apiBle() {
  if (!webAuth()) return;
  auto& w = oatcore::web();
  String a = w.arg("a"), r;
  if (a == "find") r = bleFind();
  else if (a == "use") {
    String why, m = normMacs(w.arg("macs"), why);
    if (why.length()) r = why;
    else { g_bleMacs = m; oatcore::blobSave("blemacs", g_bleMacs.c_str(), g_bleMacs.length() + 1); bleChosen(); r = m.length() ? "Listening to " + m + "." : "No Bluetooth sensors chosen."; }
  }
  unsigned long now = millis();
  String j = "{\"result\":\"" + jsonEsc(r) + "\",\"finding\":" + jb(g_findUntil != 0) + ",\"left\":" + String(g_findUntil ? (long)((g_findUntil - now) / 1000) : 0) + ",\"heard\":[";
  bool first = true;
  for (int i = 0; i < 8; i++) if (g_heard[i].used) {
    const BleDev& d = g_heard[i];
    j += String(first ? "" : ",") + "{\"mac\":\"" + d.mac + "\",\"name\":\"" + jsonEsc(d.name) + "\",\"brand\":\"" + jsonEsc(d.brand) + "\",\"model\":\"" + jsonEsc(d.model) +
         "\",\"t\":" + jf(d.t) + ",\"h\":" + jf(d.h) + ",\"rssi\":" + String(d.rssi) + "}";
    first = false;
  }
  j += "],\"chosen\":\"" + g_bleMacs + "\"}";
  w.send(200, "application/json", j);
}
#endif
static void pageRoot() {
  if (!webAuth()) return;
  // Sent in pieces: built as one String the page needs a free block of ~24 KB, which
  // the Bluetooth image does not always have, and then only the header went out (3.0.0 bench).
  auto& w = oatcore::web();
  w.setContentLength(CONTENT_LENGTH_UNKNOWN);
  w.send(200, "text/html", "");
  w.sendContent(oatcore::pageHead());
  w.sendContent_P(TIMER_PAGE);
  w.sendContent(oatcore::pageFoot());
  w.sendContent("");
}
static void timerRoutes() {
  auto& w = oatcore::web();
  w.on("/",          HTTP_GET,  pageRoot);
  w.on("/api/state", HTTP_GET,  apiState);
  w.on("/api/set",   HTTP_POST, apiSet);
  w.on("/api/do",    HTTP_POST, apiDo);
  w.on("/api/clock", HTTP_POST, apiClock);
  w.on("/api/plugs", HTTP_GET,  apiPlugFind);
  w.on("/api/plug",  HTTP_POST, apiPlug);
  w.on("/api/co2",   HTTP_POST, apiCo2);
#if defined(OAT_CT_BLE)
  w.on("/api/ble",   HTTP_POST, apiBle);
#endif
}

// ---------------------------------------------------------------------------
// 14. Driver hooks
// ---------------------------------------------------------------------------
static void timerBegin() {
  planDefaults();
  Plan saved;
  size_t pn = oatcore::blobLoad("plan", &saved, sizeof(saved));
  if (!pn) g_planLoad = "no saved tower settings: defaults";
  else if (pn != sizeof(saved)) g_planLoad = "saved tower settings the wrong size (" + String(pn) + " bytes): defaults";
  else if (saved.magic != PLAN_MAGIC) g_planLoad = "saved tower settings from another version: defaults";
  else if (!planValid(saved)) g_planLoad = "saved tower settings out of range: defaults";
  else { plan = saved; g_planLoad = "tower settings loaded"; }
  Serial.println("[timer] " + g_planLoad + "; " + nvsText());
  for (int k = 0; k < N_ROLES; k++) { g_ps[k] = { PLUG_MAGIC, {0}, 0, (uint8_t)(isLight(k) ? oatctl::LIGHT_KEEP : 1) }; plugReset(k); }
  PlugSet ps[N_ROLES];
  if (oatcore::blobLoad("plugs", ps, sizeof(ps)) == sizeof(ps) && ps[0].magic == PLUG_MAGIC) memcpy(g_ps, ps, sizeof(ps));
  char buf[64];
  size_t n = oatcore::blobLoad("tz", buf, sizeof(buf) - 1);
  if (n) { buf[n] = 0; g_tz = buf; }
#if defined(OAT_CT_BLE)
  // Four addresses are 71 characters + the end: the 64-byte buffer here before 3.0.5 was too
  // small, the load returned nothing, and four chosen sensors were forgotten at every restart.
  char mb[96];
  n = oatcore::blobLoad("blemacs", mb, sizeof(mb) - 1);
  if (n) { mb[n] = 0; String why; String m = normMacs(mb, why); if (!why.length()) g_bleMacs = m; else Serial.println("[timer] saved Bluetooth list not used: " + why); }
#endif
  // Hold the pumps in their power-up state from the first moment the pins are ours.
  for (int i = 0; i < 2; i++) { cy[i] = Cyc(); cy[i].pumpOn = active(i) && plan.power == PWR_RUN; }
  String dev = oatcore::deviceId();
  g_lightSlot = oatcore::slotFor(dev.c_str(), dev.c_str());
  for (int i = 0; i < 2; i++) { String id = dev + ":tower" + String(i + 1); g_towerSlot[i] = oatcore::slotFor(id.c_str(), dev.c_str()); }
  // Labels for the timer's OWN parts (oatcore::slotName: a fact the device states about
  // itself). Without them an endpoint can only show "oat-xxxx:tower1" (3.0.1 bench).
  // The stream ids stay the hardware ids; a named board adds its name so two timers differ.
  {
    String sfx = oatcore::gatewayId() != oatcore::deviceId() ? ", " + oatcore::gatewayId() : String();
    oatcore::slotName(g_lightSlot, ("Timer light sensor" + sfx).c_str());
    for (int i = 0; i < 2; i++) oatcore::slotName(g_towerSlot[i], ("Tower " + String(i + 1) + sfx).c_str());
  }
  hwApply();
  readLight(millis());
  logEv(EV_BOOT);
  unsigned long now = millis();
  for (int i = 0; i < 2; i++) { cy[i].night = computeNight(i); cy[i].nightKnown = true; startStep(i, plan.power == PWR_RUN ? PH_RUN : PH_REST, cy[i].night, now); }
  g_lightChangedAt = now;
#if defined(OAT_CT_BLE)
  bleBegin();
#endif
}

// A stuck loop must not hold the pumps: the loop task joins the watchdog, and a board
// that stops looping for 30 s restarts (2.0's reasoning: a phone walking out of range
// can hold the web server about 10 s).
static void armWatchdog() {
  esp_task_wdt_config_t c = {};
  c.timeout_ms = 30000; c.idle_core_mask = 0; c.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&c) != ESP_OK) esp_task_wdt_init(&c);
  enableLoopWDT();
}
static void timerRescan() {
  hwApply();
  readLight(millis());
}
static void memWatch(unsigned long now) {
  static unsigned long last = 0;
  if (now - last < 250) return;
  last = now;
  uint32_t m = ESP.getMinFreeHeap();
  if (m >= g_lowSeen) return;
  uint32_t lowWas = g_lowSeen;
  g_lowSeen = m; g_lowAt = now; g_lowFree = ESP.getFreeHeap(); g_lowBig = ESP.getMaxAllocHeap();
  String w;
  if (lowWas == UINT32_MAX) w = "starting up";
  for (int a = 0; a < N_ACT; a++)
    if (g_actAt[a] && now - g_actAt[a] < 30000UL) { if (w.length()) w += ", "; w += String(ACT_NAME[a]) + " " + String((now - g_actAt[a]) / 1000) + " s before"; }
  oatcore::NodeStatus st = oatcore::status();
  if (st.lastPushMs && now - st.lastPushMs < 30000UL) { if (w.length()) w += ", "; w += "a push " + String((now - st.lastPushMs) / 1000) + " s before"; }
#if defined(OAT_CT_BLE)
  if (g_findUntil) { if (w.length()) w += ", "; w += "Bluetooth find running"; }
#endif
  if (!w.length()) w = "nothing the timer records";
  g_lowWhat = w;
  Serial.printf("[timer] memory: new low point %lu bytes (free now %lu, largest block %lu), %s\n",
                (unsigned long)m, (unsigned long)g_lowFree, (unsigned long)g_lowBig, w.c_str());
  g_lowSeen = ESP.getMinFreeHeap();          // count this note's own few bytes, or it would trigger itself
}
static String memText() {
  if (g_lowSeen == UINT32_MAX) return "not measured yet";
  return "free " + String(ESP.getFreeHeap() / 1024) + " KB, largest block " + String(ESP.getMaxAllocHeap() / 1024) + " KB; lowest " +
         String(g_lowSeen) + " bytes, " + String((millis() - g_lowAt) / 60000UL) + " min ago, after " + g_lowWhat;
}
static void timerCollect() {
  static bool armed = false;
  if (!armed) { armed = true; armWatchdog(); if (g_tz.length()) oatcore::setTimeZone(g_tz); }
  unsigned long now = millis();
  readLight(now);
  dayNightPoll(now);
  for (int i = 0; i < 2; i++) tick(i, now);
  dsCollect(now);
  scdPoll(now);
  floatsPoll(now);
  proofPoll(now);
  memWatch(now);
#if defined(OAT_CT_BLE)
  blePoll(now);
#endif
  if (g_pairSsid.length() && due(now, g_pairAt)) { runPairing(); return; }
  if (g_pairWaitRole >= 0 && now - g_pairWaitFrom > 120000UL) {
    g_pairMsg = String(ROLE_NAME[g_pairWaitRole]) + " plug has not joined this timer's network after 2 minutes. Check it has power, then Find plugs: if it shows as a new plug, pair it again.";
    g_pairWaitRole = -1; g_pairDoneAt = now; if (!g_pairDoneAt) g_pairDoneAt = 1;
  }
  plugsService(now);
  if (g_saveAt && due(now, g_saveAt)) {
    g_saveAt = 0;
    bool ok = oatcore::blobSave("plan", &plan, sizeof(plan));
    Plan back; size_t bn = oatcore::blobLoad("plan", &back, sizeof(back));
    bool same = ok && bn == sizeof(back) && !memcmp(&back, &plan, sizeof(plan));
    g_planSave = same ? "saved and read back at " + String(now / 1000) + " s" : String("SAVE FAILED at ") + String(now / 1000) + " s (" + (ok ? "read back differs" : "write refused") + "); " + nvsText();
    Serial.println("[timer] tower settings " + g_planSave);
    if (!same) logEv(EV_CHANGED, 0);
  }
}

static String patText(const Pattern& p) {
  if (p.mode == PAT_ALWAYS) return "always on";
  if (p.mode == PAT_OFF) return "off";
  return "water " + hms(p.runS) + " every " + hms(p.restS);
}
static String waterText(int i) { return g_floatPin[i] < 0 ? String("no float") : g_water[i] < 0 ? String("checked when the pump rests") : g_water[i] ? String("LOW: check and refill") : String("ok"); }
static String sensorsText(const char* sep) {
  String s;
  for (int i = 0; i < g_nDs; i++) s += String("water probe ") + oatcore::slotId(g_ds[i].slot) + " " + (g_ds[i].ok ? String(g_ds[i].t, 1) + " C" : String("no reading")) + sep;
  for (int i = 0; i < 2; i++) if (g_sht[i].present) s += String("air ") + oatcore::slotId(g_sht[i].slot) + " " + (g_sht[i].ok ? String(g_sht[i].t, 1) + " C " + String(g_sht[i].h, 0) + " %RH" : String("no reading")) + sep;
  if (g_scd.present) s += "CO2 " + (g_scd.ok ? String(g_scd.co2) + " ppm" : String("warming up")) + " (inside the sensor: " + String(g_scd.t, 1) + " C, not the room) self-cal " + getAsc() + sep;
#if defined(OAT_CT_BLE)
  for (int k = 0; k < 4; k++) if (g_bleDev[k].used) s += String("bluetooth ") + g_bleDev[k].mac + " " + g_bleDev[k].name + " " + (g_bleDev[k].at ? String(g_bleDev[k].t, 1) + " C " + String(g_bleDev[k].h, 0) + " %RH, heard " + String((millis() - g_bleDev[k].at) / 1000) + " s ago" : String("not heard yet")) + sep;
#endif
  return s;
}
static String timerStatusHtml() {
  String h = "<div class='muted'><b>Memory</b>: " + memText() + "</div><div class='muted'><b>Tower settings</b>: at start " + g_planLoad + "; last save " + g_planSave + "; " + nvsText() + "</div>";
  for (int i = 0; i < 2; i++) {
    if (!active(i)) continue;
    describe(i, millis());
    h += "<div class='muted'><b>Tower " + String(i + 1) + "</b>: " + g_why[i] + " &middot; Day: " + patText(plan.t[i].day) + " &middot; Night: " + patText(plan.t[i].night) +
         (plan.t[i].sched ? " &middot; lights " + hhmm(plan.t[i].onMin) + " to " + hhmm(plan.t[i].offMin) : String("")) + " &middot; water " + waterText(i) + "</div>";
  }
  h += "<div class='muted'>Clock: " + clockText() + "</div>";
  for (int k = 0; k < N_ROLES; k++) if (g_ps[k].have) h += "<div class='muted'>" + String(ROLE_NAME[k]) + " plug " + oatctl::macStr(g_ps[k].mac) + " &middot; " + String(g_pr[k].up ? "answering" : "not answering") + "</div>";
  String s = sensorsText("<br>");
  if (s.length()) h += "<div class='muted'>" + s + "</div>";
  if (g_hwNote.length()) h += "<div class='bad'>" + g_hwNote + "</div>";
  return h;
}
static String timerStatusText() {
  String s;
  for (int i = 0; i < 2; i++) {
    if (!active(i)) { if (i) s += "tower 2: not in use\n"; continue; }
    describe(i, millis());
    s += "tower " + String(i + 1) + ": " + g_why[i] + "\n  day: " + patText(plan.t[i].day) + "  night: " + patText(plan.t[i].night) +
         (plan.t[i].sched ? "  lights " + hhmm(plan.t[i].onMin) + "-" + hhmm(plan.t[i].offMin) : String("  lights: no schedule")) + "  water: " + waterText(i) + "\n";
  }
  s += "clock: " + clockText() + (g_tz.length() ? "  tz " + g_tz : String("  (open the timer page on a phone to set the zone, or `tz <POSIX TZ>`)")) + "\n";
  s += "light: " + (g_ldrPin < 0 ? String("off") : "GPIO " + String(g_ldrPin) + " " + String((int)g_light) + "% " + (g_dark ? "dark" : "light")) + (g_proofBad ? "  LIGHTS SHOULD BE ON, SENSOR SEES DARK" : "") + "\n";
  for (int k = 0; k < N_ROLES; k++) if (g_ps[k].have)
    s += "plug " + String(k + 1) + " " + ROLE_NAME[k] + ": " + oatctl::macStr(g_ps[k].mac) + (g_pr[k].ip ? " at " + IPAddress(g_pr[k].ip).toString() : String(" not on the network")) +
         (g_pr[k].up ? " answering" : " not answering") + (g_pr[k].setDone ? "" : " (settings not sent yet)") + "\n";
  s += sensorsText("\n");
  if (g_hwNote.length()) s += "note: " + g_hwNote + "\n";
  return s;
}

// Console. Tower actions take an optional tower number: `run`, `run 2`, `pause 30 2`.
static int towerArg(const String& r, int pos) {
  String s = r; s.trim();
  for (int k = 0; k < pos; k++) { int sp = s.indexOf(' '); if (sp < 0) return 0; s = s.substring(sp + 1); s.trim(); }
  int v = s.toInt(); return v == 2 ? 1 : 0;
}
static void cmdRun(const String& r)    { Serial.println("[timer] " + doAction("run", towerArg(r, 0), 0)); }
static void cmdStop(const String& r)   { Serial.println("[timer] " + doAction("stop", towerArg(r, 0), 0)); }
static void cmdCheck(const String& r)  { Serial.println("[timer] " + doAction("check", towerArg(r, 0), 0)); }
static void cmdPause(const String& r)  { Serial.println("[timer] " + doAction("pause", towerArg(r, 1), (uint32_t)r.toInt())); }
static void cmdResume(const String& r) { Serial.println("[timer] " + doAction("resume", towerArg(r, 0), 0)); }
static void cmdTz(const String& rIn) {
  String r = rIn; r.trim();
  if (!r.length()) { Serial.println("[timer] tz " + (g_tz.length() ? g_tz : String("(none)")) + ", clock " + clockText()); return; }
  g_tz = r == "-" ? String("") : r; oatcore::blobSave("tz", g_tz.c_str(), g_tz.length() + 1); oatcore::setTimeZone(g_tz);
  Serial.println("[timer] time zone " + (g_tz.length() ? g_tz : String("cleared")) + ", local time " + clockText());
}
static void cmdCo2(const String& rIn) {
  String r = rIn; r.trim(); r.toLowerCase();
  if (r.startsWith("cal")) { String a = r.substring(3); a.trim(); Serial.println("[timer] " + scdCalibrate(a.length() ? (uint16_t)a.toInt() : 420)); return; }
  if (!g_scd.present) { Serial.println("[timer] no CO2 sensor found on the I2C pins"); return; }
  Serial.printf("[timer] CO2 %s, inside the sensor %.1f C %.0f %%RH (warmed by its own electronics: not the room), self-calibration %s. co2 cal [ppm] in fresh air\n",
                g_scd.ok ? (String(g_scd.co2) + " ppm").c_str() : "warming up", g_scd.t, g_scd.h, getAsc().c_str());
}
static void cmdPlug(const String& rIn) {
  String r = rIn; r.trim();
  String lc = r; lc.toLowerCase();
  if (lc.startsWith("forget")) {
    int role = lc.substring(6).toInt() - 1;
    if (role < 0 || role >= N_ROLES) { Serial.println("[timer] plug forget <1-4>"); return; }
    if (g_ps[role].have) logEv(EV_PLUG_FORGOT, towerOf(role), role);
    g_ps[role].have = 0; plugsSave(); plugReset(role); Serial.printf("[timer] %s forgotten\n", ROLE_NAME[role]); return;
  }
  if (lc == "find") {
    Serial.println("[timer] looking for plugs (a few seconds)...");
    plugScan();
    if (!g_nFound) Serial.println("[timer] no open networks: a Tasmota plug waiting to be paired shows an open tasmota-... network (press its button 6 times quickly)");
    for (int i = 0; i < g_nFound; i++) Serial.printf("[timer]  %d  %s %s (%d dBm)\n", i + 1, g_found[i].tas ? "new plug    " : "open network", g_found[i].ssid, g_found[i].rssi);
    uint8_t macs[8][6]; uint32_t ips[8];
    int k = plugNear(macs, ips, 8);
    for (int i = 0; i < k; i++) {
      String role;
      for (int q = 0; q < N_ROLES; q++) if (g_ps[q].have && !memcmp(g_ps[q].mac, macs[i], 6)) role = String(" (") + ROLE_NAME[q] + ")";
      Serial.println("[timer]  on this network: " + oatctl::macStr(macs[i]) + " at " + IPAddress(ips[i]).toString() + role);
    }
    if (g_nFound) Serial.println("[timer] pair one with: plug pair <number or name> <as: 1 tower 1 pump, 2 tower 1 lights, 3 tower 2 pump, 4 tower 2 lights>");
    return;
  }
  if (lc.startsWith("pair")) {
    String a = r.substring(4); a.trim();
    int sp = a.lastIndexOf(' ');
    if (!a.length() || sp < 0) { Serial.println("[timer] plug pair <number from plug find, or the network name> <1-4: tower 1 pump, tower 1 lights, tower 2 pump, tower 2 lights>"); return; }
    int role = a.substring(sp + 1).toInt() - 1; a = a.substring(0, sp); a.trim();
    int num = a.toInt();
    if (num >= 1 && String(num) == a) {
      if (num > g_nFound) { Serial.println("[timer] no number " + a + ": run plug find first"); return; }
      a = g_found[num - 1].ssid;
    }
    Serial.println("[timer] " + pairStart(a, role));
    return;
  }
  if (lc.startsWith("fail")) {   // plug fail <1-4> <run|stop|keep|on|off>
    String a = lc.substring(4); a.trim();
    int role = a.toInt() - 1; String v = a.substring(a.indexOf(' ') + 1); v.trim();
    if (role < 0 || role >= N_ROLES || a.indexOf(' ') < 0) { Serial.println("[timer] plug fail <1-4> <run|stop> for a pump, <keep|on|off> for lights"); return; }
    if (isLight(role)) g_ps[role].fail = v == "on" ? oatctl::LIGHT_ON : v == "off" ? oatctl::LIGHT_OFF : oatctl::LIGHT_KEEP;
    else g_ps[role].fail = v == "stop" ? 0 : 1;
    plugsSave(); Serial.printf("[timer] %s: if the timer goes quiet, %s\n", ROLE_NAME[role], v.c_str()); return;
  }
  if (r.length()) { Serial.println("[timer] plug | plug find | plug pair <n|name> <1-4> | plug fail <1-4> <how> | plug forget <1-4>"); return; }
  bool any = false;
  for (int k = 0; k < N_ROLES; k++) if (g_ps[k].have) {
    any = true;
    Serial.printf("[timer] %d %s: %s %s%s%s\n", k + 1, ROLE_NAME[k], oatctl::macStr(g_ps[k].mac).c_str(), g_pr[k].up ? "answering" : "not answering",
                  g_plugNote[k].length() ? ": " : "", g_plugNote[k].c_str());
  }
  if (!any) Serial.println("[timer] no plugs paired: plug find, then plug pair <n> <1-4>");
}
#if defined(OAT_CT_BLE)
static void cmdBle(const String& rIn) {
  String r = rIn; r.trim(); String lc = r; lc.toLowerCase();
  if (lc == "find") { Serial.println("[timer] " + bleFind() + " Then `ble` lists them; `ble use <MAC,MAC>` keeps up to four."); return; }
  if (lc.startsWith("use")) {
    String why, m = normMacs(r.substring(3), why);
    if (why.length()) { Serial.println("[timer] " + why); return; }
    g_bleMacs = m; oatcore::blobSave("blemacs", g_bleMacs.c_str(), g_bleMacs.length() + 1); bleChosen();
    Serial.println("[timer] listening to " + (m.length() ? m : String("no Bluetooth sensors"))); return;
  }
  oatble::Stats st = oatble::stats();
  Serial.printf("[timer] Bluetooth %s: %lu adverts decoded, %lu strangers dropped before decoding, %lu dropped (queue full); free heap %lu KB (lowest %lu KB), decode stack headroom %lu\n",
                g_bleOn ? "on" : "off", (unsigned long)st.decoded, (unsigned long)st.skipped, (unsigned long)st.dropped,
                (unsigned long)(ESP.getFreeHeap() / 1024), (unsigned long)(ESP.getMinFreeHeap() / 1024), (unsigned long)oatble::stackHeadroom());
  for (int i = 0; i < 8; i++) if (g_heard[i].used)
    Serial.printf("[timer]  heard %s %s %s %s %.1f C %.0f %%RH %d dBm\n", g_heard[i].mac, g_heard[i].brand, g_heard[i].model, g_heard[i].name, g_heard[i].t, g_heard[i].h, g_heard[i].rssi);
  Serial.println("[timer] chosen: " + (g_bleMacs.length() ? g_bleMacs : String("none")));
}
#endif
static void cmdMem(const String&) {
  Serial.printf("[timer] free heap %lu KB, lowest since boot %lu KB, largest block %lu KB\n", (unsigned long)(ESP.getFreeHeap() / 1024),
                (unsigned long)(ESP.getMinFreeHeap() / 1024), (unsigned long)(ESP.getMaxAllocHeap() / 1024));
  Serial.println("[timer] " + memText());
  Serial.println("[timer] tower settings: at start " + g_planLoad + "; last save " + g_planSave + "; " + nvsText());
}

static const oatcore::Command COMMANDS[] = {
  { "run",    "water now: run [2] (tower 2)",                       cmdRun },
  { "stop",   "end this watering and rest: stop [2]",               cmdStop },
  { "check",  "pump test: 5 s of pump, to check the wiring: check [2]", cmdCheck },
  { "pause",  "pause <minutes> [2]: pump off, resumes by itself",   cmdPause },
  { "resume", "end a pause now: resume [2]",                        cmdResume },
  { "plug",   "smart plugs: plug | plug find | plug pair <n|name> <1-4> | plug fail <1-4> <how> | plug forget <1-4>", cmdPlug },
  { "tz",     "the time zone: tz | tz <POSIX TZ, e.g. CST6CDT,M3.2.0,M11.1.0> | tz -",  cmdTz },
  { "co2",    "the CO2 sensor: co2 | co2 cal [ppm] (in fresh air, 420 if left out)", cmdCo2 },
  { "mem",    "free memory now and the lowest since boot",          cmdMem },
#if defined(OAT_CT_BLE)
  { "ble",    "Bluetooth sensors: ble | ble find | ble use <MAC,MAC,...> (up to 4)", cmdBle },
#endif
};

static const oatcore::Driver DRIVER = {
  TIER, "The timer", FW_VERSION, FW_SEMVER, NVS_NS,
  timerBegin,
  timerSample,                       // on the sample timer: read the sensors, fold the towers
  timerCollect,                      // every loop: the light, the cycles, the plugs
  nullptr,
  timerRescan,                       // a hardware field changed: re-open the pins and buses
  timerStatusHtml, timerStatusText,
  nullptr, nullptr,
  FIELDS,   (int)(sizeof(FIELDS)   / sizeof(FIELDS[0])),
  COMMANDS, (int)(sizeof(COMMANDS) / sizeof(COMMANDS[0])),
  false,                             // not standalone: it joins the farm's Wi-Fi and pushes
  "OAT-Timer3",
  timerRoutes,
  timerRekey,                        // our password is changing: tell the plugs first
  true,                              // ownNetwork: its own network stays up, the plugs live on it
};

void setup() { oatcore::begin(DRIVER); }
void loop()  { oatcore::loop(); }
