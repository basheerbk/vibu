#pragma once

#include <nvs_flash.h>
#include <esp_err.h>
#include <Arduino.h>

// Call once at the very start of setup(), before WiFi or WebServer.
static bool vibuPlatformBegin() {
  static bool done = false;
  if (done) return true;

  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    Serial.println(F("Vibu: erasing NVS..."));
    if (nvs_flash_erase() != ESP_OK) {
      Serial.println(F("Vibu: nvs_flash_erase failed"));
      return false;
    }
    err = nvs_flash_init();
  }

  // Already initialized by core — OK.
  if (err == ESP_ERR_INVALID_STATE) {
    done = true;
    return true;
  }

  if (err != ESP_OK) {
    Serial.print(F("Vibu: nvs_flash_init err="));
    Serial.println((int)err);
    return false;
  }

  done = true;
  Serial.println(F("Vibu: NVS OK"));
  return true;
}
