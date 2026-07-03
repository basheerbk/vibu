# Vibu checkpoint — idle face stable

**Tag:** `checkpoint/idle-face-v1`  
**Date:** 2026-07-03

Stable baseline after flicker fixes and eye layout tuning. Use this commit as a restore point before mood/expression work.

## What works

- BOOTROM v2.4 terminal boot sequence → handoff to face scene
- Orange field (`VIBU_BG`) + black dot-matrix eyes (`VIBU_INK`)
- Idle eyes: 8×8 glyphs, blink animation, no full-screen flicker
- Direct TFT rendering for face (no full `drawRGBBitmap` each frame)
- Eye layout: `EYE_GAP = 72`, `EYE_TOP_PAD = 30`
- WiFi-first init + PSRAM framebuffers
- Node control panel (`vibu-app/`, `npm start`)

## Display notes

- Board: Seeed XIAO ESP32S3
- TFT: ILI9341 320×240, rotation 3
- **Arduino IDE:** PSRAM → OPI PSRAM (required)
- Do **not** use `startWrite`/`endWrite` on this panel setup

## Restore

```bash
git checkout checkpoint/idle-face-v1
```

Copy `wifi_config.example.h` → `wifi_config.h` and set Wi-Fi credentials.

## Next up (not in this checkpoint)

- Distinct mood expressions (thinking, happy, …)
- Serial/API message scene
- Optional micro-saccade (stepped, not per-frame)
