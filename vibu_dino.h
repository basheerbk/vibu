#pragma once

// Auto-playing "Dino Runner" scene — a T-Rex silhouette that runs in place
// and jumps on its own whenever a cactus gets close, framed with the same
// amber HUD chrome as the other scenes. No touch/IMU input is read here;
// it is pure ambient animation (per the ask: "jump and move automatically").
#include <math.h>
#include "vibu_face.h"
#include "vibu_dino_sprites.h"

static const int DINO_PX          = 3;   // on-screen pixels per sprite dot
static const int DINO_FIXED_X     = 46;  // dino's fixed left edge
static const int DINO_GROUND_Y    = SCREEN_H - 50;
static const int DINO_SCROLL_SPEED = 3;   // world scroll speed, px/frame
static const int DINO_JUMP_FRAMES  = 26;  // total jump arc length, frames
static const int DINO_JUMP_HEIGHT  = 60;  // peak rise, px
static const int DINO_JUMP_TRIGGER_GAP = 70;  // auto-jump reaction distance, px
static const int DINO_MAX_OBSTACLES = 3;
static const float DINO_PI_F = 3.14159265f;

struct VibuDinoObstacle {
  int16_t x;
  uint8_t kind;   // 0 = small cactus, 1 = large cactus
  bool active;
};

static VibuDinoObstacle s_dinoObstacles[DINO_MAX_OBSTACLES];
static bool    s_dinoInit          = false;
static bool    s_dinoJumping       = false;
static int     s_dinoJumpT         = 0;
static uint32_t s_dinoScore        = 0;
static uint32_t s_dinoDisplayedScore = 0xFFFFFFFFu;
static int     s_dinoGroundScrollX = 0;
static int     s_dinoNextSpawnIn   = 0;

static bool    s_dinoPrevActive = false;
static int16_t s_dinoPrevX, s_dinoPrevY, s_dinoPrevW, s_dinoPrevH;
static bool    s_dinoPrevObsActive[DINO_MAX_OBSTACLES];
static int16_t s_dinoPrevObsX[DINO_MAX_OBSTACLES], s_dinoPrevObsY[DINO_MAX_OBSTACLES];
static int16_t s_dinoPrevObsW[DINO_MAX_OBSTACLES], s_dinoPrevObsH[DINO_MAX_OBSTACLES];

inline void vibuDinoInvalidate() {
  s_dinoInit = false;
}

// Scaled 1-bit sprite blit — each set bit becomes a `px`x`px` block.
static void vibuDinoDrawSprite(Adafruit_GFX &gfx, int x0, int y0, const uint32_t* rows,
                                int w, int h, int px, uint16_t color) {
  for (int r = 0; r < h; r++) {
    const uint32_t bits = rows[r];
    for (int c = 0; c < w; c++) {
      if (bits & (1UL << (w - 1 - c))) {
        gfx.fillRect(x0 + c * px, y0 + r * px, px, px, color);
      }
    }
  }
}

static void vibuDinoDrawGround(Adafruit_GFX &gfx, int scrollX) {
  gfx.fillRect(0, DINO_GROUND_Y, SCREEN_W, 2, VIBU_BG);
  const int period  = 9;
  const int dashLen = 5;
  const int offset  = ((scrollX % period) + period) % period;
  for (int x = -offset; x < SCREEN_W; x += period) {
    int xs = x < 0 ? 0 : x;
    int xe = x + dashLen > SCREEN_W ? SCREEN_W : x + dashLen;
    if (xe > xs) gfx.fillRect(xs, DINO_GROUND_Y, xe - xs, 2, VIBU_SOFT);
  }
}

inline void vibuDinoRenderDirect(Adafruit_GFX &gfx, uint32_t frame) {
  if (!s_dinoInit) {
    gfx.fillScreen(VIBU_BG);
    vibuDrawHudChrome(gfx);
    s_dinoJumping = false;
    s_dinoJumpT = 0;
    s_dinoScore = 0;
    s_dinoDisplayedScore = 0xFFFFFFFFu;
    s_dinoGroundScrollX = 0;
    s_dinoNextSpawnIn = 40;
    s_dinoPrevActive = false;
    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
      s_dinoObstacles[i].active = false;
      s_dinoPrevObsActive[i] = false;
    }
    s_dinoInit = true;
  }

  // ---- advance simulation one tick ----
  s_dinoGroundScrollX += DINO_SCROLL_SPEED;
  s_dinoScore++;

  s_dinoNextSpawnIn -= DINO_SCROLL_SPEED;
  if (s_dinoNextSpawnIn <= 0) {
    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
      if (!s_dinoObstacles[i].active) {
        s_dinoObstacles[i].active = true;
        s_dinoObstacles[i].kind = (random(0, 5) == 0) ? 1 : 0;  // mostly small
        s_dinoObstacles[i].x = SCREEN_W + 10;
        break;
      }
    }
    s_dinoNextSpawnIn = random(90, 220);
  }

  const int dinoRightEdge = DINO_FIXED_X + DINO_RUN_A_W * DINO_PX;
  int nearestGap = 30000;
  for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
    if (!s_dinoObstacles[i].active) continue;
    s_dinoObstacles[i].x -= DINO_SCROLL_SPEED;
    const int w = (s_dinoObstacles[i].kind == 0 ? CACTUS_SMALL_W : CACTUS_LARGE_W) * DINO_PX;
    if (s_dinoObstacles[i].x + w < 0) {
      s_dinoObstacles[i].active = false;
      continue;
    }
    const int gap = s_dinoObstacles[i].x - dinoRightEdge;
    if (gap >= 0 && gap < nearestGap) nearestGap = gap;
  }

  // Auto-jump "AI" — the whole point of this scene: react on its own.
  if (!s_dinoJumping && nearestGap < DINO_JUMP_TRIGGER_GAP) {
    s_dinoJumping = true;
    s_dinoJumpT = 0;
  }

  int dinoYOffset = 0;
  if (s_dinoJumping) {
    s_dinoJumpT++;
    const float t = (float)s_dinoJumpT / (float)DINO_JUMP_FRAMES;
    if (t >= 1.0f) {
      s_dinoJumping = false;
      s_dinoJumpT = 0;
    } else {
      dinoYOffset = (int)(DINO_JUMP_HEIGHT * sinf(DINO_PI_F * t));
    }
  }

  // ---- erase previous frame's sprites, then redraw the ground under them ----
  if (s_dinoPrevActive) gfx.fillRect(s_dinoPrevX, s_dinoPrevY, s_dinoPrevW, s_dinoPrevH, VIBU_BG);
  for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
    if (s_dinoPrevObsActive[i]) {
      gfx.fillRect(s_dinoPrevObsX[i], s_dinoPrevObsY[i], s_dinoPrevObsW[i], s_dinoPrevObsH[i], VIBU_BG);
    }
  }
  vibuDinoDrawGround(gfx, s_dinoGroundScrollX);

  // ---- obstacles ----
  for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
    if (!s_dinoObstacles[i].active) {
      s_dinoPrevObsActive[i] = false;
      continue;
    }
    const bool small = s_dinoObstacles[i].kind == 0;
    const uint32_t* rows = small ? CACTUS_SMALL : CACTUS_LARGE;
    const int w = small ? CACTUS_SMALL_W : CACTUS_LARGE_W;
    const int h = small ? CACTUS_SMALL_H : CACTUS_LARGE_H;
    const int y = DINO_GROUND_Y - h * DINO_PX;
    vibuDinoDrawSprite(gfx, s_dinoObstacles[i].x, y, rows, w, h, DINO_PX, VIBU_INK);
    s_dinoPrevObsX[i] = s_dinoObstacles[i].x;
    s_dinoPrevObsY[i] = y;
    s_dinoPrevObsW[i] = w * DINO_PX;
    s_dinoPrevObsH[i] = h * DINO_PX;
    s_dinoPrevObsActive[i] = true;
  }

  // ---- dino ----
  const uint32_t* rows;
  int w, h;
  if (s_dinoJumping) {
    rows = DINO_JUMP; w = DINO_JUMP_W; h = DINO_JUMP_H;
  } else if ((frame / 6) % 2 == 0) {
    rows = DINO_RUN_A; w = DINO_RUN_A_W; h = DINO_RUN_A_H;
  } else {
    rows = DINO_RUN_B; w = DINO_RUN_B_W; h = DINO_RUN_B_H;
  }
  const int dy = DINO_GROUND_Y - h * DINO_PX - dinoYOffset;
  vibuDinoDrawSprite(gfx, DINO_FIXED_X, dy, rows, w, h, DINO_PX, VIBU_INK);
  s_dinoPrevX = DINO_FIXED_X;
  s_dinoPrevY = dy;
  s_dinoPrevW = w * DINO_PX;
  s_dinoPrevH = h * DINO_PX;
  s_dinoPrevActive = true;

  // ---- score readout, top-right, redrawn only when the shown value changes ----
  const uint32_t scoreVal = (s_dinoScore / 6) % 100000;
  if (scoreVal != s_dinoDisplayedScore) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%05lu", (unsigned long)scoreVal);
    gfx.fillRect(SCREEN_W - 78, 12, 66, 18, VIBU_BG);
    drawTinyText(gfx, SCREEN_W - 45, 20, buf, 3, 2, VIBU_SOFT);
    s_dinoDisplayedScore = scoreVal;
  }
}
