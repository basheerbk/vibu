#pragma once

#include <string.h>
#include <Adafruit_GFX.h>
#include "vibu_font.h"
#include "vibu_scene.h"

// -------- palette (black field, amber-orange dots — CRT terminal style) --------
#define VIBU_BG      ILI9341_BLACK
#define VIBU_BG_SAD  0x0841  // near-black, faint gray tint — "dimmed" for Sad
#define VIBU_INK     0xA240  // warm amber-orange, same hue as the old field color
#define VIBU_SOFT    0x5120  // dim amber (~half brightness) — HUD chrome + dim states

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

// CHECKPOINT vibu-robot-v1 — desk robot + designer (see CHECKPOINT.md)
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

// -------- eye glyphs (8×8 bitmaps) --------
// Each row is one byte; bit7 = leftmost dot.  '#' = ink, '.' = empty.
// Pair on screen: left uses the array; Happy mirrors left → right for >< .

// IDLE
// ........
// ########
// ########
// ########
// ########
// ########
// ########
// ........
static const uint8_t EYE_IDLE_OPEN[] = {
  0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
};

// BLINK (all moods) — slightly thicker lid so the close reads on-device
// ........
// ........
// ........
// ########
// ########
// ........
// ........
// ........
static const uint8_t EYE_IDLE_CLOSED[] = {
  0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00,
};

// HAPPY  left = >  (right mirrored = <)  →  ><
// ##......
// .###....
// ..###...
// ...###..
// ...###..
// ..###...
// .###....
// ##......
static const uint8_t EYE_HAPPY_OPEN[] = {
  0xC0, 0x70, 0x38, 0x1C, 0x1C, 0x38, 0x70, 0xC0,
};

// THINKING  (look right / aside)
// ........
// ..######
// ..######
// ..######
// ..######
// ..######
// ..######
// ........
static const uint8_t EYE_THINKING_OPEN[] = {
  0x00, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x00,
};

// SLEEPY
// ........
// ........
// ........
// ########
// ########
// ........
// ........
// ........
static const uint8_t EYE_SLEEPY_OPEN[] = {
  0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00,
};

// SURPRISED
// ########
// ########
// ########
// ########
// ########
// ########
// ########
// ########
static const uint8_t EYE_SURPRISED_OPEN[] = {
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

// EXCITED  — normal ring ↔ full “up” pulse
// Normal (same weight as a fat curious ring):
// ..####..
// ########
// ########
// ###..###
// ###..###
// ########
// ########
// ..####..
static const uint8_t EYE_EXCITED_OPEN[] = {
  0x3C, 0xFF, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF, 0x3C,
};
// Up (fully filled):
// ########
// ########
// ########
// ########
// ########
// ########
// ########
// ########
static const uint8_t EYE_EXCITED_UP[] = {
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

// CURIOUS  — zoom-in / zoom-out pulse (two-frame animation)
// Zoom IN (smaller ring with hollow center) — also the exported EYE_CURIOUS_OPEN:
// ........
// ..####..
// .######.
// .##..##.
// .##..##.
// .######.
// ..####..
// ........
static const uint8_t EYE_CURIOUS_OPEN[] = {
  0x00, 0x3C, 0x7E, 0x66, 0x66, 0x7E, 0x3C, 0x00,
};
// Zoom OUT (fatter ring):
// ..####..
// ########
// ########
// ###..###
// ###..###
// ########
// ########
// ..####..
static const uint8_t EYE_CURIOUS_OUT[] = {
  0x3C, 0xFF, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF, 0x3C,
};

// LOVE  (heart-ish)
// .##..##.
// ########
// ########
// ########
// .######.
// ..####..
// ...##...
// ........
static const uint8_t EYE_LOVE_OPEN[] = {
  0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00,
};

// SAD  (droop / lower weight)
// ........
// ........
// ########
// ########
// ########
// ########
// ........
// ........
static const uint8_t EYE_SAD_OPEN[] = {
  0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00,
};

// ANGRY  (inward slash \ for left; mirror → /  =  >< brow angry)
// ......##
// ....###.
// ...###..
// ..###...
// .###....
// ###.....
// ##......
// ........
static const uint8_t EYE_ANGRY_OPEN[] = {
  0x03, 0x0E, 0x1C, 0x38, 0x70, 0xE0, 0xC0, 0x00,
};

static const uint8_t* eyeOpenPattern(VibuState state) {
  switch (state) {
    case VIBU_HAPPY:     return EYE_HAPPY_OPEN;
    case VIBU_THINKING:  return EYE_THINKING_OPEN;
    case VIBU_SLEEPY:    return EYE_SLEEPY_OPEN;
    case VIBU_SURPRISED: return EYE_SURPRISED_OPEN;
    case VIBU_EXCITED:   return EYE_EXCITED_OPEN;
    case VIBU_CURIOUS:   return EYE_CURIOUS_OPEN;
    case VIBU_LOVE:      return EYE_LOVE_OPEN;
    case VIBU_SAD:       return EYE_SAD_OPEN;
    case VIBU_ANGRY:     return EYE_ANGRY_OPEN;
    default:             return EYE_IDLE_OPEN;
  }
}

static bool eyeUsesMirror(VibuState state) {
  return state == VIBU_HAPPY || state == VIBU_ANGRY;
}

// -------- sleepy "Zzz" (small, separate dot grid from the main glyphs) --------
static const uint8_t ZZZ_BIG[]   = { 0x1F, 0x02, 0x04, 0x08, 0x1F };  // 5×5 Z
static const uint8_t ZZZ_MED[]   = { 0x0F, 0x02, 0x04, 0x0F };        // 4×4 Z
static const uint8_t ZZZ_SMALL[] = { 0x07, 0x02, 0x07 };              // 3×3 z

static const int ZZZ_PITCH   = 3;
static const int ZZZ_DOT     = 2;
static const int ZZZ_BASE_DX = 18;  // right of the right eye's center
static const int ZZZ_BOX_W   = 40;
static const int ZZZ_BOX_H   = 52;

static void zzzDot(Adafruit_GFX &gfx, int px, int py, uint16_t c) {
  // NOTE: fillRoundRect(..., 2, 2, 1, ...) draws nothing on this GFX version
  // (radius math degenerates for a 2px square) — plain fillRect instead.
  gfx.fillRect(px - ZZZ_DOT / 2, py - ZZZ_DOT / 2, ZZZ_DOT, ZZZ_DOT, c);
}

static void drawZzzGlyph(Adafruit_GFX &gfx, int x0, int y0, const uint8_t* rows, int rowCount, int cols, uint16_t c) {
  for (int r = 0; r < rowCount; r++) {
    uint8_t bits = rows[r];
    for (int col = 0; col < cols; col++) {
      if (bits & (1 << (cols - 1 - col))) {
        zzzDot(gfx, x0 + col * ZZZ_PITCH + ZZZ_PITCH / 2, y0 + r * ZZZ_PITCH + ZZZ_PITCH / 2, c);
      }
    }
  }
}

// Diagonal "zzZ" trail: small z nearest the eye, growing into a big Z as it
// climbs up-right — matches the classic comic-strip sleep notation.
static void drawSleepZzz(Adafruit_GFX &gfx, int eyeY) {
  const int baseX = CX + EYE_GAP + ZZZ_BASE_DX;
  const int baseY = eyeY - EYE_H / 2 - 2;
  drawZzzGlyph(gfx, baseX,      baseY,      ZZZ_SMALL, 3, 3, VIBU_INK);
  drawZzzGlyph(gfx, baseX + 8,  baseY - 10, ZZZ_MED,   4, 4, VIBU_INK);
  drawZzzGlyph(gfx, baseX + 14, baseY - 22, ZZZ_BIG,   5, 5, VIBU_INK);
}

static void eraseSleepZzz(Adafruit_GFX &gfx, int eyeY) {
  const int baseX = CX + EYE_GAP + ZZZ_BASE_DX;
  const int baseY = eyeY - EYE_H / 2 - 2;
  gfx.fillRect(baseX - 4, baseY - 28, ZZZ_BOX_W, ZZZ_BOX_H, g_bg);
}

// -------- retro-futuristic HUD chrome (corner brackets + scanlines) --------
// A viewfinder-style frame kept strictly inside the bezel margin so it
// never overlaps the eyes, zzZ trail, or clock digits — drawn once per
// background fill, not per animation frame, so it costs almost nothing.
static const int HUD_MARGIN  = 6;
static const int HUD_ARM_LEN = 12;
static const int HUD_THICK   = 2;
// Fixed faint amber glow for the scanline texture — independent of the
// current mood background (darkening an already-black field would be
// invisible, so this is a small fixed step up from black instead).
static const uint16_t HUD_SCAN_COLOR = 0x2080;

static void drawHudCorner(Adafruit_GFX &gfx, int x, int y, int dirX, int dirY, uint16_t c) {
  const int hx = (dirX > 0) ? x : (x - HUD_ARM_LEN + HUD_THICK);
  const int hy = (dirY > 0) ? y : (y - HUD_THICK);
  gfx.fillRect(hx, hy, HUD_ARM_LEN, HUD_THICK, c);
  const int vx = (dirX > 0) ? x : (x - HUD_THICK);
  const int vy = (dirY > 0) ? y : (y - HUD_ARM_LEN + HUD_THICK);
  gfx.fillRect(vx, vy, HUD_THICK, HUD_ARM_LEN, c);
}

// Four corner brackets + faint amber scanline bands along the top/bottom
// edges — cassette-terminal framing that reads as "device chrome" rather
// than part of Vibu's face.
static void vibuDrawHudChrome(Adafruit_GFX &gfx) {
  drawHudCorner(gfx, HUD_MARGIN,            HUD_MARGIN,            +1, +1, VIBU_SOFT);
  drawHudCorner(gfx, SCREEN_W - HUD_MARGIN, HUD_MARGIN,            -1, +1, VIBU_SOFT);
  drawHudCorner(gfx, HUD_MARGIN,            SCREEN_H - HUD_MARGIN, +1, -1, VIBU_SOFT);
  drawHudCorner(gfx, SCREEN_W - HUD_MARGIN, SCREEN_H - HUD_MARGIN, -1, -1, VIBU_SOFT);

  for (int y = 1; y < 10; y += 3) {
    gfx.drawFastHLine(0, y, SCREEN_W, HUD_SCAN_COLOR);
    gfx.drawFastHLine(0, SCREEN_H - 1 - y, SCREEN_W, HUD_SCAN_COLOR);
  }
}

// -------- HUD: WiFi status icon (top-left, Face scene only) --------
// Kept on the opposite side of the screen from the zzZ trail (which grows
// up-right from the right eye) so the two never fight over the same pixels.
enum VibuWifiIcon : uint8_t {
  VIBU_WIFI_OFFLINE = 0,
  VIBU_WIFI_CONNECTING,
  VIBU_WIFI_CONNECTED,
  VIBU_WIFI_SYNCED,
};

static const int WIFI_ICON_X   = BEZEL_MARGIN + 2;
static const int WIFI_ICON_Y   = BEZEL_MARGIN + 8;
static const int WIFI_BAR_W    = 4;
static const int WIFI_BAR_GAP  = 3;
static const int WIFI_BAR_MAXH = 12;
static const int WIFI_ICON_W   = 3 * WIFI_BAR_W + 2 * WIFI_BAR_GAP;
static const int WIFI_ICON_H   = WIFI_BAR_MAXH + 6;

static uint8_t s_wifiStatus     = 255;  // 255 = unknown, nothing drawn yet
static uint8_t s_wifiDrawnBlink = 255;

// Called from the main sketch every loop() with the current connection
// state; the actual (cheap, change-only) redraw happens in renderWifiIcon.
inline void vibuFaceSetWifiStatus(uint8_t status) {
  s_wifiStatus = status;
}

inline void vibuWifiIconInvalidate() {
  s_wifiDrawnBlink = 255;
}

static void renderWifiIcon(Adafruit_GFX &gfx, uint32_t frame) {
  if (s_wifiStatus == 255) return;
  const bool connecting = (s_wifiStatus == VIBU_WIFI_CONNECTING);
  const bool blinkOn    = !connecting || ((frame / 6) % 2) == 0;
  const uint8_t blinkKey = (uint8_t)((s_wifiStatus << 1) | (blinkOn ? 1 : 0));
  if (blinkKey == s_wifiDrawnBlink) return;
  s_wifiDrawnBlink = blinkKey;

  gfx.fillRect(WIFI_ICON_X - 2, WIFI_ICON_Y - 6, WIFI_ICON_W + 4, WIFI_ICON_H, g_bg);

  if (s_wifiStatus == VIBU_WIFI_OFFLINE) {
    // Dim "no signal" dash instead of bars.
    gfx.fillRect(WIFI_ICON_X, WIFI_ICON_Y + WIFI_BAR_MAXH - 2, WIFI_ICON_W, 2, VIBU_SOFT);
    return;
  }

  const int bars = connecting ? 1 : (s_wifiStatus == VIBU_WIFI_CONNECTED ? 2 : 3);
  for (int i = 0; i < 3; i++) {
    const int h = WIFI_BAR_MAXH * (i + 1) / 3;
    const int x = WIFI_ICON_X + i * (WIFI_BAR_W + WIFI_BAR_GAP);
    const int y = WIFI_ICON_Y + (WIFI_BAR_MAXH - h);
    const bool active = i < bars;
    uint16_t c = VIBU_SOFT;
    if (active) c = (connecting && !blinkOn) ? VIBU_SOFT : VIBU_INK;
    gfx.fillRect(x, y, WIFI_BAR_W, h, c);
  }

  if (s_wifiStatus == VIBU_WIFI_SYNCED) {
    // Small sync tick above the bars — "locked on" to NTP.
    gfx.fillRect(WIFI_ICON_X + WIFI_ICON_W / 2 - 1, WIFI_ICON_Y - 5, 2, 2, VIBU_INK);
  }
}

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

// -------- clock scene (big digits, dot-matrix style) --------
// Uses the full 11-row glyph height (FONT_ROWS above only takes the top 8
// rows, which clips digit/letter baselines — fine for the small eye-area
// text but not crisp enough for a standalone clock face).
//
// Each "lit" cell of the digit bitmap is rendered as a small NxN cluster of
// tiny dots (see drawClockGlyph) rather than one big blob — a smaller
// overall footprint with a much denser, more matrix-like texture.
static const int CLOCK_PITCH  = 6;
static const int CLOCK_ROWS   = 11;
static const int CLOCK_DCOLS  = 8;  // digit cell width, in dot columns
static const int CLOCK_CCOLS  = 3;  // colon cell width, in dot columns
static const int CLOCK_Y0     = 64;

static const int CLOCK_SUB_N    = 2;  // sub-dots per axis, per lit cell
static const int CLOCK_SUB_STEP = 3;  // spacing between sub-dots
static const int CLOCK_SUB_SIZE = 2;  // sub-dot size

static const int CLOCK_TOTAL_W = (4 * CLOCK_DCOLS + CLOCK_CCOLS) * CLOCK_PITCH;
static const int CLOCK_X_START = CX - CLOCK_TOTAL_W / 2;
// Left-edge x of each of the 5 cells: H H : M M
static const int CLOCK_CELL_X[5] = {
  CLOCK_X_START,
  CLOCK_X_START + CLOCK_DCOLS * CLOCK_PITCH,
  CLOCK_X_START + 2 * CLOCK_DCOLS * CLOCK_PITCH,
  CLOCK_X_START + 2 * CLOCK_DCOLS * CLOCK_PITCH + CLOCK_CCOLS * CLOCK_PITCH,
  CLOCK_X_START + 3 * CLOCK_DCOLS * CLOCK_PITCH + CLOCK_CCOLS * CLOCK_PITCH,
};

static int clockCellCols(int idx) { return idx == 2 ? CLOCK_CCOLS : CLOCK_DCOLS; }

static const uint8_t* clockGlyphFor(char ch) {
  if (ch == ':') return vibuFontColon();
  return vibuFontDigit(ch);  // nullptr (blank) for space or anything else
}

static void drawClockGlyph(Adafruit_GFX &gfx, int x0, int y0, const uint8_t* rows, int cols, uint16_t c) {
  if (!rows) return;
  for (int r = 0; r < CLOCK_ROWS; r++) {
    uint8_t bits = rows[r];
    for (int col = 0; col < cols; col++) {
      if (!(bits & (1 << (cols - 1 - col)))) continue;
      const int cellX = x0 + col * CLOCK_PITCH;
      const int cellY = y0 + r * CLOCK_PITCH;
      // Plain fillRect: fillRoundRect(..., 2, 2, 1, ...) draws nothing on
      // this GFX version for a square this small (radius math degenerates).
      for (int sy = 0; sy < CLOCK_SUB_N; sy++) {
        for (int sx = 0; sx < CLOCK_SUB_N; sx++) {
          gfx.fillRect(cellX + sx * CLOCK_SUB_STEP, cellY + sy * CLOCK_SUB_STEP,
                       CLOCK_SUB_SIZE, CLOCK_SUB_SIZE, c);
        }
      }
    }
  }
}

// Tiny text (full 11-row glyphs at a small pitch) — used for both the
// status line under the clock and the small AM/PM marker. Independent of
// the FONT_ROWS(8) eye-text path so nothing gets clipped.
static void drawTinyGlyph(Adafruit_GFX &gfx, int x0, int y0, const uint8_t* rows, int pitch, int dot, uint16_t c) {
  if (!rows) return;
  const int cols = 8;
  for (int r = 0; r < 11; r++) {
    uint8_t bits = rows[r];
    for (int col = 0; col < cols; col++) {
      if (bits & (1 << (cols - 1 - col))) {
        // Plain fillRect: fillRoundRect(..., 2, 2, 1, ...) draws nothing on
        // this GFX version for a square this small (radius math degenerates).
        gfx.fillRect(x0 + col * pitch, y0 + r * pitch, dot, dot, c);
      }
    }
  }
}

static void drawTinyText(Adafruit_GFX &gfx, int cx, int cy, const char* text, int pitch, int dot, uint16_t c) {
  const int charStep = 8 * pitch;
  int len = 0;
  while (text[len]) len++;
  int x = cx - (len * charStep) / 2;
  const int y0 = cy - (11 * pitch) / 2;
  for (int i = 0; text[i]; i++) {
    drawTinyGlyph(gfx, x, y0, fontForChar(text[i]), pitch, dot, c);
    x += charStep;
  }
}

// Small AM/PM marker, centered just under the clock — classic digital-clock
// placement, always shown once the time is known. Kept noticeably tinier
// than the clock digits so it reads as a caption, not a co-equal element.
static const int CLOCK_AMPM_PITCH = 2;
static const int CLOCK_AMPM_DOT   = 1;
static const int CLOCK_AMPM_Y     = CLOCK_Y0 + CLOCK_ROWS * CLOCK_PITCH + 14;
static const int CLOCK_AMPM_X     = CX;

// Status line further below (e.g. "NO WIFI" / "SYNCING") — clear of the
// AM/PM marker above it.
static const int CLOCK_SUB_PITCH = 3;
static const int CLOCK_SUB_DOT   = 2;
static const int CLOCK_SUB_Y     = CLOCK_AMPM_Y + 26;

static uint16_t s_clockBg       = 0xFFFF;
static char s_clockChars[5]     = {0, 0, 0, 0, 0};
static char s_clockSub[24]      = {0};
static bool s_clockSubInit      = false;
static char s_clockAmPm[4]      = {0};
static bool s_clockAmPmInit     = false;

// Reset so the next render fully repaints (call when entering the scene).
inline void vibuClockInvalidate() {
  s_clockBg = 0xFFFF;
  for (int i = 0; i < 5; i++) s_clockChars[i] = 0;
  s_clockSub[0]    = 0;
  s_clockSubInit   = false;
  s_clockAmPm[0]   = 0;
  s_clockAmPmInit  = false;
}

// hhmm must be exactly "HH:MM" (use ' ' instead of ':' to blink the colon
// off). ampm is "AM"/"PM"/"" (hidden if empty). subtext may be "" / nullptr
// to hide the status line. Only the cells that actually changed are erased
// + redrawn, so a steady clock produces no SPI traffic between changes.
inline void vibuClockRenderDirect(Adafruit_GFX &gfx, const char* hhmm, const char* ampm, const char* subtext) {
  const uint16_t bg = VIBU_BG;
  if (bg != s_clockBg) {
    gfx.fillScreen(bg);
    s_clockBg = bg;
    for (int i = 0; i < 5; i++) s_clockChars[i] = 0;
    s_clockSubInit  = false;
    s_clockAmPmInit = false;
    vibuDrawHudChrome(gfx);
  }

  const int h = CLOCK_ROWS * CLOCK_PITCH;
  for (int i = 0; i < 5 && hhmm[i]; i++) {
    const char ch = hhmm[i];
    if (ch == s_clockChars[i]) continue;
    const int cols = clockCellCols(i);
    const int w    = cols * CLOCK_PITCH;
    gfx.fillRect(CLOCK_CELL_X[i], CLOCK_Y0, w, h, bg);
    drawClockGlyph(gfx, CLOCK_CELL_X[i], CLOCK_Y0, clockGlyphFor(ch), cols, VIBU_INK);
    s_clockChars[i] = ch;
  }

  if (!ampm) ampm = "";
  if (!s_clockAmPmInit || strcmp(ampm, s_clockAmPm) != 0) {
    gfx.fillRect(CLOCK_AMPM_X - 18, CLOCK_AMPM_Y - 12, 36, 24, bg);
    if (ampm[0]) drawTinyText(gfx, CLOCK_AMPM_X, CLOCK_AMPM_Y, ampm, CLOCK_AMPM_PITCH, CLOCK_AMPM_DOT, VIBU_INK);
    strncpy(s_clockAmPm, ampm, sizeof(s_clockAmPm) - 1);
    s_clockAmPm[sizeof(s_clockAmPm) - 1] = 0;
    s_clockAmPmInit = true;
  }

  if (!subtext) subtext = "";
  if (!s_clockSubInit || strcmp(subtext, s_clockSub) != 0) {
    gfx.fillRect(0, CLOCK_SUB_Y - 14, SCREEN_W, 28, bg);
    if (subtext[0]) drawTinyText(gfx, CX, CLOCK_SUB_Y, subtext, CLOCK_SUB_PITCH, CLOCK_SUB_DOT, VIBU_INK);
    strncpy(s_clockSub, subtext, sizeof(s_clockSub) - 1);
    s_clockSub[sizeof(s_clockSub) - 1] = 0;
    s_clockSubInit = true;
  }
}

static int s_lastEyeOx     = 0;
static int s_lastEyeOy     = 0;
static int s_lastEyeRows   = GLYPH_ROWS;
static bool s_eyesDrawn    = false;
static const uint8_t* s_lastPat = nullptr;
static uint16_t s_canvasBg = 0xFFFF;
static bool s_canvasFilled = false;
static uint16_t s_tftBg    = 0xFFFF;
static int8_t s_tiltOx     = 0;
static int8_t s_tiltOy     = 0;
static bool s_zzzDrawn     = false;
static int s_zzzY          = 0;

inline void vibuFaceInvalidate() {
  s_canvasBg     = 0xFFFF;
  s_canvasFilled = false;
  s_tftBg        = 0xFFFF;
  s_eyesDrawn    = false;
  s_lastPat      = nullptr;
  vibuWifiIconInvalidate();
}

// IMU / external look offset (pixels). Redraws only when value changes.
inline void vibuFaceSetTilt(int8_t ox, int8_t oy) {
  if (ox == s_tiltOx && oy == s_tiltOy) return;
  s_tiltOx = ox;
  s_tiltOy = oy;
}

static void renderEyesFace(Adafruit_GFX &gfx, VibuState state, uint32_t localFrame, int offsetY) {
  int blinkPeriod = 90;
  int blinkClose  = 4;
  if (state == VIBU_SLEEPY) {
    blinkPeriod = 140;
    blinkClose  = 8;
  }

  // Quick close-then-open "reconfiguring" blink whenever a mood/scene is
  // freshly entered (localFrame resets to 0 on every transition) — reads
  // as the eyes booting into the new expression instead of hard-cutting.
  const bool transitionBlink = localFrame < 3;
  const bool periodicBlink   = localFrame > 0 && (localFrame % blinkPeriod) < blinkClose;
  const bool blinking = transitionBlink || periodicBlink;
  const uint8_t* open = eyeOpenPattern(state);
  // Curious: pulse zoom-in (OPEN) ↔ zoom-out.
  // Excited: pulse normal ring (OPEN) ↔ full “up”.
  // Hold each phase ~12 frames (~840ms at 70ms/frame).
  if (!blinking && state == VIBU_CURIOUS) {
    const uint32_t phase = (localFrame / 12) % 2;
    open = (phase == 0) ? EYE_CURIOUS_OPEN : EYE_CURIOUS_OUT;
  } else if (!blinking && state == VIBU_EXCITED) {
    const uint32_t phase = (localFrame / 12) % 2;
    open = (phase == 0) ? EYE_EXCITED_OPEN : EYE_EXCITED_UP;
  }
  const uint8_t* pat  = blinking ? EYE_IDLE_CLOSED : open;
  const int rows      = GLYPH_ROWS;
  const int y         = EYE_Y - offsetY;

  // Sleepy "Zzz" — drawn once on entering the mood, erased once on leaving it.
  // Kept independent of the blink/eye redraw path below so it never flickers.
  if (state == VIBU_SLEEPY) {
    if (!s_zzzDrawn) {
      drawSleepZzz(gfx, y);
      s_zzzDrawn = true;
      s_zzzY = y;
    }
  } else if (s_zzzDrawn) {
    eraseSleepZzz(gfx, s_zzzY);
    s_zzzDrawn = false;
  }

  int ox = 0;
  int oy = 0;
  if (!blinking) {
    if (state == VIBU_SURPRISED) {
      ox = 0;
      oy = 0;
    } else {
      ox = (int)s_tiltOx;
      oy = (int)s_tiltOy;
      if (state == VIBU_THINKING) ox += 2;  // look aside
      if (state == VIBU_IDLE) oy += triWave(localFrame, 200, 1);  // slow idle "breathing" drift
    }
  }

  if (s_eyesDrawn && pat == s_lastPat && ox == s_lastEyeOx && oy == s_lastEyeOy) {
    return;
  }

  if (s_eyesDrawn) {
    eraseEyePair(gfx, y, s_lastEyeRows, s_lastEyeOx, s_lastEyeOy);
  }
  const bool mirror = !blinking && eyeUsesMirror(state);
  drawEyePair(gfx, y, pat, rows, VIBU_INK, ox, oy, mirror);
  s_lastEyeOx   = ox;
  s_lastEyeOy   = oy;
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
    case VIBU_HAPPY:
    case VIBU_THINKING:
    case VIBU_SLEEPY:
    case VIBU_SURPRISED:
    case VIBU_EXCITED:
    case VIBU_CURIOUS:
    case VIBU_LOVE:
    case VIBU_SAD:
    case VIBU_ANGRY:
    case VIBU_IDLE:
    default:
      renderEyesFace(gfx, state, lf, offsetY);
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
    vibuDrawHudChrome(gfx);
    vibuWifiIconInvalidate();
  }
  renderFaceContent(gfx, state, frame, stateStartFrame, 0);
  renderWifiIcon(gfx, frame);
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

// -------- live designer preview (POST /preview) --------
#ifndef VIBU_PREVIEW_MAX_ROWS
#define VIBU_PREVIEW_MAX_ROWS 32
#endif
#ifndef VIBU_PREVIEW_MAX_COLS
#define VIBU_PREVIEW_MAX_COLS 16
#endif
#ifndef VIBU_PREVIEW_MAX_FRAMES
#define VIBU_PREVIEW_MAX_FRAMES 16
#endif

static uint16_t s_previewBuf[VIBU_PREVIEW_MAX_FRAMES][VIBU_PREVIEW_MAX_ROWS];
static uint8_t  s_previewRows = 8;
static uint8_t  s_previewCols = 8;
static uint8_t  s_previewFrameCount = 1;
static uint8_t  s_previewFps = 6;
static bool     s_previewMirror = false;
static bool     s_previewPair = true;
static bool     s_previewDirty = true;
static uint8_t  s_previewShown = 255;
static uint16_t s_previewBg = 0xFFFF;

inline void vibuPreviewInvalidate() {
  s_previewDirty = true;
  s_previewShown = 255;
  s_previewBg = 0xFFFF;
}

// framesFlat = frameCount * rows consecutive row masks (MSB = left).
inline void vibuPreviewLoad(uint8_t rows, uint8_t cols, uint8_t fps, bool mirror, bool pair,
                              const uint16_t* framesFlat, uint8_t frameCount) {
  if (!framesFlat || frameCount == 0) return;
  if (rows < 1) rows = 1;
  if (cols < 1) cols = 1;
  if (rows > VIBU_PREVIEW_MAX_ROWS) rows = VIBU_PREVIEW_MAX_ROWS;
  if (cols > VIBU_PREVIEW_MAX_COLS) cols = VIBU_PREVIEW_MAX_COLS;
  if (frameCount > VIBU_PREVIEW_MAX_FRAMES) frameCount = VIBU_PREVIEW_MAX_FRAMES;
  if (fps < 1) fps = 1;
  if (fps > 30) fps = 30;

  s_previewRows = rows;
  s_previewCols = cols;
  s_previewFps = fps;
  s_previewMirror = mirror;
  // Eye-pair layout only when the glyph fits the eye cell.
  s_previewPair = pair && cols <= 8 && rows <= 11;
  s_previewFrameCount = frameCount;

  const uint16_t mask = (cols >= 16) ? 0xFFFF : (uint16_t)((1u << cols) - 1u);
  for (uint8_t f = 0; f < frameCount; f++) {
    for (uint8_t r = 0; r < rows; r++) {
      s_previewBuf[f][r] = framesFlat[f * rows + r] & mask;
    }
    for (uint8_t r = rows; r < VIBU_PREVIEW_MAX_ROWS; r++) s_previewBuf[f][r] = 0;
  }
  vibuPreviewInvalidate();
}

static void drawPreviewGlyphAt(Adafruit_GFX &gfx, int cx, int cy, const uint16_t* rows,
                                int rowCount, int cols, int pitch, int dot, uint16_t c, bool mirror) {
  const int w = cols * pitch;
  const int h = rowCount * pitch;
  const int x0 = cx - w / 2;
  const int y0 = cy - h / 2;
  for (int r = 0; r < rowCount; r++) {
    uint16_t bits = rows[r];
    if (mirror) {
      uint16_t rev = 0;
      for (int col = 0; col < cols; col++) {
        if (bits & (1u << (cols - 1 - col))) rev |= (1u << col);
      }
      bits = rev;
    }
    for (int col = 0; col < cols; col++) {
      if (!(bits & (1u << (cols - 1 - col)))) continue;
      const int px = x0 + col * pitch + pitch / 2;
      const int py = y0 + r * pitch + pitch / 2;
      // Avoid tiny fillRoundRect(radius) degenerate cases — plain fillRect.
      gfx.fillRect(px - dot / 2, py - dot / 2, dot, dot, c);
    }
  }
}

inline void vibuPreviewRenderDirect(Adafruit_GFX &gfx, uint32_t localFrame) {
  g_bg = VIBU_BG;
  if (s_previewBg != g_bg) {
    gfx.fillScreen(g_bg);
    s_previewBg = g_bg;
    s_previewShown = 255;
  }

  uint8_t idx = 0;
  if (s_previewFrameCount > 1) {
    const uint32_t periodMs = 1000UL / (uint32_t)s_previewFps;
    // localFrame advances every ~70ms (main FRAME_MS); convert to preview frames.
    const uint32_t ms = localFrame * 70UL;
    idx = (uint8_t)((ms / periodMs) % s_previewFrameCount);
  }

  if (!s_previewDirty && idx == s_previewShown) return;

  // Fit pitch so the glyph (or eye pair) stays on-screen.
  int pitch = DOT_PITCH;
  int dot = DOT_SIZE;
  if (s_previewPair) {
    while ((s_previewCols * pitch + 2 * EYE_GAP + pitch) > (SCREEN_W - 24) && pitch > 3) {
      pitch--;
      dot = (pitch > 3) ? (pitch - 1) : 2;
    }
  } else {
    while ((s_previewCols * pitch > SCREEN_W - 24 || s_previewRows * pitch > SCREEN_H - 24) && pitch > 3) {
      pitch--;
      dot = (pitch > 3) ? (pitch - 1) : 2;
    }
  }

  const int cy = SCREEN_H / 2;
  // Clear previous content area (full center band) then redraw.
  gfx.fillRect(0, 0, SCREEN_W, SCREEN_H, g_bg);

  const uint16_t* pat = s_previewBuf[idx];
  if (s_previewPair) {
    drawPreviewGlyphAt(gfx, CX - EYE_GAP, cy, pat, s_previewRows, s_previewCols, pitch, dot, VIBU_INK, false);
    drawPreviewGlyphAt(gfx, CX + EYE_GAP, cy, pat, s_previewRows, s_previewCols, pitch, dot, VIBU_INK, s_previewMirror);
  } else {
    drawPreviewGlyphAt(gfx, CX, cy, pat, s_previewRows, s_previewCols, pitch, dot, VIBU_INK, s_previewMirror);
  }

  s_previewShown = idx;
  s_previewDirty = false;
}
