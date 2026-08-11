#pragma once

#include <stdint.h>

enum VibuScene : uint8_t {
  VIBU_SCENE_BOOT = 0,
  VIBU_SCENE_FACE,
  VIBU_SCENE_MESSAGE,
  VIBU_SCENE_CLOCK,
  VIBU_SCENE_PREVIEW,
  VIBU_SCENE_GALLERY,
  VIBU_SCENE_DINO,
};

#ifndef VIBU_FONT_DEBUG
#define VIBU_FONT_DEBUG 0
#endif

// Stable baseline tag — see CHECKPOINT.md
#define VIBU_CHECKPOINT "vibu-robot-v1"
