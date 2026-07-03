#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "vibu_platform.h"
#include "vibu_scene.h"
#include "vibu_face.h"
#include "vibu_boot.h"
#include "vibu_time.h"
#include "vibu_bridge.h"

// -------------------------
// XIAO ESP32S3 Pin Mapping
// -------------------------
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
  vibuFaceInvalidate();
  tft.fillScreen(VIBU_BG);
  vibuFaceRenderDirect(tft, currentState, frame, stateStartFrame);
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
  if (currentScene != VIBU_SCENE_FACE) return;
  setVibuState(state);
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

  vibuBridgeBegin(onBridgeMood);
  lastDrawMs = millis();
  pushBootFrame();
}

void loop() {
  if (!buffersReady()) return;
  vibuTimeService();
  vibuBridgeService();

  if (vibuBridgeHttpReady() && !ipAnnounced) {
    ipAnnounced = true;
    Serial.print(F("Vibu app URL: http://"));
    Serial.println(WiFi.localIP());
    Serial.println(F("Mac .env: MAIN_VITE_ESP32_URL=http://<ip-above>"));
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

  frame++;

  if (vibuFaceUsesDirectRender(currentState)) {
    vibuFaceRenderDirect(tft, currentState, frame, stateStartFrame);
  } else if (faceUsesBandRedraw(currentState)) {
    pushBandFrame();
  } else {
    pushFullFrame();
  }
}
