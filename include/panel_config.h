#pragma once
// Panel L3-B-V2.8+ (FM6124EJ / SM5166PS) am MatrixPortal S3
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

constexpr int SIZE = 64;
constexpr uint8_t BRIGHTNESS = 40;  // von 255; begrenzt den Strom

inline HUB75_I2S_CFG panelConfig() {
  HUB75_I2S_CFG::i2s_pins pins = {
      42, 41, 40,          // R1, G1, B1
      38, 39, 37,          // R2, G2, B2
      45, 36, 48, 35, 21,  // A, B, C, D, E
      47, 14, 2            // LAT, OE, CLK
  };
  HUB75_I2S_CFG config(SIZE, SIZE, 1, pins);
  // Mit takttest auf der Hardware ermittelt: bis 16 MHz sauber, bei 20 MHz Bildfehler
  config.driver = HUB75_I2S_CFG::FM6124;  // die Bibliothek setzt dazu clkphase = false
  config.clkphase = false;
  config.i2sspeed = HUB75_I2S_CFG::HZ_10M;
  config.min_refresh_rate = 120;
  return config;
}
