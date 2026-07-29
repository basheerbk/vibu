#pragma once

#include <WiFi.h>
#include <time.h>
#include "vibu_platform.h"

// Optional local overrides — create wifi_config.h next to this file:
//   #pragma once
//   #define WIFI_SSID "YourNetwork"
//   #define WIFI_PASS "YourPassword"
#if __has_include("wifi_config.h")
#include "wifi_config.h"
#endif

#ifndef WIFI_SSID
#define WIFI_SSID "your-ssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "your-password"
#endif

// Default timezone: IST (UTC+5:30). Override before including this header.
#ifndef VIBU_GMT_OFFSET_SEC
#define VIBU_GMT_OFFSET_SEC (5 * 3600 + 30 * 60)
#endif
#ifndef VIBU_DAYLIGHT_OFFSET_SEC
#define VIBU_DAYLIGHT_OFFSET_SEC 0
#endif

#ifndef VIBU_NTP_SERVER_1
#define VIBU_NTP_SERVER_1 "pool.ntp.org"
#endif
#ifndef VIBU_NTP_SERVER_2
#define VIBU_NTP_SERVER_2 "time.google.com"
#endif

enum VibuTimeStatus : uint8_t {
  VIBU_TIME_OFF = 0,
  VIBU_TIME_WIFI_CONNECTING,
  VIBU_TIME_WIFI_CONNECTED,
  VIBU_TIME_SYNCED,
};

static VibuTimeStatus g_timeStatus = VIBU_TIME_OFF;
static uint32_t g_timeServiceMs = 0;
static uint32_t g_wifiBeginMs = 0;
static bool g_wifiStarted = false;

// Supervisory reconnect cadence. WiFi.setAutoReconnect(true) already retries
// fast internally; calling WiFi.reconnect() too often on top of that races
// the driver's own state machine and produces "sta is connecting, return
// error" spam. This is just a slow-poll fallback.
static const uint32_t VIBU_WIFI_RECONNECT_MS = 20000;
static const uint32_t VIBU_WIFI_SCAN_COOLDOWN_MS = 30000;
static uint32_t g_wifiFailCount = 0;
static uint32_t g_lastScanMs = 0;

// XIAO ESP32S3 (and every plain ESP32/S3) is 2.4GHz-only (802.11 b/g/n).
// Networks named e.g. "<name> 5G" are frequently the 5GHz band of a
// dual-band router — that band can never be joined by this hardware.
static bool vibuWifiSsidLooksLike5GOnly(const char* ssid) {
  String s(ssid);
  s.toUpperCase();
  return s.indexOf("5G") >= 0 && s.indexOf("2.4") < 0 && s.indexOf("24G") < 0;
}

static const char* vibuWifiDisconnectReasonName(uint8_t reason) {
  // Subset of wifi_err_reason_t (esp_wifi_types.h) — numeric to avoid
  // depending on a specific esp-idf header being reachable from Arduino.
  switch (reason) {
    case 2:   return "AUTH_EXPIRE";
    case 3:   return "AUTH_LEAVE";
    case 4:   return "ASSOC_EXPIRE";
    case 5:   return "ASSOC_TOOMANY (router full)";
    case 6:   return "NOT_AUTHED";
    case 7:   return "NOT_ASSOCED";
    case 8:   return "ASSOC_LEAVE";
    case 15:  return "4WAY_HANDSHAKE_TIMEOUT (wrong password?)";
    case 200: return "BEACON_TIMEOUT (out of range?)";
    case 201: return "NO_AP_FOUND (SSID not visible — wrong name, wrong band, or out of range)";
    case 202: return "AUTH_FAIL (wrong password?)";
    case 203: return "ASSOC_FAIL";
    case 204: return "HANDSHAKE_TIMEOUT";
    default:  return "unknown";
  }
}

static const char* vibuWifiEncName(wifi_auth_mode_t enc) {
  switch (enc) {
    case WIFI_AUTH_OPEN:            return "open";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/WPA3";
    default:                        return "enterprise/other";
  }
}

// Blocking (~1-4s) — only called while already disconnected, so it doesn't
// interrupt anything. Prints every 2.4GHz network this radio can actually
// see, so a band/typo/range problem is provable instead of guessed.
static void vibuWifiScanAndReport() {
  Serial.println(F("[wifi] scanning for visible 2.4GHz networks..."));
  int n = WiFi.scanNetworks(false, true);
  if (n <= 0) {
    Serial.println(F("[wifi] scan found 0 networks — check the ESP32 is in range of ANY 2.4GHz AP"));
    WiFi.scanDelete();
    return;
  }
  bool sawTargetSsid = false;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    bool isTarget = ssid.equals(WIFI_SSID);
    if (isTarget) sawTargetSsid = true;
    Serial.print(F("  "));
    Serial.print(isTarget ? F("-> ") : F("   "));
    Serial.print(ssid);
    Serial.print(F("  rssi="));
    Serial.print(WiFi.RSSI(i));
    Serial.print(F("dBm  ch="));
    Serial.print(WiFi.channel(i));
    Serial.print(F("  enc="));
    Serial.println(vibuWifiEncName(WiFi.encryptionType(i)));
  }
  WiFi.scanDelete();
  if (!sawTargetSsid) {
    Serial.print(F("[wifi] target SSID \""));
    Serial.print(WIFI_SSID);
    Serial.println(F("\" was NOT seen on 2.4GHz. If this is a 5GHz-only"
                      " network, this board cannot connect to it — look for"
                      " a 2.4GHz SSID above (often the same name without"
                      " \"5G\", or with \"2.4G\")."));
  }
}

static void vibuWifiOnEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    g_wifiFailCount++;
    Serial.print(F("[wifi] disconnected, reason="));
    Serial.print(info.wifi_sta_disconnected.reason);
    Serial.print(F(" ("));
    Serial.print(vibuWifiDisconnectReasonName(info.wifi_sta_disconnected.reason));
    Serial.println(F(")"));
  }
}

static const char* vibuWifiBootStatus() {
  if (WiFi.isConnected()) return "CONNECTED";
  if (g_timeStatus == VIBU_TIME_WIFI_CONNECTING) return "CONNECTING";
  return "OFFLINE";
}

static const char* vibuTimeStatusName(VibuTimeStatus s) {
  switch (s) {
    case VIBU_TIME_WIFI_CONNECTING: return "wifi_connecting";
    case VIBU_TIME_WIFI_CONNECTED:  return "wifi_connected";
    case VIBU_TIME_SYNCED:          return "synced";
    default:                        return "off";
  }
}

static void vibuTimeBegin() {
  if (g_wifiStarted) return;
  if (!vibuPlatformBegin()) {
    Serial.println(F("Vibu: WiFi skipped (NVS failed)"));
    return;
  }
  g_wifiStarted = true;

  if (vibuWifiSsidLooksLike5GOnly(WIFI_SSID)) {
    Serial.print(F("[wifi] WARNING: SSID \""));
    Serial.print(WIFI_SSID);
    Serial.println(F("\" looks like a 5GHz band name. This board (ESP32-S3)"
                      " only supports 2.4GHz Wi-Fi (802.11 b/g/n) and can"
                      " NEVER join a 5GHz-only network. If your router"
                      " broadcasts separate 2.4G/5G SSIDs, use the 2.4GHz"
                      " one instead."));
  }

  WiFi.onEvent(vibuWifiOnEvent);
  WiFi.persistent(false);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(50);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(VIBU_GMT_OFFSET_SEC, VIBU_DAYLIGHT_OFFSET_SEC, VIBU_NTP_SERVER_1, VIBU_NTP_SERVER_2);
  g_timeStatus = VIBU_TIME_WIFI_CONNECTING;
  g_wifiBeginMs = millis();
  g_wifiFailCount = 0;
}

static bool vibuTimeIsSynced() {
  return g_timeStatus == VIBU_TIME_SYNCED;
}

static VibuTimeStatus vibuTimeStatus() {
  return g_timeStatus;
}

static bool vibuTimeGetLocalTm(struct tm* out) {
  if (!out) return false;
  return getLocalTime(out, 0);
}

static time_t vibuTimeEpoch() {
  time_t now = 0;
  time(&now);
  return now;
}

static void vibuTimeFormatClock(char* buf, size_t len) {
  if (!buf || len == 0) return;
  struct tm ti;
  if (!vibuTimeGetLocalTm(&ti)) {
    snprintf(buf, len, "--:--");
    return;
  }
  strftime(buf, len, "%H:%M", &ti);
}

static void vibuTimeFormatClockSeconds(char* buf, size_t len) {
  if (!buf || len == 0) return;
  struct tm ti;
  if (!vibuTimeGetLocalTm(&ti)) {
    snprintf(buf, len, "--:--:--");
    return;
  }
  strftime(buf, len, "%H:%M:%S", &ti);
}

static void vibuTimeFormatDate(char* buf, size_t len) {
  if (!buf || len == 0) return;
  struct tm ti;
  if (!vibuTimeGetLocalTm(&ti)) {
    snprintf(buf, len, "----/--/--");
    return;
  }
  strftime(buf, len, "%Y-%m-%d", &ti);
}

static void vibuTimeFormatIso8601(char* buf, size_t len) {
  if (!buf || len == 0) return;
  struct tm ti;
  if (!vibuTimeGetLocalTm(&ti)) {
    snprintf(buf, len, "");
    return;
  }
  strftime(buf, len, "%Y-%m-%dT%H:%M:%S", &ti);
}

static void vibuTimePrintJson(Stream& out) {
  char clockBuf[12];
  char dateBuf[12];
  char isoBuf[24];

  vibuTimeFormatClockSeconds(clockBuf, sizeof(clockBuf));
  vibuTimeFormatDate(dateBuf, sizeof(dateBuf));
  vibuTimeFormatIso8601(isoBuf, sizeof(isoBuf));

  out.print(F("{\"synced\":"));
  out.print(vibuTimeIsSynced() ? F("true") : F("false"));
  out.print(F(",\"status\":\""));
  out.print(vibuTimeStatusName(g_timeStatus));
  out.print(F("\",\"wifi\":\""));
  out.print(WiFi.isConnected() ? F("connected") : F("disconnected"));
  out.print(F("\",\"epoch\":"));
  out.print((long)vibuTimeEpoch());
  out.print(F(",\"time\":\""));
  out.print(clockBuf);
  out.print(F("\",\"date\":\""));
  out.print(dateBuf);
  out.print(F("\",\"iso\":\""));
  out.print(isoBuf);
  out.println(F("\"}"));
}

static void vibuTimeHandleSerialLine(const String& line) {
  if (line.length() == 0) return;

  if (line.equalsIgnoreCase(F("time")) ||
      line.equalsIgnoreCase(F("GET /time")) ||
      line.equalsIgnoreCase(F("/api/time"))) {
    vibuTimePrintJson(Serial);
    return;
  }

  if (line.equalsIgnoreCase(F("time/status"))) {
    Serial.print(F("{\"status\":\""));
    Serial.print(vibuTimeStatusName(g_timeStatus));
    Serial.print(F("\",\"wifi\":\""));
    Serial.print(WiFi.isConnected() ? F("connected") : F("disconnected"));
    Serial.println(F("\"}"));
  }
}

static void vibuTimePollSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      line.trim();
      if (line.length() > 0) {
        vibuTimeHandleSerialLine(line);
      }
      line = "";
    } else if (line.length() < 64) {
      line += c;
    }
  }
}

// Non-blocking Wi-Fi + NTP upkeep — call every loop().
static void vibuTimeService() {
  vibuTimePollSerial();

  uint32_t now = millis();
  if (now - g_timeServiceMs < 250) return;
  g_timeServiceMs = now;

  if (WiFi.status() == WL_CONNECTED) {
    if (g_timeStatus == VIBU_TIME_WIFI_CONNECTING) {
      g_timeStatus = VIBU_TIME_WIFI_CONNECTED;
      Serial.print(F("Vibu WiFi: "));
      Serial.println(WiFi.localIP());
    }

    struct tm ti;
    if (getLocalTime(&ti, 100)) {
      if (g_timeStatus != VIBU_TIME_SYNCED) {
        g_timeStatus = VIBU_TIME_SYNCED;
        char clockBuf[12];
        vibuTimeFormatClockSeconds(clockBuf, sizeof(clockBuf));
        Serial.print(F("Vibu NTP synced: "));
        Serial.println(clockBuf);
      }
      return;
    }
  } else if (g_timeStatus != VIBU_TIME_WIFI_CONNECTING || (now - g_wifiBeginMs) > 30000) {
    if (g_timeStatus == VIBU_TIME_SYNCED) {
      g_timeStatus = VIBU_TIME_WIFI_CONNECTED;
    }
    if (!WiFi.isConnected() && (now - g_wifiBeginMs) > VIBU_WIFI_RECONNECT_MS) {
      // Still stuck after a while — run a one-off scan (throttled) so the
      // cause (band/typo/range/password) is visible in Serial, then nudge
      // the stack. Not done every cycle to avoid fighting setAutoReconnect.
      if (g_wifiFailCount > 0 && (now - g_lastScanMs) > VIBU_WIFI_SCAN_COOLDOWN_MS) {
        g_lastScanMs = now;
        vibuWifiScanAndReport();
      }
      Serial.print(F("[wifi] still not connected after "));
      Serial.print((now - g_wifiBeginMs) / 1000);
      Serial.println(F("s, retrying..."));
      WiFi.reconnect();
      g_wifiBeginMs = now;
    }
  }
}
