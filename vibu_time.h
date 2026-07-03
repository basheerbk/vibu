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
    if (!WiFi.isConnected() && (now - g_wifiBeginMs) > 5000) {
      WiFi.reconnect();
      g_wifiBeginMs = now;
    }
  }
}
