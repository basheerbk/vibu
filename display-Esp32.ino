#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "vibu_platform.h"
#include "vibu_scene.h"
#include "vibu_face.h"
#include "vibu_boot.h"
#include "vibu_time.h"
#include "vibu_imu.h"
#include "vibu_gallery_image.h"
#include "vibu_dino.h"

// Touch on D6 (D4/D5 = MPU-9250 I2C). Must be before vibu_bridge.h
#define VIBU_TOUCH_PIN    D6
#define VIBU_TOUCH_ACTIVE HIGH

#include "vibu_bridge.h"

// -------------------------
// XIAO ESP32S3 Pin Mapping
// -------------------------
// TFT  : CS D1, DC D2, RST D3, BL D0, SCK D8, MISO D9, MOSI D10
// IMU  : SDA D4, SCL D5, VCC 3V3, GND
// Touch: SIG D6, VCC 3V3, GND
#define TFT_CS    D1
#define TFT_DC    D2
#define TFT_RST   D3
#define TFT_BL    D0

#define TFT_SCK   D8
#define TFT_MISO  D9
#define TFT_MOSI  D10

#define BAND_MAX_H 200

Adafruit_ILI9341 tft(TFT_CS, TFT_DC, TFT_RST);

// Framebuffers are allocated in setup() AFTER WiFi starts, so the WiFi
// driver can claim the internal RAM it needs first (it fails with
// ESP_ERR_NO_MEM otherwise). With PSRAM enabled these land in PSRAM.
static GFXcanvas16* canvas = nullptr;
static GFXcanvas16* band   = nullptr;

static VibuScene currentScene   = VIBU_SCENE_BOOT;
static VibuState currentState   = VIBU_IDLE;
static uint32_t frame           = 0;
static uint32_t bootFrame       = 0;
static uint32_t stateStartFrame = 0;
static uint32_t lastDrawMs      = 0;
static uint16_t lastBg          = VIBU_BG;
static bool displayOk           = false;

static const uint32_t FRAME_MS = 70;

static VibuBootContext bootCtx;
static bool ipAnnounced = false;

// -------- behavior: idle timeout, shake severity, activity tracking --------
static const uint32_t SLEEPY_TIMEOUT_MS = 3UL * 60UL * 1000UL;  // 3 min of no interaction
static uint32_t lastActivityMs = 0;
static uint32_t shakeIdleAt = 0;
static VibuState shakeActiveMood = VIBU_IDLE;

bool isCurrentVibuState(VibuState s) { return s == currentState; }

// Feeds the top-left HUD signal icon on the Face scene — cheap to compute,
// the icon itself only repaints when the derived status actually changes.
static uint8_t currentWifiIconStatus() {
  if (vibuTimeIsSynced()) return VIBU_WIFI_SYNCED;
  if (WiFi.isConnected()) return VIBU_WIFI_CONNECTED;
  if (vibuTimeStatus() == VIBU_TIME_WIFI_CONNECTING) return VIBU_WIFI_CONNECTING;
  return VIBU_WIFI_OFFLINE;
}

static const char* currentSceneName() {
  switch (currentScene) {
    case VIBU_SCENE_CLOCK:   return "clock";
    case VIBU_SCENE_FACE:    return "face";
    case VIBU_SCENE_BOOT:    return "boot";
    case VIBU_SCENE_PREVIEW: return "preview";
    case VIBU_SCENE_GALLERY: return "gallery";
    case VIBU_SCENE_DINO:    return "dino";
    default:                 return "unknown";
  }
}

bool buffersReady() {
  return canvas != nullptr && canvas->getBuffer() != nullptr &&
         band   != nullptr && band->getBuffer()   != nullptr;
}

void pushBootFrame() {
  g_bg = VIBU_BG;
  renderBootScene(*canvas, bootFrame, bootCtx);
  tft.drawRGBBitmap(0, 0, canvas->getBuffer(), SCREEN_W, SCREEN_H);
}

void pushFullFrame() {
  renderFullFrame(*canvas, currentState, frame, stateStartFrame);
  tft.drawRGBBitmap(0, 0, canvas->getBuffer(), SCREEN_W, SCREEN_H);
  lastBg = g_bg;
}

void pushBandFrame() {
  ContentBand b = contentBandForState(currentState);
  renderBandFrame(*band, currentState, frame, stateStartFrame, b.y);
  tft.drawRGBBitmap(0, b.y, band->getBuffer(), SCREEN_W, b.h);
}

void beginFaceScene() {
  currentScene = VIBU_SCENE_FACE;
  stateStartFrame = frame;
  frame = 0;
  lastActivityMs = millis();
  vibuFaceInvalidate();
  tft.fillScreen(VIBU_BG);
  vibuFaceRenderDirect(tft, currentState, frame, stateStartFrame);
}

// Builds the 12-hour "HH:MM" (colon blinks off -> space, once per second)
// string for the clock scene, the small "AM"/"PM" marker, and the status
// line ("NO WIFI" / "SYNCING", empty once synced).
static void computeClockDisplay(char* hhmm, size_t hhmmLen, const char** ampmOut, const char** subOut) {
  static char ampmBuf[4];
  struct tm ti;
  if (vibuTimeGetLocalTm(&ti)) {
    bool colonOn = (ti.tm_sec % 2) == 0;
    int hour12 = ti.tm_hour % 12;
    if (hour12 == 0) hour12 = 12;
    snprintf(hhmm, hhmmLen, "%02d%c%02d", hour12, colonOn ? ':' : ' ', ti.tm_min);
    snprintf(ampmBuf, sizeof(ampmBuf), "%s", ti.tm_hour < 12 ? "AM" : "PM");
  } else {
    snprintf(hhmm, hhmmLen, "--:--");
    ampmBuf[0] = 0;
  }
  *ampmOut = ampmBuf;
  *subOut = vibuTimeIsSynced() ? "" : (WiFi.isConnected() ? "SYNCING" : "NO WIFI");
}

void beginClockScene() {
  currentScene = VIBU_SCENE_CLOCK;
  lastActivityMs = millis();
  vibuClockInvalidate();
  char hhmm[6];
  const char* ampm;
  const char* sub;
  computeClockDisplay(hhmm, sizeof(hhmm), &ampm, &sub);
  vibuClockRenderDirect(tft, hhmm, ampm, sub);
}

void beginPreviewScene() {
  currentScene = VIBU_SCENE_PREVIEW;
  stateStartFrame = frame;
  frame = 0;
  lastActivityMs = millis();
  vibuPreviewInvalidate();
  vibuPreviewRenderDirect(tft, 0);
}

// Static "gallery" scene — a full-screen embedded artwork (currently the
// Mona Lisa, see vibu_gallery_image.h) framed with the same HUD chrome as
// the other scenes. Painted once; nothing needs to animate every frame.
void beginGalleryScene() {
  currentScene = VIBU_SCENE_GALLERY;
  lastActivityMs = millis();
  tft.drawRGBBitmap(0, 0, GALLERY_MONA_LISA, GALLERY_MONA_LISA_W, GALLERY_MONA_LISA_H);
  vibuDrawHudChrome(tft);
}

// Ambient "Dino Runner" scene — an auto-playing T-Rex that runs and jumps
// entirely on its own (see vibu_dino.h). No input is read from this scene.
void beginDinoScene() {
  currentScene = VIBU_SCENE_DINO;
  stateStartFrame = frame;
  frame = 0;
  lastActivityMs = millis();
  vibuDinoInvalidate();
  vibuDinoRenderDirect(tft, 0);
}

void setVibuState(VibuState state) {
  if (state != currentState) {
    currentState = state;
    stateStartFrame = frame;
    if (currentScene == VIBU_SCENE_FACE) {
      vibuFaceInvalidate();
      if (vibuFaceUsesDirectRender(currentState)) {
        vibuFaceRenderDirect(tft, currentState, frame, stateStartFrame);
      } else {
        pushFullFrame();
      }
    }
  }
}

static void onBridgeMood(VibuState state) {
  // Any bridge-driven mood (touch, double-tap love, Mac events, manual
  // /mood) counts as interaction — resets the sleepy idle timer.
  if (state != VIBU_IDLE) lastActivityMs = millis();
  if (currentScene != VIBU_SCENE_FACE) return;
  setVibuState(state);
}

// Hold-touch cycles face -> clock -> gallery -> dino -> face. From designer
// preview, returns straight to face.
static void onBridgeLongPress() {
  if (currentScene == VIBU_SCENE_FACE) {
    beginClockScene();
  } else if (currentScene == VIBU_SCENE_CLOCK) {
    beginGalleryScene();
  } else if (currentScene == VIBU_SCENE_GALLERY) {
    beginDinoScene();
  } else if (currentScene == VIBU_SCENE_DINO) {
    beginFaceScene();
  } else if (currentScene == VIBU_SCENE_PREVIEW) {
    beginFaceScene();
  }
}

// POST /scene {"scene":"clock"|"face"|"gallery"|"dino"} — same idea as
// /mood, for the Mac app / web control panel.
static void onBridgeScene(const String& name) {
  if (name.equalsIgnoreCase("clock")) {
    if (currentScene != VIBU_SCENE_CLOCK) beginClockScene();
  } else if (name.equalsIgnoreCase("face")) {
    if (currentScene != VIBU_SCENE_FACE) beginFaceScene();
  } else if (name.equalsIgnoreCase("gallery")) {
    if (currentScene != VIBU_SCENE_GALLERY) beginGalleryScene();
  } else if (name.equalsIgnoreCase("dino")) {
    if (currentScene != VIBU_SCENE_DINO) beginDinoScene();
  } else if (name.equalsIgnoreCase("preview")) {
    if (currentScene != VIBU_SCENE_PREVIEW) beginPreviewScene();
  }
}

// Designer live preview payload → switch to preview scene and paint glyph(s).
static void onBridgePreview(uint8_t rows, uint8_t cols, uint8_t fps, bool mirror, bool pair,
                            const uint16_t* framesFlat, uint8_t frameCount) {
  vibuPreviewLoad(rows, cols, fps, mirror, pair, framesFlat, frameCount);
  if (currentScene != VIBU_SCENE_PREVIEW) beginPreviewScene();
  else {
    // Already in preview — force a redraw with the new data.
    stateStartFrame = frame;
    vibuPreviewRenderDirect(tft, 0);
  }
}

// Light shake → surprised; hard shake → angry. Whichever fires most
// recently wins and owns the revert-to-idle timer.
static void onImuShake(float magnitude) {
  lastActivityMs = millis();
  if (currentScene != VIBU_SCENE_FACE) return;
  const bool hard = magnitude >= VIBU_IMU_SHAKE_HARD_G;
  const VibuState mood = hard ? VIBU_ANGRY : VIBU_SURPRISED;
  const uint32_t holdMs = hard ? 1500 : 1200;
  setVibuState(mood);
  shakeActiveMood = mood;
  shakeIdleAt = millis() + holdMs;
}

void setup() {
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);

  Serial.begin(115200);
  delay(200);

  Serial.print(F("Heap free: "));
  Serial.print(ESP.getFreeHeap());
  Serial.print(F("  PSRAM: "));
  Serial.println(ESP.getPsramSize());

  if (!vibuPlatformBegin()) {
    Serial.println(F("Vibu: NVS failed — enable Erase All Flash, then re-upload"));
  }

  // WiFi first: it needs a large contiguous chunk of internal RAM.
  vibuTimeBegin();

  vibuImuBegin(onImuShake);

  SPI.begin(TFT_SCK, TFT_MISO, TFT_MOSI, TFT_CS);
  tft.begin(40000000);
  tft.setRotation(3);
  tft.fillScreen(VIBU_BG);
  displayOk = true;

  // Framebuffers in PSRAM — clear immediately (uninit PSRAM reads as white).
  canvas = new GFXcanvas16(SCREEN_W, SCREEN_H);
  band   = new GFXcanvas16(SCREEN_W, BAND_MAX_H);

  bootCtx.memoryOk  = buffersReady();
  bootCtx.displayOk = displayOk;

  if (!buffersReady()) {
    Serial.println(F("Vibu: framebuffer allocation failed!"));
    Serial.println(F("  -> Enable PSRAM: Tools > PSRAM > OPI PSRAM"));
    tft.fillScreen(VIBU_BG);
    bootCtx.memoryOk = false;
    return;
  }

  canvas->fillScreen(VIBU_BG);
  band->fillScreen(VIBU_BG);
  vibuFaceInvalidate();

  Serial.print(F("Heap after buffers: "));
  Serial.println(ESP.getFreeHeap());

  vibuBridgeBegin(onBridgeMood, isCurrentVibuState, onBridgeLongPress, onBridgeScene, currentSceneName, onBridgePreview);
  lastDrawMs = millis();
  lastActivityMs = millis();
  pushBootFrame();
}

void loop() {
  if (!buffersReady()) return;
  vibuTimeService();
  vibuBridgeService();
  vibuImuService();
  vibuFaceSetWifiStatus(currentWifiIconStatus());

  if (vibuBridgeHttpReady() && !ipAnnounced) {
    ipAnnounced = true;
    Serial.print(F("Vibu app URL: http://"));
    Serial.print(WiFi.localIP());
    Serial.print(':');
    Serial.println(VIBU_HTTP_PORT);
    Serial.print(F("Mac .env: MAIN_VITE_ESP32_URL=http://<ip-above>:"));
    Serial.println(VIBU_HTTP_PORT);
  }

  // Shake-driven mood (surprised/angry) reverts on its own timer, but only
  // if nothing newer (another shake, a touch, a Mac event) has taken over.
  if (shakeIdleAt && (int32_t)(millis() - shakeIdleAt) >= 0) {
    shakeIdleAt = 0;
    if (currentState == shakeActiveMood) setVibuState(VIBU_IDLE);
  }

  // No interaction for a while and nothing else going on → fall asleep.
  // Only from Idle, so a manually-set mood (e.g. Sad via /mood) isn't
  // interrupted by the idle timer.
  if (currentScene == VIBU_SCENE_FACE && currentState == VIBU_IDLE &&
      (millis() - lastActivityMs) > SLEEPY_TIMEOUT_MS) {
    setVibuState(VIBU_SLEEPY);
  }

  uint32_t now = millis();
  if (now - lastDrawMs < FRAME_MS) return;
  lastDrawMs = now;

  if (currentScene == VIBU_SCENE_BOOT) {
    bootFrame++;
    pushBootFrame();
    if (vibuBootIsDone(bootFrame)) {
      beginFaceScene();
    }
    return;
  }

  if (currentScene == VIBU_SCENE_CLOCK) {
    frame++;
    char hhmm[6];
    const char* ampm;
    const char* sub;
    computeClockDisplay(hhmm, sizeof(hhmm), &ampm, &sub);
    vibuClockRenderDirect(tft, hhmm, ampm, sub);
    vibuBridgeDrawLog(tft);
    return;
  }

  if (currentScene == VIBU_SCENE_PREVIEW) {
    frame++;
    vibuPreviewRenderDirect(tft, frame - stateStartFrame);
    vibuBridgeDrawLog(tft);
    return;
  }

  if (currentScene == VIBU_SCENE_GALLERY) {
    // Static artwork — painted once in beginGalleryScene(), nothing to
    // redraw every tick (no flicker, no unnecessary SPI traffic).
    vibuBridgeDrawLog(tft);
    return;
  }

  if (currentScene == VIBU_SCENE_DINO) {
    frame++;
    vibuDinoRenderDirect(tft, frame - stateStartFrame);
    vibuBridgeDrawLog(tft);
    return;
  }

  frame++;
  vibuFaceSetTilt(vibuImuTiltOx(), vibuImuTiltOy());

  if (vibuFaceUsesDirectRender(currentState)) {
    vibuFaceRenderDirect(tft, currentState, frame, stateStartFrame);
  } else if (faceUsesBandRedraw(currentState)) {
    pushBandFrame();
  } else {
    pushFullFrame();
  }
  vibuBridgeDrawLog(tft);
}