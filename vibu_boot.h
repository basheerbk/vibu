#pragma once

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <string.h>
#include "vibu_time.h"

#ifndef VIBU_BG
#define VIBU_BG   0xA240
#define VIBU_INK  ILI9341_BLACK
#define VIBU_SOFT 0x3186
#endif

#ifndef VIBU_BOOT_AUDIO_ONLINE
#define VIBU_BOOT_AUDIO_ONLINE 1
#endif
#ifndef VIBU_BOOT_SERVO_ONLINE
#define VIBU_BOOT_SERVO_ONLINE 1
#endif

static const int BOOT_TEXT_X      = 8;
static const int BOOT_TEXT_Y      = 10;
static const int BOOT_LINE_H      = 12;
static const int BOOT_FRAMES_LINE = 9;
static const int BOOT_HOLD_FRAMES = 50;

struct VibuBootContext {
  bool memoryOk;
  bool displayOk;
};

static const char* vibuBootWifiStatus() {
  return vibuWifiBootStatus();
}

static void vibuBootFormatStatus(char* buf, size_t len, const char* label, const char* value) {
  if (!buf || len == 0) return;
  const int totalCols = 28;
  int labelLen = (int)strlen(label);
  int valueLen = (int)strlen(value);
  int dots = totalCols - labelLen - valueLen;
  if (dots < 4) dots = 4;

  size_t pos = 0;
  for (int i = 0; label[i] && pos + 1 < len; i++) buf[pos++] = label[i];
  for (int i = 0; i < dots && pos + 1 < len; i++) buf[pos++] = '.';
  for (int i = 0; value[i] && pos + 1 < len; i++) buf[pos++] = value[i];
  buf[pos] = '\0';
}

static int vibuBootLineCount() {
  return 18;
}

static bool vibuBootIsDone(uint32_t bootFrame) {
  return bootFrame >= (uint32_t)(vibuBootLineCount() * BOOT_FRAMES_LINE + BOOT_HOLD_FRAMES);
}

static void vibuBootDrawLine(Adafruit_GFX &gfx, int row, const char* text, uint16_t color) {
  gfx.setCursor(BOOT_TEXT_X, BOOT_TEXT_Y + row * BOOT_LINE_H);
  gfx.setTextColor(color);
  gfx.setTextSize(1);
  gfx.print(text);
}

static void vibuBootGetLine(int index, const VibuBootContext& ctx, char* buf, size_t len,
                            uint32_t bootFrame, int currentLine) {
  if (!buf || len == 0) return;
  buf[0] = '\0';

  const bool animate = (index == currentLine) && (index >= 10 && index <= 12);

  switch (index) {
    case 0:  snprintf(buf, len, "BOOTROM v2.4"); break;
    case 1:  buf[0] = '\0'; break;
    case 2:  vibuBootFormatStatus(buf, len, "Power", "OK"); break;
    case 3:  vibuBootFormatStatus(buf, len, "CPU", "ESP32-S3"); break;
    case 4:  vibuBootFormatStatus(buf, len, "Memory", ctx.memoryOk ? "OK" : "FAIL"); break;
    case 5:  vibuBootFormatStatus(buf, len, "Display", ctx.displayOk ? "ONLINE" : "FAIL"); break;
    case 6:  vibuBootFormatStatus(buf, len, "Audio", VIBU_BOOT_AUDIO_ONLINE ? "ONLINE" : "OFFLINE"); break;
    case 7:  vibuBootFormatStatus(buf, len, "Servo", VIBU_BOOT_SERVO_ONLINE ? "ONLINE" : "OFFLINE"); break;
    case 8:  vibuBootFormatStatus(buf, len, "Wi-Fi", vibuBootWifiStatus()); break;
    case 9:  buf[0] = '\0'; break;
    case 10:
      if (animate) {
        int phase = (bootFrame / 4) % 4;
        snprintf(buf, len, "Loading %.*s", phase + 1, "...");
      } else {
        snprintf(buf, len, "Loading ...");
      }
      break;
    case 11:
      if (animate) {
        int phase = (bootFrame / 4) % 4;
        snprintf(buf, len, "Initializing AI %.*s", phase + 1, "...");
      } else {
        snprintf(buf, len, "Initializing AI...");
      }
      break;
    case 12:
      if (animate) {
        int phase = (bootFrame / 4) % 4;
        snprintf(buf, len, "Starting Services %.*s", phase + 1, "...");
      } else {
        snprintf(buf, len, "Starting Services...");
      }
      break;
    case 13: buf[0] = '\0'; break;
    case 14: snprintf(buf, len, "SYSTEM READY"); break;
    case 15: buf[0] = '\0'; break;
    case 16: snprintf(buf, len, "> @basheer.diy"); break;
    case 17: snprintf(buf, len, "> @truevibecoder"); break;
    default: buf[0] = '\0'; break;
  }
}

static void renderBootScene(GFXcanvas16 &canvas, uint32_t bootFrame, const VibuBootContext& ctx) {
  canvas.fillScreen(VIBU_BG);
  canvas.setFont();
  canvas.setTextWrap(false);

  const int visible = (int)bootFrame / BOOT_FRAMES_LINE;
  const int currentLine = visible < vibuBootLineCount() ? visible : vibuBootLineCount() - 1;

  char lineBuf[40];
  for (int i = 0; i <= currentLine && i < vibuBootLineCount(); i++) {
    vibuBootGetLine(i, ctx, lineBuf, sizeof(lineBuf), bootFrame, currentLine);
    if (lineBuf[0] == '\0') continue;

    uint16_t color = VIBU_INK;
    if (i == 14) color = VIBU_INK;
    if (i >= 16) color = VIBU_SOFT;

    vibuBootDrawLine(canvas, i, lineBuf, color);
  }

  // Blinking cursor on the active typing line.
  if (!vibuBootIsDone(bootFrame) && (bootFrame / 6) % 2 == 0) {
    vibuBootGetLine(currentLine, ctx, lineBuf, sizeof(lineBuf), bootFrame, currentLine);
    if (lineBuf[0] != '\0') {
      int16_t x = BOOT_TEXT_X + (int16_t)strlen(lineBuf) * 6;
      int16_t y = BOOT_TEXT_Y + currentLine * BOOT_LINE_H;
      canvas.fillRect(x, y, 6, 8, VIBU_INK);
    }
  }
}
