#pragma once

#include <Adafruit_GFX.h>
#include "vibu_font.h"
#include "vibu_scene.h"

// -------- palette (inverted: orange field, black dots) --------
#define VIBU_BG      0xA240
#define VIBU_BG_SAD  0x8200
#define VIBU_INK     ILI9341_BLACK
#define VIBU_SOFT    0x3186

static uint16_t g_bg = VIBU_BG;

enum VibuState : uint8_t {
  VIBU_IDLE = 0,
  VIBU_HAPPY,
  VIBU_SLEEPY,
  VIBU_EXCITED,
  VIBU_CURIOUS,
  VIBU_THINKING,
  VIBU_LOVE,
  VIBU_SAD,
  VIBU_ANGRY,
  VIBU_SURPRISED,
  VIBU_STATE_COUNT
};

// -------- layout --------
static const int SCREEN_W     = 320;
static const int SCREEN_H     = 240;
static const int BEZEL_MARGIN = 16;

static const int CX      = SCREEN_W / 2;

// Dense 8×8 dot grid (pitch 5, dot size 4).
static const int DOT_PITCH  = 5;
static const int DOT_SIZE   = 4;
static const int GLYPH_COLS = 8;
static const int GLYPH_ROWS = 8;
static const int EYE_H      = GLYPH_ROWS * DOT_PITCH;

// CHECKPOINT idle-face-v1 — stable idle eyes (see CHECKPOINT.md)
static const int EYE_GAP    = 72;
static const int EYE_TOP_PAD = 30;  // clearance below top bezel
static const int EYE_Y      = BEZEL_MARGIN + EYE_TOP_PAD + EYE_H / 2;

static const int FONT_COLS = GLYPH_COLS;
static const int FONT_ROWS = 8;  // draw first 8 rows of font data

// -------- glyph engine --------

static void glyphDot(Adafruit_GFX &gfx, int px, int py, uint16_t c) {
  gfx.fillRoundRect(px - DOT_SIZE / 2, py - DOT_SIZE / 2, DOT_SIZE, DOT_SIZE, 2, c);
}

static void drawGlyph(Adafruit_GFX &gfx, int cx, int cy, const uint8_t* rows, int rowCount,
                      int cols, uint16_t c, int shiftX = 0, int shiftY = 0, int pitch = DOT_PITCH) {
  const int w  = cols * pitch;
  const int h  = rowCount * pitch;
  const int x0 = cx - w / 2 + shiftX;
  const int y0 = cy - h / 2 + shiftY;
  for (int r = 0; r < rowCount; r++) {
    uint8_t bits = rows[r];
    for (int col = 0; col < cols; col++) {
      if (bits & (1 << (cols - 1 - col))) {
        glyphDot(gfx, x0 + col * pitch + pitch / 2, y0 + r * pitch + pitch / 2, c);
      }
    }
  }
}

static int triWave(uint32_t frame, int period, int amplitude) {
  int t    = frame % period;
  int half = period / 2;
  int tri  = (t < half) ? t : (period - t);
  return map(tri, 0, half, -amplitude, amplitude);
}

static uint8_t mirrorByte(uint8_t b) {
  b = ((b & 0xF0) >> 4) | ((b & 0x0F) << 4);
  b = ((b & 0xCC) >> 2) | ((b & 0x33) << 2);
  b = ((b & 0xAA) >> 1) | ((b & 0x55) << 1);
  return b;
}

static void drawEyePair(Adafruit_GFX &gfx, int y, const uint8_t* pat, int rows,
                        uint16_t c, int ox = 0, int oy = 0, bool mirrorRight = false,
                        const uint8_t* rightPat = nullptr) {
  drawGlyph(gfx, CX - EYE_GAP + ox, y + oy, pat, rows, GLYPH_COLS, c);
  if (rightPat == nullptr) rightPat = pat;
  if (mirrorRight) {
    uint8_t mirrored[GLYPH_ROWS];
    for (int r = 0; r < rows; r++) mirrored[r] = mirrorByte(rightPat[r]);
    drawGlyph(gfx, CX + EYE_GAP + ox, y + oy, mirrored, rows, GLYPH_COLS, c);
  } else {
    drawGlyph(gfx, CX + EYE_GAP + ox, y + oy, rightPat, rows, GLYPH_COLS, c);
  }
}

static void eraseEyePair(Adafruit_GFX &gfx, int y, int rows, int ox, int oy) {
  const int w = GLYPH_COLS * DOT_PITCH + 6;
  const int h = rows * DOT_PITCH + 6;
  const int cy = y + oy;
  gfx.fillRect(CX - EYE_GAP - w / 2 + ox, cy - h / 2, w, h, g_bg);
  gfx.fillRect(CX + EYE_GAP - w / 2 + ox, cy - h / 2, w, h, g_bg);
}

// -------- idle eyes (8×8) --------

// Solid 8-dot-wide eyes (full 8×8 cell width).
static const uint8_t EYE_IDLE_OPEN[] = {
  0x00,
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
  0xFF,
  0x00,
};

static const uint8_t EYE_IDLE_CLOSED[] = {
  0x00, 0x00, 0x00,
  0xFF,
  0x00, 0x00, 0x00, 0x00,
};

// -------- typography (8×11 cell) --------

#if VIBU_FONT_DEBUG
static const int ALPHA_FRAMES_PER_LETTER = 14;
#endif

static const uint8_t* fontForChar(char ch) {
  return vibuFontGlyph(ch);
}

static void drawDotChar(Adafruit_GFX &gfx, int leftX, int topY, const uint8_t* rows, uint16_t c) {
  for (int r = 0; r < FONT_ROWS; r++) {
    uint8_t bits = rows[r];
    for (int col = 0; col < FONT_COLS; col++) {
      if (bits & (1 << (FONT_COLS - 1 - col))) {
        glyphDot(gfx, leftX + col * DOT_PITCH + DOT_PITCH / 2,
                    topY + r * DOT_PITCH + DOT_PITCH / 2, c);
      }
    }
  }
}

static void drawDotText(Adafruit_GFX &gfx, int cx, int cy, const char* text, uint16_t c) {
  const int charStep = FONT_COLS * DOT_PITCH;
  int len = 0;
  while (text[len]) len++;
  const int totalW = len * charStep;
  int x = cx - totalW / 2;
  const int y = cy - (FONT_ROWS * DOT_PITCH) / 2;

  for (int i = 0; text[i]; i++) {
    const uint8_t* rows = fontForChar(text[i]);
    if (rows) drawDotChar(gfx, x, y, rows, c);
    x += charStep;
  }
}

static int s_lastEyeOx     = 0;
static int s_lastEyeRows   = GLYPH_ROWS;
static bool s_eyesDrawn    = false;
static const uint8_t* s_lastPat = nullptr;
static uint16_t s_canvasBg = 0xFFFF;
static bool s_canvasFilled = false;
static uint16_t s_tftBg    = 0xFFFF;

inline void vibuFaceInvalidate() {
  s_canvasBg     = 0xFFFF;
  s_canvasFilled = false;
  s_tftBg        = 0xFFFF;
  s_eyesDrawn    = false;
  s_lastPat      = nullptr;
}

static void renderIdleFace(Adafruit_GFX &gfx, uint32_t localFrame, int offsetY) {
  const int blinkPeriod = 90;
  const int blinkClose  = 4;
  const bool blinking   = localFrame > 0 && (localFrame % blinkPeriod) < blinkClose;
  const uint8_t* pat    = blinking ? EYE_IDLE_CLOSED : EYE_IDLE_OPEN;
  const int rows        = GLYPH_ROWS;
  const int y           = EYE_Y - offsetY;

  if (s_eyesDrawn && pat == s_lastPat) {
    return;
  }

  if (s_eyesDrawn) {
    eraseEyePair(gfx, y, s_lastEyeRows, s_lastEyeOx, 0);
  }
  drawEyePair(gfx, y, pat, rows, VIBU_INK, 0, 0);
  s_lastEyeOx   = 0;
  s_lastEyeRows = rows;
  s_lastPat     = pat;
  s_eyesDrawn   = true;
}

static void renderFaceContent(Adafruit_GFX &gfx, VibuState state, uint32_t frame,
                               uint32_t stateStartFrame, int offsetY) {
  const uint32_t lf = frame - stateStartFrame;

#if VIBU_FONT_DEBUG
  (void)state;
  const uint8_t idx = (frame / ALPHA_FRAMES_PER_LETTER) % VIBU_ALPHABET_COUNT;
  const char ch = vibuAlphabetAt(idx);
  int bounce = 0;
  if ((frame % ALPHA_FRAMES_PER_LETTER) < 4) {
    bounce = map(frame % ALPHA_FRAMES_PER_LETTER, 0, 3, 8, 0);
  }
  const uint8_t* rows = fontForChar(ch);
  if (rows) {
    const int charW = FONT_COLS * DOT_PITCH;
    const int x = CX - charW / 2;
    const int y = SCREEN_H / 2 - (FONT_ROWS * DOT_PITCH) / 2 - offsetY + bounce;
    drawDotChar(gfx, x, y, rows, VIBU_INK);
  }
  return;
#endif

  switch (state) {
    case VIBU_IDLE:
    default:
      renderIdleFace(gfx, lf, offsetY);
      break;
  }
}

// -------- render pipeline --------

static uint16_t computeBg(VibuState state, uint32_t lf) {
  (void)lf;
  if (state == VIBU_SAD) return VIBU_BG_SAD;
  return VIBU_BG;
}

static void renderFullFrame(GFXcanvas16 &canvas, VibuState state, uint32_t frame, uint32_t stateStartFrame) {
  g_bg = computeBg(state, frame - stateStartFrame);
  if (!s_canvasFilled || g_bg != s_canvasBg) {
    canvas.fillScreen(g_bg);
    s_canvasBg     = g_bg;
    s_canvasFilled = true;
    s_eyesDrawn      = false;
  }
  renderFaceContent(canvas, state, frame, stateStartFrame, 0);
}

struct ContentBand {
  int16_t y;
  int16_t h;
};

static ContentBand contentBandForState(VibuState s) {
#if VIBU_FONT_DEBUG
  (void)s;
  return {0, SCREEN_H};
#endif
  if (s == VIBU_IDLE) {
    const int y = EYE_Y - EYE_H / 2 - 10;
    return {(int16_t)y, (int16_t)(EYE_H + 20)};
  }
  return {0, SCREEN_H};
}

static void renderBandFrame(GFXcanvas16 &band, VibuState state, uint32_t frame,
                             uint32_t stateStartFrame, int16_t bandY) {
  g_bg = computeBg(state, frame - stateStartFrame);
  band.fillScreen(g_bg);
  renderFaceContent(band, state, frame, stateStartFrame, bandY);
}

static bool faceUsesBandRedraw(VibuState state) {
  (void)state;
  return false;
}

// Idle face: paint bg once on TFT, then only erase/redraw eye pixels (no full-frame SPI push).
inline void vibuFaceRenderDirect(Adafruit_GFX &gfx, VibuState state, uint32_t frame,
                                   uint32_t stateStartFrame) {
  const uint32_t lf = frame - stateStartFrame;
  g_bg = computeBg(state, lf);
  if (g_bg != s_tftBg) {
    gfx.fillScreen(g_bg);
    s_tftBg = g_bg;
    s_eyesDrawn = false;
  }
  renderFaceContent(gfx, state, frame, stateStartFrame, 0);
}

inline bool vibuFaceUsesDirectRender(VibuState state) {
#if VIBU_FONT_DEBUG
  (void)state;
  return false;
#else
  (void)state;
  return true;
#endif
}
