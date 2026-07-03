#pragma once

// Two-way bridge with the claude-nod Mac app (display + mood).
//
// Mac -> ESP32: POST /event, /permission, /usage, /mood  |  GET /health  (port 80)
// ESP32 -> Mac: touch -> POST http://<mac-ip>:19191/touch
//
// Mac .env: MAIN_VITE_ESP32_URL=http://<printed-ip>

#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include "vibu_face.h"
#include "vibu_time.h"

#ifndef VIBU_HTTP_PORT
#define VIBU_HTTP_PORT 80
#endif

#ifndef VIBU_MAC_PORT
#define VIBU_MAC_PORT 19191
#endif

// XIAO ESP32S3 — D4 is free (display uses D0–D3, D8–D10). Wire touch to D4 + GND.
#ifndef VIBU_TOUCH_PIN
#define VIBU_TOUCH_PIN D4
#endif

#ifndef VIBU_TOUCH_ACTIVE
#define VIBU_TOUCH_ACTIVE LOW
#endif

#define VIBU_TOUCH_DEBOUNCE_MS 250

typedef void (*VibuMoodCallback)(VibuState state);

static WebServer g_server(VIBU_HTTP_PORT);

static IPAddress g_macIP;
static bool g_macKnown = false;

static VibuMoodCallback g_onMood = nullptr;
static bool g_httpStarted = false;

static int g_lastTouchLevel = HIGH;
static uint32_t g_lastTouchMs = 0;
static uint32_t g_moodRevertAt = 0;
static bool g_moodRevertPending = false;

static const char* vibuStateName(VibuState s) {
  switch (s) {
    case VIBU_HAPPY:     return "happy";
    case VIBU_SLEEPY:    return "sleepy";
    case VIBU_EXCITED:   return "excited";
    case VIBU_CURIOUS:   return "curious";
    case VIBU_THINKING:  return "thinking";
    case VIBU_LOVE:      return "love";
    case VIBU_SAD:       return "sad";
    case VIBU_ANGRY:     return "angry";
    case VIBU_SURPRISED: return "surprised";
    default:             return "idle";
  }
}

static VibuState vibuStateFromName(const String& name) {
  if (name.equalsIgnoreCase("happy"))     return VIBU_HAPPY;
  if (name.equalsIgnoreCase("sleepy"))    return VIBU_SLEEPY;
  if (name.equalsIgnoreCase("excited"))   return VIBU_EXCITED;
  if (name.equalsIgnoreCase("curious"))   return VIBU_CURIOUS;
  if (name.equalsIgnoreCase("thinking"))  return VIBU_THINKING;
  if (name.equalsIgnoreCase("love"))      return VIBU_LOVE;
  if (name.equalsIgnoreCase("sad"))       return VIBU_SAD;
  if (name.equalsIgnoreCase("angry"))     return VIBU_ANGRY;
  if (name.equalsIgnoreCase("surprised")) return VIBU_SURPRISED;
  return VIBU_IDLE;
}

static void vibuBridgeRememberMac() {
  IPAddress ip = g_server.client().remoteIP();
  if (ip == IPAddress(0, 0, 0, 0)) return;
  if (!g_macKnown || ip != g_macIP) {
    g_macIP = ip;
    g_macKnown = true;
    Serial.print(F("[mac] learned IP = "));
    Serial.println(g_macIP);
  }
}

static void vibuBridgeScheduleMood(VibuState state, uint32_t holdMs) {
  if (g_onMood) g_onMood(state);
  if (holdMs > 0 && state != VIBU_IDLE) {
    g_moodRevertAt = millis() + holdMs;
    g_moodRevertPending = true;
  } else {
    g_moodRevertPending = false;
  }
}

static String vibuBridgeBody() {
  return g_server.hasArg("plain") ? g_server.arg("plain") : "";
}

static String vibuBridgeExtractToolName(const String& body) {
  int k = body.indexOf("\"tool_name\"");
  if (k < 0) return "";
  int c = body.indexOf(':', k);
  int q1 = body.indexOf('"', c + 1);
  int q2 = body.indexOf('"', q1 + 1);
  if (q1 < 0 || q2 < 0) return "";
  return body.substring(q1 + 1, q2);
}

static String vibuBridgeExtractMood(const String& body) {
  int k = body.indexOf("\"mood\"");
  if (k < 0) k = body.indexOf("\"state\"");
  if (k < 0) return "";
  int c = body.indexOf(':', k);
  int q1 = body.indexOf('"', c + 1);
  int q2 = body.indexOf('"', q1 + 1);
  if (q1 < 0 || q2 < 0) return "";
  return body.substring(q1 + 1, q2);
}

static void vibuBridgeHandleEvent() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  Serial.print(F("[event] "));
  Serial.println(body);
  vibuBridgeScheduleMood(VIBU_THINKING, 2500);
  g_server.send(200, "application/json", "{\"ok\":true,\"mood\":\"thinking\"}");
}

static void vibuBridgeHandlePermission() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  String tool = vibuBridgeExtractToolName(body);
  Serial.print(F("[permission] "));
  Serial.println(tool.length() ? tool : body);
  vibuBridgeScheduleMood(VIBU_CURIOUS, 4000);
  g_server.send(200, "application/json", "{\"ok\":true,\"mood\":\"curious\"}");
}

static void vibuBridgeHandleUsage() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  Serial.print(F("[usage] "));
  Serial.println(body);
  vibuBridgeScheduleMood(VIBU_EXCITED, 1800);
  g_server.send(200, "application/json", "{\"ok\":true,\"mood\":\"excited\"}");
}

static void vibuBridgeHandleMood() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  String moodName = vibuBridgeExtractMood(body);
  if (!moodName.length() && body.length() > 0 && body[0] != '{') {
    moodName = body;
    moodName.trim();
  }
  VibuState state = vibuStateFromName(moodName);
  Serial.print(F("[mood] "));
  Serial.println(vibuStateName(state));
  vibuBridgeScheduleMood(state, state == VIBU_IDLE ? 0 : 0);
  String resp = String("{\"ok\":true,\"mood\":\"") + vibuStateName(state) + "\"}";
  g_server.send(200, "application/json", resp);
}

static void vibuBridgeHandleHealth() {
  vibuBridgeRememberMac();
  String json = "{\"status\":\"ok\",\"device\":\"vibu\",\"wifi\":\"";
  json += WiFi.isConnected() ? "connected" : "disconnected";
  json += "\",\"ip\":\"";
  json += WiFi.localIP().toString();
  json += "\",\"mac_known\":";
  json += g_macKnown ? "true" : "false";
  json += ",\"ntp\":\"";
  json += vibuTimeIsSynced() ? "synced" : "pending";
  json += "\"}";
  g_server.send(200, "application/json", json);
}

static void vibuBridgePostTouch() {
  if (!g_macKnown) {
    Serial.println(F("[touch] no Mac IP yet — trigger any Mac->ESP32 request first"));
    return;
  }
  String url = "http://" + g_macIP.toString() + ":" + String(VIBU_MAC_PORT) + "/touch";
  HTTPClient http;
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  String payload = String("{\"event\":\"touch\",\"ts\":") + millis() + "}";
  int code = http.POST(payload);
  Serial.print(F("[touch] POST "));
  Serial.print(url);
  Serial.print(F(" -> "));
  Serial.println(code);
  http.end();
}

static void vibuBridgePollTouch() {
#if VIBU_TOUCH_PIN >= 0
  int level = digitalRead(VIBU_TOUCH_PIN);
  uint32_t now = millis();
  bool pressed = (level == VIBU_TOUCH_ACTIVE);
  bool wasPressed = (g_lastTouchLevel == VIBU_TOUCH_ACTIVE);

  if (!wasPressed && pressed && (now - g_lastTouchMs) > VIBU_TOUCH_DEBOUNCE_MS) {
    g_lastTouchMs = now;
    Serial.println(F("[touch] detected"));
    vibuBridgeScheduleMood(VIBU_HAPPY, 1200);
    vibuBridgePostTouch();
  }
  g_lastTouchLevel = level;
#endif
}

static void vibuBridgePollMoodRevert() {
  if (!g_moodRevertPending) return;
  if ((int32_t)(millis() - g_moodRevertAt) < 0) return;
  g_moodRevertPending = false;
  if (g_onMood) g_onMood(VIBU_IDLE);
  Serial.println(F("[mood] revert idle"));
}

static void vibuBridgeRegisterRoutes() {
  g_server.on("/event", HTTP_POST, vibuBridgeHandleEvent);
  g_server.on("/permission", HTTP_POST, vibuBridgeHandlePermission);
  g_server.on("/usage", HTTP_POST, vibuBridgeHandleUsage);
  g_server.on("/mood", HTTP_POST, vibuBridgeHandleMood);
  g_server.on("/health", HTTP_GET, vibuBridgeHandleHealth);
}

static void vibuBridgeBegin(VibuMoodCallback onMood) {
  g_onMood = onMood;
#if VIBU_TOUCH_PIN >= 0
  pinMode(VIBU_TOUCH_PIN, INPUT_PULLUP);
  g_lastTouchLevel = digitalRead(VIBU_TOUCH_PIN);
#endif
  vibuBridgeRegisterRoutes();
  // Do NOT call g_server.begin() here — wait until WiFi is connected.
  Serial.println(F("HTTP: routes registered (starts when Wi-Fi connects)"));
}

static void vibuBridgeEnsureServer() {
  if (g_httpStarted) return;
  if (WiFi.status() != WL_CONNECTED) return;
  g_server.begin();
  g_httpStarted = true;
  Serial.println(F("HTTP: POST /event | /permission | /usage | /mood  |  GET /health"));
}

static void vibuBridgeService() {
  vibuBridgeEnsureServer();
  if (!g_httpStarted) return;
  g_server.handleClient();
  vibuBridgePollTouch();
  vibuBridgePollMoodRevert();
}

static bool vibuBridgeHttpReady() {
  return WiFi.isConnected();
}
