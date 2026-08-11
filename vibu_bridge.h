#pragma once

// Two-way bridge with the claude-nod Mac app (display + mood).
//
// Mac -> ESP32: POST /event, /permission, /usage, /mood  |  GET /health  (port 19191)
// ESP32 -> Mac: touch -> POST http://<mac-ip>:19191/touch
//
// Discovery: broadcasts a UDP beacon every 5s to the subnet broadcast
// address on port 19192 — the real app's actual discovery listener port
// (src/main/discovery.ts), NOT the same as VIBU_HTTP_PORT/VIBU_MAC_PORT
// (19191, a separate TCP concern). Same wire format as the claude-nod
// button module, so the Mac app finds Vibu automatically — no more
// hand-editing MAIN_VITE_ESP32_URL after every reboot/reconnect.
// "svc":"vibu" (vs. "claude-nod") lets the Mac app tell the two device
// kinds apart on the same discovery port.
//   {"svc":"vibu","id":"<mac>","name":"vibu-XXXX","ip":"...","port":19191}

#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiUdp.h>
#include "vibu_face.h"
#include "vibu_time.h"

#ifndef VIBU_HTTP_PORT
#define VIBU_HTTP_PORT 19191
#endif

#ifndef VIBU_MAC_PORT
#define VIBU_MAC_PORT 19191
#endif

// Must match the real app's discovery listener (src/main/discovery.ts),
// which is 19192 — separate from VIBU_HTTP_PORT/VIBU_MAC_PORT (19191).
#ifndef VIBU_DISCOVERY_PORT
#define VIBU_DISCOVERY_PORT 19192
#endif

#ifndef VIBU_BEACON_MS
#define VIBU_BEACON_MS 5000
#endif

// Capacitive touch module (TTP223): SIG→D6, VCC→3V3, GND→GND.
// D4/D5 reserved for MPU-9250 I2C. Active HIGH by default.
#ifndef VIBU_TOUCH_PIN
#define VIBU_TOUCH_PIN D6
#endif

#ifndef VIBU_TOUCH_ACTIVE
#define VIBU_TOUCH_ACTIVE HIGH
#endif

// Debounce filters electrical bounce; double-tap window must be longer than
// debounce so two deliberate taps aren't merged into one press. Long-press
// (hold-to-toggle clock/face) must be longer than the double-tap window so
// a slow double-tap isn't mistaken for a hold.
#define VIBU_TOUCH_DEBOUNCE_MS      120
#define VIBU_TOUCH_DOUBLE_WINDOW_MS 450
#define VIBU_TOUCH_LONGPRESS_MS     900

typedef void (*VibuMoodCallback)(VibuState state);
// Lets the bridge check "is the face still showing the mood I scheduled a
// revert for?" before reverting — avoids clobbering a newer mood (e.g. a
// shake that happened during a touch-triggered hold).
typedef bool (*VibuStateMatchFn)(VibuState state);
// Fired once when a touch is held past VIBU_TOUCH_LONGPRESS_MS — used to
// toggle between the face and clock scenes.
typedef void (*VibuLongPressCallback)();
// Fired on POST /scene {"scene":"clock"|"face"} — lets the Mac app / web UI
// switch scenes remotely, same idea as /mood for moods.
typedef void (*VibuSceneCallback)(const String& name);
// Lets /health report the scene actually showing right now (so the web UI
// stays in sync even if the scene was changed by a touch long-press).
typedef const char* (*VibuSceneNameFn)();
// Fired on POST /preview — designer pushes glyph frames for live on-device
// rendering. framesFlat = frameCount * rows consecutive row masks.
typedef void (*VibuPreviewCallback)(uint8_t rows, uint8_t cols, uint8_t fps, bool mirror, bool pair,
                                    const uint16_t* framesFlat, uint8_t frameCount);

static WebServer g_server(VIBU_HTTP_PORT);
static WiFiUDP g_discoveryUdp;

static IPAddress g_macIP;
static bool g_macKnown = false;

static String g_deviceId;
static String g_deviceName;
static bool g_discoveryStarted = false;
static uint32_t g_lastBeaconMs = 0;

static VibuMoodCallback g_onMood = nullptr;
static VibuStateMatchFn g_isCurrentState = nullptr;
static VibuLongPressCallback g_onLongPress = nullptr;
static VibuSceneCallback g_onScene = nullptr;
static VibuSceneNameFn g_sceneName = nullptr;
static VibuPreviewCallback g_onPreview = nullptr;
static bool g_httpStarted = false;

static int g_lastTouchLevel = (VIBU_TOUCH_ACTIVE == HIGH) ? LOW : HIGH;
static uint32_t g_lastTouchMs = 0;
static uint32_t g_touchPressAt = 0;
static bool g_longPressFired = false;
static uint32_t g_moodRevertAt = 0;
static VibuState g_moodRevertFor = VIBU_IDLE;
static bool g_moodRevertPending = false;

static bool g_touchPendingSingle = false;
static uint32_t g_touchPendingAt = 0;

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

// Derives a stable id/name from the MAC once, mirroring the claude-nod
// module's "nod-XXXX" convention ("vibu-XXXX" here).
static void vibuBridgeEnsureIdentity() {
  if (g_deviceId.length() > 0) return;
  g_deviceId = WiFi.macAddress();
  String suffix = g_deviceId.substring(12);
  suffix.replace(":", "");
  g_deviceName = "vibu-" + suffix;
}

static uint32_t g_beaconCount = 0;

// Sends one beacon packet to `dest` and logs the outcome. Split out so
// vibuBridgeSendBeacon() can fire it at both the subnet-directed broadcast
// and the global limited-broadcast address — some network/driver
// combinations honor one but not the other, so hitting both maximizes the
// odds the finder app actually sees it.
static void vibuBridgeSendBeaconTo(IPAddress dest, const String& msg) {
  g_discoveryUdp.beginPacket(dest, VIBU_DISCOVERY_PORT);
  size_t sent = g_discoveryUdp.print(msg);
  bool ok = g_discoveryUdp.endPacket() != 0;
  g_beaconCount++;

  Serial.print(F("[beacon] #"));
  Serial.print(g_beaconCount);
  Serial.print(F(" -> "));
  Serial.print(dest);
  Serial.print(':');
  Serial.print(VIBU_DISCOVERY_PORT);
  Serial.print(ok ? F(" sent ") : F(" FAILED "));
  Serial.print(sent);
  Serial.print(F("B  "));
  Serial.println(msg);
}

static void vibuBridgeSendBeacon() {
  vibuBridgeEnsureIdentity();
  String msg = "{\"svc\":\"vibu\",\"id\":\"" + g_deviceId +
               "\",\"name\":\"" + g_deviceName +
               "\",\"ip\":\"" + WiFi.localIP().toString() +
               "\",\"port\":" + String(VIBU_HTTP_PORT) + "}";
  vibuBridgeSendBeaconTo(WiFi.broadcastIP(), msg);
  vibuBridgeSendBeaconTo(IPAddress(255, 255, 255, 255), msg);
}

static void vibuBridgeScheduleMood(VibuState state, uint32_t holdMs) {
  if (g_onMood) g_onMood(state);
  if (holdMs > 0 && state != VIBU_IDLE) {
    g_moodRevertAt = millis() + holdMs;
    g_moodRevertFor = state;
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

// -------- on-screen request/code log (bottom strip) --------
// Mirrors the Serial [event]/[permission]/... logs onto the physical
// display — one line showing the endpoint that was just hit and the
// mood/scene "code" it produced. Handy when there's no serial monitor
// attached. Drawn by the main sketch every frame tick, after whatever the
// active scene painted, so it survives full-screen scene repaints.
static char g_logLine[24] = "";

static void vibuBridgeUpper(const char* s, char* out, size_t outN) {
  size_t i = 0;
  for (; s[i] && i < outN - 1; i++) {
    char c = s[i];
    out[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
  }
  out[i] = 0;
}

// Font only has A-Z/a-z/0-9 glyphs (no punctuation) — a plain space between
// tag and code reads as a blank gap, which doubles as a clean separator.
static void vibuBridgeSetLog(const char* endpointTag, const char* code) {
  char codeUp[14];
  vibuBridgeUpper(code, codeUp, sizeof(codeUp));
  snprintf(g_logLine, sizeof(g_logLine), "%s %s", endpointTag, codeUp);
}

static const int VIBU_LOG_Y      = SCREEN_H - 24;
static const int VIBU_LOG_PITCH  = 2;
static const int VIBU_LOG_DOT    = 1;
static const int VIBU_LOG_BAND_H = 26;

// Called from the main sketch's loop() after each scene's own render, once
// per frame tick — cheap (one thin strip) and guarantees the log survives
// any full-screen repaint the active scene just did.
static void vibuBridgeDrawLog(Adafruit_GFX &gfx) {
  if (!g_logLine[0]) return;
  gfx.fillRect(0, VIBU_LOG_Y - VIBU_LOG_BAND_H / 2, SCREEN_W, VIBU_LOG_BAND_H, g_bg);
  drawTinyText(gfx, CX, VIBU_LOG_Y, g_logLine, VIBU_LOG_PITCH, VIBU_LOG_DOT, VIBU_INK);
}

static void vibuBridgeHandleEvent() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  Serial.print(F("[event] "));
  Serial.println(body);
  vibuBridgeScheduleMood(VIBU_THINKING, 2500);
  vibuBridgeSetLog("EVENT", vibuStateName(VIBU_THINKING));
  g_server.send(200, "application/json", "{\"ok\":true,\"mood\":\"thinking\"}");
}

static void vibuBridgeHandlePermission() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  String tool = vibuBridgeExtractToolName(body);
  Serial.print(F("[permission] "));
  Serial.println(tool.length() ? tool : body);
  vibuBridgeScheduleMood(VIBU_CURIOUS, 4000);
  vibuBridgeSetLog("PERM", vibuStateName(VIBU_CURIOUS));
  g_server.send(200, "application/json", "{\"ok\":true,\"mood\":\"curious\"}");
}

static void vibuBridgeHandleUsage() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  Serial.print(F("[usage] "));
  Serial.println(body);
  vibuBridgeScheduleMood(VIBU_EXCITED, 1800);
  vibuBridgeSetLog("USAGE", vibuStateName(VIBU_EXCITED));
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
  vibuBridgeSetLog("MOOD", vibuStateName(state));
  String resp = String("{\"ok\":true,\"mood\":\"") + vibuStateName(state) + "\"}";
  g_server.send(200, "application/json", resp);
}

static void vibuBridgeHandleScene() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();
  String name = body;
  int k = body.indexOf("\"scene\"");
  if (k >= 0) {
    int c = body.indexOf(':', k);
    int q1 = body.indexOf('"', c + 1);
    int q2 = body.indexOf('"', q1 + 1);
    if (q1 >= 0 && q2 >= 0) name = body.substring(q1 + 1, q2);
  }
  name.trim();
  Serial.print(F("[scene] "));
  Serial.println(name);
  if (g_onScene) g_onScene(name);
  vibuBridgeSetLog("SCENE", name.c_str());
  g_server.send(200, "application/json", String("{\"ok\":true,\"scene\":\"") + name + "\"}");
}

static bool vibuBridgeJsonBool(const String& body, const char* key, bool defVal) {
  String needle = String("\"") + key + "\"";
  int k = body.indexOf(needle);
  if (k < 0) return defVal;
  int c = body.indexOf(':', k);
  if (c < 0) return defVal;
  int i = c + 1;
  while (i < (int)body.length() && (body[i] == ' ' || body[i] == '\t')) i++;
  if (body.startsWith("true", i)) return true;
  if (body.startsWith("false", i)) return false;
  return defVal;
}

static int vibuBridgeJsonInt(const String& body, const char* key, int defVal) {
  String needle = String("\"") + key + "\"";
  int k = body.indexOf(needle);
  if (k < 0) return defVal;
  int c = body.indexOf(':', k);
  if (c < 0) return defVal;
  int i = c + 1;
  while (i < (int)body.length() && (body[i] == ' ' || body[i] == '\t')) i++;
  return body.substring(i).toInt();
}

// Parse a flat JSON number array starting at '[' → out[]. Returns count or -1.
static int vibuBridgeParseUintArray(const String& body, int openBracket, uint16_t* out, int maxN) {
  if (openBracket < 0 || openBracket >= (int)body.length() || body[openBracket] != '[') return -1;
  int i = openBracket + 1;
  int n = 0;
  while (i < (int)body.length() && n < maxN) {
    while (i < (int)body.length() &&
           (body[i] == ' ' || body[i] == '\n' || body[i] == '\r' || body[i] == '\t' || body[i] == ',')) {
      i++;
    }
    if (i >= (int)body.length()) break;
    if (body[i] == ']') break;
    if (body[i] == '[') {
      // Nested array — skip to matching ']' without consuming (frames of frames).
      return -2;
    }
    // Hex 0xNN or decimal.
    long val = 0;
    if (i + 1 < (int)body.length() && body[i] == '0' && (body[i + 1] == 'x' || body[i + 1] == 'X')) {
      i += 2;
      while (i < (int)body.length()) {
        char ch = body[i];
        int d = -1;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = 10 + ch - 'a';
        else if (ch >= 'A' && ch <= 'F') d = 10 + ch - 'A';
        if (d < 0) break;
        val = (val << 4) | d;
        i++;
      }
    } else {
      bool neg = false;
      if (body[i] == '-') { neg = true; i++; }
      if (i >= (int)body.length() || body[i] < '0' || body[i] > '9') return -1;
      while (i < (int)body.length() && body[i] >= '0' && body[i] <= '9') {
        val = val * 10 + (body[i] - '0');
        i++;
      }
      if (neg) val = -val;
    }
    out[n++] = (uint16_t)val;
  }
  return n;
}

static void vibuBridgeHandlePreview() {
  vibuBridgeRememberMac();
  String body = vibuBridgeBody();

  int rows = vibuBridgeJsonInt(body, "rows", 8);
  int cols = vibuBridgeJsonInt(body, "cols", 8);
  int fps  = vibuBridgeJsonInt(body, "fps", 6);
  bool mirror = vibuBridgeJsonBool(body, "mirror", false);
  bool pair   = vibuBridgeJsonBool(body, "pair", true);
  if (rows < 1) rows = 1;
  if (cols < 1) cols = 1;
  if (rows > VIBU_PREVIEW_MAX_ROWS) rows = VIBU_PREVIEW_MAX_ROWS;
  if (cols > VIBU_PREVIEW_MAX_COLS) cols = VIBU_PREVIEW_MAX_COLS;
  if (fps < 1) fps = 1;
  if (fps > 30) fps = 30;

  static uint16_t flat[VIBU_PREVIEW_MAX_FRAMES * VIBU_PREVIEW_MAX_ROWS];
  int frameCount = 0;
  int total = 0;

  int framesKey = body.indexOf("\"frames\"");
  int frameKey  = body.indexOf("\"frame\"");
  int dataKey   = body.indexOf("\"data\"");

  if (framesKey >= 0) {
    int c = body.indexOf(':', framesKey);
    int br = body.indexOf('[', c);
    // Nested: [[...],[...]] — walk each inner array.
    if (br >= 0 && br + 1 < (int)body.length() && body[br + 1] == '[') {
      int i = br + 1;
      while (i < (int)body.length() && frameCount < VIBU_PREVIEW_MAX_FRAMES) {
        while (i < (int)body.length() && body[i] != '[' && body[i] != ']') i++;
        if (i >= (int)body.length() || body[i] == ']') break;
        int n = vibuBridgeParseUintArray(body, i, &flat[frameCount * rows], rows);
        if (n < 0) break;
        // Pad short frames.
        for (int r = n; r < rows; r++) flat[frameCount * rows + r] = 0;
        frameCount++;
        // Advance past this inner array.
        int depth = 0;
        for (; i < (int)body.length(); i++) {
          if (body[i] == '[') depth++;
          else if (body[i] == ']') {
            depth--;
            if (depth == 0) { i++; break; }
          }
        }
      }
    } else if (br >= 0) {
      // Flat list treated as one frame if length == rows, else packed frames.
      int n = vibuBridgeParseUintArray(body, br, flat, VIBU_PREVIEW_MAX_FRAMES * VIBU_PREVIEW_MAX_ROWS);
      if (n > 0) {
        total = n;
        frameCount = total / rows;
        if (frameCount < 1) frameCount = 1;
        if (frameCount > VIBU_PREVIEW_MAX_FRAMES) frameCount = VIBU_PREVIEW_MAX_FRAMES;
      }
    }
  } else if (dataKey >= 0) {
    int c = body.indexOf(':', dataKey);
    int br = body.indexOf('[', c);
    int n = vibuBridgeParseUintArray(body, br, flat, VIBU_PREVIEW_MAX_FRAMES * VIBU_PREVIEW_MAX_ROWS);
    if (n > 0) {
      frameCount = n / rows;
      if (frameCount < 1) frameCount = 1;
      if (frameCount > VIBU_PREVIEW_MAX_FRAMES) frameCount = VIBU_PREVIEW_MAX_FRAMES;
    }
  } else if (frameKey >= 0) {
    int c = body.indexOf(':', frameKey);
    int br = body.indexOf('[', c);
    int n = vibuBridgeParseUintArray(body, br, flat, rows);
    if (n > 0) {
      for (int r = n; r < rows; r++) flat[r] = 0;
      frameCount = 1;
    }
  }

  if (frameCount < 1) {
    g_server.send(400, "application/json", "{\"ok\":false,\"error\":\"missing frame data\"}");
    return;
  }

  Serial.print(F("[preview] "));
  Serial.print(rows);
  Serial.print('x');
  Serial.print(cols);
  Serial.print(F(" frames="));
  Serial.print(frameCount);
  Serial.print(F(" fps="));
  Serial.println(fps);

  if (g_onPreview) g_onPreview((uint8_t)rows, (uint8_t)cols, (uint8_t)fps, mirror, pair, flat, (uint8_t)frameCount);
  char dims[14];
  snprintf(dims, sizeof(dims), "%dx%dx%d", rows, cols, frameCount);
  vibuBridgeSetLog("PREVIEW", dims);
  g_server.send(200, "application/json", "{\"ok\":true,\"scene\":\"preview\"}");
}

// GET / — there's no companion web app anymore (the Designer/control panel
// was removed), so hitting the bare device URL in a browser used to 404.
// This gives a minimal built-in status page instead, self-refreshing so it
// doubles as a lightweight "is it alive" dashboard with zero setup.
static void vibuBridgeHandleRoot() {
  vibuBridgeRememberMac();
  vibuBridgeEnsureIdentity();
  uint32_t upSec = millis() / 1000;
  uint32_t upMin = upSec / 60;
  String html;
  html.reserve(1024);
  html += F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<meta http-equiv='refresh' content='5'>"
            "<title>");
  html += g_deviceName;
  html += F("</title><style>"
            "body{background:#000;color:#e08a2e;font-family:ui-monospace,Consolas,monospace;"
            "padding:24px;font-size:15px}"
            "h1{color:#ff9d3d;letter-spacing:2px;font-size:20px;margin:0 0 12px}"
            "table{border-collapse:collapse}"
            "td{padding:3px 10px 3px 0;vertical-align:top}"
            "td.k{color:#a5602a;white-space:nowrap}"
            "a{color:#ff9d3d}"
            "</style></head><body>"
            "<h1>&#9679; ");
  html += g_deviceName;
  html += F("</h1><table>"
            "<tr><td class='k'>status</td><td>online</td></tr>"
            "<tr><td class='k'>id</td><td>");
  html += g_deviceId;
  html += F("</td></tr><tr><td class='k'>ip</td><td>");
  html += WiFi.localIP().toString();
  html += F(":");
  html += String(VIBU_HTTP_PORT);
  html += F("</td></tr><tr><td class='k'>scene</td><td>");
  html += g_sceneName ? g_sceneName() : "unknown";
  html += F("</td></tr><tr><td class='k'>wifi</td><td>");
  html += WiFi.isConnected() ? F("connected") : F("disconnected");
  html += F("</td></tr><tr><td class='k'>ntp</td><td>");
  html += vibuTimeIsSynced() ? F("synced") : F("pending");
  html += F("</td></tr><tr><td class='k'>uptime</td><td>");
  html += String(upMin);
  html += F("m ");
  html += String(upSec % 60);
  html += F("s</td></tr><tr><td class='k'>beacons sent</td><td>");
  html += String(g_beaconCount);
  html += F("</td></tr></table>"
            "<p><a href='/health'>/health</a> (JSON)</p>"
            "</body></html>");
  g_server.send(200, "text/html", html);
}

static void vibuBridgeHandleHealth() {
  vibuBridgeRememberMac();
  vibuBridgeEnsureIdentity();
  String json = "{\"status\":\"ok\",\"device\":\"vibu\",\"id\":\"";
  json += g_deviceId;
  json += "\",\"name\":\"";
  json += g_deviceName;
  json += "\",\"wifi\":\"";
  json += WiFi.isConnected() ? "connected" : "disconnected";
  json += "\",\"ip\":\"";
  json += WiFi.localIP().toString();
  json += "\",\"mac_known\":";
  json += g_macKnown ? "true" : "false";
  json += ",\"ntp\":\"";
  json += vibuTimeIsSynced() ? "synced" : "pending";
  json += "\",\"scene\":\"";
  json += g_sceneName ? g_sceneName() : "unknown";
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

  // A pending single tap whose double-tap window has expired without a
  // second press → resolve it as a plain Happy touch now.
  if (g_touchPendingSingle && (now - g_touchPendingAt) > VIBU_TOUCH_DOUBLE_WINDOW_MS) {
    g_touchPendingSingle = false;
    Serial.println(F("[touch] single -> happy"));
    vibuBridgeScheduleMood(VIBU_HAPPY, 1200);
  }

  // Still holding from an earlier press — check for a long-press once, and
  // stop it from also resolving into a tap mood on release.
  if (pressed && wasPressed && !g_longPressFired && g_touchPressAt != 0 &&
      (now - g_touchPressAt) >= VIBU_TOUCH_LONGPRESS_MS) {
    g_longPressFired = true;
    g_touchPendingSingle = false;
    Serial.println(F("[touch] long-press -> toggle scene"));
    if (g_onLongPress) g_onLongPress();
  }

  if (!wasPressed && pressed && (now - g_lastTouchMs) > VIBU_TOUCH_DEBOUNCE_MS) {
    g_lastTouchMs = now;
    g_touchPressAt = now;
    g_longPressFired = false;
    Serial.print(F("[touch] PRESS   gpio="));
    Serial.print(VIBU_TOUCH_PIN);
    Serial.print(F(" level="));
    Serial.print(level);
    Serial.print(F(" t="));
    Serial.print(now);
    Serial.println(F(" ms"));
    vibuBridgePostTouch();

    if (g_touchPendingSingle && (now - g_touchPendingAt) <= VIBU_TOUCH_DOUBLE_WINDOW_MS) {
      // Second press within the window → double-tap → Love.
      g_touchPendingSingle = false;
      Serial.println(F("[touch] double -> love"));
      vibuBridgeScheduleMood(VIBU_LOVE, 2000);
    } else {
      // First press → wait to see if a second one follows.
      g_touchPendingSingle = true;
      g_touchPendingAt = now;
    }
  } else if (wasPressed && !pressed) {
    Serial.print(F("[touch] RELEASE gpio="));
    Serial.print(VIBU_TOUCH_PIN);
    Serial.print(F(" level="));
    Serial.print(level);
    Serial.print(F(" t="));
    Serial.print(now);
    Serial.println(F(" ms"));
    g_touchPressAt = 0;
    g_longPressFired = false;
  }
  g_lastTouchLevel = level;
#endif
}

static void vibuBridgePollMoodRevert() {
  if (!g_moodRevertPending) return;
  if ((int32_t)(millis() - g_moodRevertAt) < 0) return;
  g_moodRevertPending = false;
  // Something else (e.g. a shake, or another mood) may have taken over
  // since this hold was scheduled — don't stomp on it.
  if (g_isCurrentState && !g_isCurrentState(g_moodRevertFor)) {
    Serial.println(F("[mood] revert skipped (state changed)"));
    return;
  }
  if (g_onMood) g_onMood(VIBU_IDLE);
  Serial.println(F("[mood] revert idle"));
}

static void vibuBridgeRegisterRoutes() {
  g_server.on("/", HTTP_GET, vibuBridgeHandleRoot);
  g_server.on("/event", HTTP_POST, vibuBridgeHandleEvent);
  g_server.on("/permission", HTTP_POST, vibuBridgeHandlePermission);
  g_server.on("/usage", HTTP_POST, vibuBridgeHandleUsage);
  g_server.on("/mood", HTTP_POST, vibuBridgeHandleMood);
  g_server.on("/scene", HTTP_POST, vibuBridgeHandleScene);
  g_server.on("/preview", HTTP_POST, vibuBridgeHandlePreview);
  g_server.on("/health", HTTP_GET, vibuBridgeHandleHealth);
}

static void vibuBridgeBegin(VibuMoodCallback onMood, VibuStateMatchFn isCurrentState = nullptr,
                             VibuLongPressCallback onLongPress = nullptr, VibuSceneCallback onScene = nullptr,
                             VibuSceneNameFn sceneName = nullptr, VibuPreviewCallback onPreview = nullptr) {
  g_onMood = onMood;
  g_isCurrentState = isCurrentState;
  g_onLongPress = onLongPress;
  g_onScene = onScene;
  g_sceneName = sceneName;
  g_onPreview = onPreview;
#if VIBU_TOUCH_PIN >= 0
  // TTP223 drives HIGH on touch; pulldown keeps SIG quiet when unplugged.
  // Button-to-GND: redefine VIBU_TOUCH_ACTIVE to LOW and use INPUT_PULLUP.
  if (VIBU_TOUCH_ACTIVE == HIGH) {
    pinMode(VIBU_TOUCH_PIN, INPUT_PULLDOWN);
  } else {
    pinMode(VIBU_TOUCH_PIN, INPUT_PULLUP);
  }
  g_lastTouchLevel = digitalRead(VIBU_TOUCH_PIN);
  Serial.print(F("Touch: pin D6, active "));
  Serial.println(VIBU_TOUCH_ACTIVE == HIGH ? F("HIGH (TTP223)") : F("LOW (button)"));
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
  Serial.println(F("HTTP: GET / (status page) | /health  |  POST /event | /permission | /usage | /mood | /scene | /preview"));
}

// Starts the discovery beacon once Wi-Fi is up, then keeps it alive on its
// own timer — independent of vibuBridgeEnsureServer() so a beacon still
// goes out even if the HTTP server somehow failed to start.
static void vibuBridgeEnsureDiscovery() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!g_discoveryStarted) {
    vibuBridgeEnsureIdentity();
    g_discoveryStarted = true;
    Serial.print(F("[discovery] broadcasting as "));
    Serial.print(g_deviceName);
    Serial.print(F(" (id="));
    Serial.print(g_deviceId);
    Serial.println(F(") every 5s"));
    vibuBridgeSendBeacon();
    g_lastBeaconMs = millis();
    return;
  }
  uint32_t now = millis();
  if (now - g_lastBeaconMs >= VIBU_BEACON_MS) {
    g_lastBeaconMs = now;
    vibuBridgeSendBeacon();
  }
}

static void vibuBridgeService() {
  vibuBridgeEnsureServer();
  vibuBridgeEnsureDiscovery();
  // Touch works even before Wi-Fi / HTTP (local mood reaction).
  vibuBridgePollTouch();
  vibuBridgePollMoodRevert();
  if (!g_httpStarted) return;
  g_server.handleClient();
}

static bool vibuBridgeHttpReady() {
  return WiFi.isConnected();
}
