// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
/* =============================================================================
   oat_ble_scan — hear the Bluetooth sensors a grower already owns, decode them,
   and hand each value to the sketch. ONE copy of the BLE Listener's radio and
   decode, so every OAT sketch that listens to Bluetooth hears the same devices,
   names them the same way and drops the same strangers.
   -----------------------------------------------------------------------------
   WHAT IT DOES (lifted from the BLE Listener 2.1.0, behaviour unchanged)
     A passive NimBLE scan. The scan callback runs in the NimBLE host task and only
     copies the advert into a plain struct and queues it. A worker task decodes it
     with Theengs, applies the "real sensors only" gate, maps each decoder key to a
     canonical oat-ods measurement through the shared dictionary, and calls the
     sketch once per value:
       mapped key            -> its measurement, unit and fold kind
       unmapped numeric key  -> the raw key, unitless, continuous (forwarded, and
                                listed by unmapped() so it can be promoted later)
       every advert          -> "rssi" in dBm, gauge: the sensor's own signal here
       allow-listed device with no measurement -> "presence" = 1, state
     The stream id is the MAC in UPPER CASE with colons, exactly as the BLE
     Listener has always filed it, so a sensor heard by both keeps one history.

   THE 'REAL SENSORS ONLY' GATE
     With no allow-list, a device is reported only if it emits a KNOWN physical
     measurement (continuous, gauge or cumulative) other than its own battery
     (battery %, voltage): a beacon that reports only its battery is not a sensor. Phones, earbuds, trackers and
     state-only beacons never reach the sketch. A MAC allow-list is the opt-in: a
     listed device is reported in full and nothing else is.

   THREADING
     onValue runs in the worker task, not in loop(). A sketch that keeps tables in
     loop() should copy the value onto its own queue (the LoRa Field Node does)
     rather than take a lock across its whole table.

   LICENSE NOTE
     This header is Apache-2.0. Theengs Decoder, which it calls, is GPL-family, so a
     DISTRIBUTED image that links it carries those obligations. Sketches include this
     header only in their BLE builds.
   ============================================================================= */
#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <ArduinoJson.h>
#include <decoder.h>
#include <oat_measurands.h>

namespace oatble {

static const uint8_t RAW_MAX = 31;

// One decoded value, as the sketch receives it.
struct Value {
  const char* mac;          // "AA:BB:CC:DD:EE:FF"
  const char* name;         // what the device broadcasts about itself ("GVH5075_147D"), may be ""
  const char* brand;        // Theengs brand ("Govee"), may be ""
  const char* model;        // Theengs model ("Thermo-Hygrometer"), may be ""
  const char* modelId;      // Theengs model id ("H5072/75"), may be ""
  const char* measurement;  // canonical oat-ods name, or the raw decoder key when unmapped
  const char* unit;         // SenML unit, "" when unitless or unmapped
  uint8_t     kind;         // oat::KIND_*
  double      value;
  int         rssi;
  bool        mapped;       // false = a raw decoder key the dictionary does not know yet
};
typedef void (*OnValue)(const Value& v);

struct Stats { uint32_t seen, decoded, matched, dropped, skipped; };   // skipped = not on the allow-list (never decoded)

struct Options {
  uint32_t scanMs     = 5000;   // each scan window; onScanEnd restarts it, so coverage is continuous
  uint32_t queueLen   = 64;     // raw adverts buffered between worker wakeups
  uint32_t stackBytes = 8192;   // Theengs + ArduinoJson are stack-hungry
  // Radio duty (1.1.0). 0 = NimBLE's default (listening all the time). A sketch that
  // shares the radio with its own Wi-Fi network (a timer driving plugs) listens in
  // slices: windowMs of every intervalMs. Sensors that broadcast every second or two
  // are still heard several times a minute.
  uint16_t intervalMs = 0;
  uint16_t windowMs   = 0;
};

namespace detail {
  struct RawAdv {
    char    mac[18];
    char    name[28];
    uint8_t mfg[RAW_MAX]; uint8_t mfgLen;
    uint8_t svc[RAW_MAX]; uint8_t svcLen;
    char    svcUuid[40];
    int     rssi;
  };
  inline QueueHandle_t& queue()   { static QueueHandle_t q = nullptr; return q; }
  inline TaskHandle_t&  task()    { static TaskHandle_t t = nullptr;  return t; }
  inline OnValue&       sink()    { static OnValue cb = nullptr;      return cb; }
  inline Stats&         stats()   { static Stats s = {0, 0, 0, 0, 0}; return s; }
  inline bool&          running() { static bool on = false;           return on; }
  inline Options&       opts()    { static Options o;                 return o; }
  // The allow-list is written from loop() (a console or web setting) and read by the
  // worker, so it lives in a fixed buffer behind a spinlock: no String crosses tasks.
  inline char*          allow()   { static char a[400] = {0};         return a; }
  inline portMUX_TYPE&  allowMux(){ static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED; return m; }
  inline char*          unmapped(){ static char u[160] = {0};         return u; }

  inline bool allowListSet() {
    portENTER_CRITICAL(&allowMux()); bool set = allow()[0] != 0; portEXIT_CRITICAL(&allowMux());
    return set;
  }
  // Exact MAC match against a comma/space separated list, case ignored. (The BLE
  // Listener matched a substring; a list entry cut short could admit a neighbour.)
  inline bool allowed(const char* macUp) {
    char copy[400];
    portENTER_CRITICAL(&allowMux()); memcpy(copy, allow(), sizeof(copy)); portEXIT_CRITICAL(&allowMux());
    if (!copy[0]) return true;
    for (char* t = strtok(copy, ", ;\t"); t; t = strtok(nullptr, ", ;\t")) if (!strcasecmp(t, macUp)) return true;
    return false;
  }
  inline void noteUnmapped(const char* key) {   // single writer: the worker
    char* u = unmapped();
    if (!key || !key[0] || strstr(u, key)) return;
    size_t len = strlen(u);
    if (len + strlen(key) + 2 >= 160) return;
    if (len) strcat(u, ",");
    strcat(u, key);
  }
  inline String hex(const uint8_t* d, size_t n) {
    static const char* H = "0123456789abcdef";
    String s; s.reserve(n * 2);
    for (size_t i = 0; i < n; i++) { s += H[d[i] >> 4]; s += H[d[i] & 0x0F]; }
    return s;
  }
  inline void emit(const char* mac, const char* name, const char* brand, const char* model, const char* modelId,
                   const char* meas, const char* unit, uint8_t kind, double v, int rssi, bool mapped) {
    OnValue cb = sink(); if (!cb) return;
    Value x = { mac, name, brand, model, modelId, meas, unit, kind, v, rssi, mapped };
    cb(x);
  }

  inline void worker(void*) {
    static RawAdv raw;
    static TheengsDecoder decoder;
    static JsonDocument in;
    for (;;) {
      if (xQueueReceive(queue(), &raw, portMAX_DELAY) != pdTRUE) continue;
      vTaskDelay(1);                                   // yield per advert: loop() never starves on a busy airwave
      in.clear();
      String macUp = String(raw.mac); macUp.toUpperCase();
      in["id"] = macUp;
      if (raw.name[0]) in["name"] = raw.name;
      bool haveData = false;
      if (raw.mfgLen) { in["manufacturerdata"] = hex(raw.mfg, raw.mfgLen); haveData = true; }
      if (raw.svcLen) { in["servicedata"] = hex(raw.svc, raw.svcLen); if (raw.svcUuid[0]) in["servicedatauuid"] = raw.svcUuid; haveData = true; }
      if (!haveData) continue;
      stats().decoded++;
      JsonObject obj = in.as<JsonObject>();
      decoder.decodeBLEJson(obj);
      if (in["model"].isNull() && in["brand"].isNull()) continue;   // not a device Theengs knows
      stats().matched++;

      bool listed = allowListSet();
      if (listed) {
        if (!allowed(macUp.c_str())) continue;         // allow-list = hard filter
      } else {
        bool physical = false;                         // the "real sensors only" gate
        for (JsonPair kv : obj) {
          const char* k = kv.key().c_str();
          if (oat::isMetaKey(k)) continue;
          JsonVariant vv = kv.value();
          if (vv.isNull() || vv.is<const char*>() || vv.is<JsonObject>() || vv.is<JsonArray>()) continue;
          oat::Measurand m;
          if (oat::lookupMeasurand(k, m)) {
            // A battery reading is not a measurement of the place: a generic iBeacon
            // reports "volt" and nothing else (bench 2026-12-07, a shop tag at -91 dBm).
            if (!strcmp(m.measurement, "battery") || !strcmp(m.measurement, "voltage")) continue;
            if (m.kind == oat::KIND_CONTINUOUS || m.kind == oat::KIND_GAUGE || m.kind == oat::KIND_CUMULATIVE) { physical = true; break; }
          } else noteUnmapped(k);                      // surfaced for promotion; does not qualify a device
        }
        if (!physical) continue;
      }

      const char* nm  = in["name"].isNull()     ? "" : in["name"].as<const char*>();
      const char* br  = in["brand"].isNull()    ? "" : in["brand"].as<const char*>();
      const char* mo  = in["model"].isNull()    ? "" : in["model"].as<const char*>();
      const char* mid = in["model_id"].isNull() ? "" : in["model_id"].as<const char*>();
      uint8_t folded = 0;
      for (JsonPair kv : obj) {
        const char* key = kv.key().c_str();
        if (oat::isMetaKey(key)) continue;
        JsonVariant v = kv.value();
        if (v.isNull() || v.is<const char*>() || v.is<JsonObject>() || v.is<JsonArray>()) continue;   // numeric only
        double val = v.is<bool>() ? (v.as<bool>() ? 1.0 : 0.0) : v.as<double>();
        oat::Measurand md;
        if (oat::lookupMeasurand(key, md)) {
          emit(macUp.c_str(), nm, br, mo, mid, md.measurement, md.unit, md.kind, oat::applyXform(md.xform, val), raw.rssi, true);
          folded++;
        } else if (oat::OAT_FORWARD_UNKNOWN) {
          emit(macUp.c_str(), nm, br, mo, mid, key, "", oat::KIND_CONTINUOUS, val, raw.rssi, false);
          noteUnmapped(key);
          folded++;
        }
      }
      emit(macUp.c_str(), nm, br, mo, mid, "rssi", "dBm", oat::KIND_GAUGE, (double)raw.rssi, raw.rssi, true);
      if (folded == 0) emit(macUp.c_str(), nm, br, mo, mid, "presence", "", oat::KIND_STATE, 1.0, raw.rssi, true);
    }
  }

  class ScanCallbacks : public NimBLEScanCallbacks {   // NimBLE 2.x
    void onResult(const NimBLEAdvertisedDevice* dev) override {
      // NimBLE host task: copy, queue, return. Heavy work here drops adverts.
      RawAdv raw; memset(&raw, 0, sizeof(raw));
      strncpy(raw.mac, dev->getAddress().toString().c_str(), sizeof(raw.mac) - 1);
      // With an allow-list set, a stranger is dropped HERE, before it is queued or
      // decoded: in a busy room the decode is most of the work, and the list is the
      // whole answer (the worker checks again; the result is unchanged).
      if (allowListSet() && !allowed(raw.mac)) { stats().skipped++; return; }
      if (dev->haveName()) strncpy(raw.name, dev->getName().c_str(), sizeof(raw.name) - 1);
      std::string md = dev->getManufacturerData();
      if (md.size()) { raw.mfgLen = md.size() > RAW_MAX ? RAW_MAX : md.size(); memcpy(raw.mfg, md.data(), raw.mfgLen); }
      if (dev->getServiceDataCount() > 0) {
        std::string sd = dev->getServiceData(0);
        if (sd.size()) { raw.svcLen = sd.size() > RAW_MAX ? RAW_MAX : sd.size(); memcpy(raw.svc, sd.data(), raw.svcLen);
                         strncpy(raw.svcUuid, dev->getServiceDataUUID(0).toString().c_str(), sizeof(raw.svcUuid) - 1); }
      }
      if (!raw.mfgLen && !raw.svcLen) return;
      raw.rssi = dev->getRSSI();
      stats().seen++;
      if (xQueueSend(queue(), &raw, 0) != pdTRUE) stats().dropped++;   // never block the host task
    }
    void onScanEnd(const NimBLEScanResults&, int) override {
      NimBLEDevice::getScan()->start(opts().scanMs, false, true);       // continuous coverage
    }
  };
  inline ScanCallbacks& callbacks() { static ScanCallbacks cb; return cb; }
}  // namespace detail

// Start once. NimBLE init/deinit mid-run is fragile, so turning BLE off is a reboot.
inline bool begin(OnValue onValue, const Options& o = Options()) {
  if (detail::running()) return true;
  detail::opts() = o;
  detail::sink() = onValue;
  detail::queue() = xQueueCreate(o.queueLen, sizeof(detail::RawAdv));
  if (!detail::queue()) return false;
#if CONFIG_FREERTOS_UNICORE
  xTaskCreate(detail::worker, "oat_ble", o.stackBytes, nullptr, 1, &detail::task());
#else
  xTaskCreatePinnedToCore(detail::worker, "oat_ble", o.stackBytes, nullptr, 1, &detail::task(), 1);
#endif
  if (!detail::task()) return false;
  NimBLEDevice::init("");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&detail::callbacks());
  scan->setActiveScan(false);                          // PASSIVE: the sensors broadcast
  scan->setMaxResults(0);
  if (o.intervalMs && o.windowMs && o.windowMs <= o.intervalMs) { scan->setInterval(o.intervalMs); scan->setWindow(o.windowMs); }
  scan->start(o.scanMs, false, true);
  detail::running() = true;
  return true;
}

inline void setAllowList(const char* csv) {
  portENTER_CRITICAL(&detail::allowMux());
  strncpy(detail::allow(), csv ? csv : "", 399); detail::allow()[399] = 0;
  portEXIT_CRITICAL(&detail::allowMux());
}
inline bool        running()       { return detail::running(); }
inline Stats       stats()         { return detail::stats(); }
inline const char* unmapped()      { return detail::unmapped(); }
inline uint32_t    stackHeadroom() { return detail::task() ? uxTaskGetStackHighWaterMark(detail::task()) : 0; }
inline uint32_t    stackBytes()    { return detail::opts().stackBytes; }

}  // namespace oatble
