# Vibu checkpoint — desk robot + designer

**Tag:** `checkpoint/vibu-robot-v1`  
**Date:** 2026-07-29  
**Prior:** `checkpoint/idle-face-v1` (idle eyes / flicker-free baseline)

Stable restore point after emotions, sensors, clock scene, web control, and the
dot-matrix Designer tooling.

## What works

### Face & emotions
- Orange field (`VIBU_BG`) + black 8×8 eye glyphs (`VIBU_INK`)
- Moods: idle, happy (`><` mirrored), sleepy (+ zzZ), thinking, curious (zoom
  in/out), excited (normal↔up), love, sad, angry (mirrored), surprised
- Shared thicker blink (`EYE_IDLE_CLOSED`) for all moods
- Direct TFT face rendering (no full-frame SPI push every tick)

### Layout metrics (eyes)
- Screen: 320×240, rotation 3
- `DOT_PITCH = 5`, `DOT_SIZE = 4`, `EYE_GAP = 72`, `EYE_TOP_PAD = 30`

### Interaction
- Touch (D6): single → happy (1200 ms), double → love (2000 ms), hold (900 ms)
  → toggle face ↔ clock
- MPU-9250 (D4/D5): tilt look; light shake (≥1.8 g) → surprised; hard (≥3.2 g)
  → angry
- Idle ~3 min → sleepy (from Idle only)
- Mood revert guards so newer interactions are not clobbered

### Clock scene
- 12-hour `HH:MM` with blinking colon, small AM/PM under the digits
- Dense sub-dot matrix (`CLOCK_PITCH = 6`, 2×2 sub-dots per cell)
- Status: SYNCING / NO WIFI when NTP not ready

### Bridge / app
- HTTP: `/mood`, `/scene`, `/preview`, `/health`, `/event`, `/permission`, `/usage`
- Live designer preview on device via `POST /preview`
- Node `vibu-app`: control panel + Designer (stock emotions, edit/save, C/JSON
  export, Live on ESP32)

### Platform notes
- WiFi-first init + PSRAM framebuffers
- ESP32-S3 is **2.4 GHz only** — avoid 5G-only SSIDs
- Do **not** use `startWrite`/`endWrite` on this ILI9341 setup
- Tiny dots: prefer `fillRect` over `fillRoundRect(..., 2, 2, 1)` (draws nothing)

## Arduino IDE

- Board: Seeed XIAO ESP32S3
- **PSRAM → OPI PSRAM** (required)
- Copy `wifi_config.example.h` → `wifi_config.h` and set credentials

## Restore

```bash
git checkout checkpoint/vibu-robot-v1
```

## Checkpoint tag in firmware

`VIBU_CHECKPOINT` in `vibu_scene.h` is `"vibu-robot-v1"`.
