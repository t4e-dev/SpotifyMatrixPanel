// Zeigt nacheinander mehrere Panel-Einstellungen, jede mit ihrer Nummer. Wechsel per Neustart.
#include <Arduino.h>

#include "panel_config.h"

struct Variant {
  HUB75_I2S_CFG::clk_speed clock;
  bool invertedClock;  // andere Taktflanke
  bool doubleBuffer;
  uint16_t minRefresh;
  uint8_t latchBlanking;
};
constexpr Variant VARIANTS[] = {
    {HUB75_I2S_CFG::HZ_10M, false, false, 120, 4},  // 1
    {HUB75_I2S_CFG::HZ_10M, true, false, 120, 4},   // 2
    {HUB75_I2S_CFG::HZ_16M, false, false, 120, 8},  // 3
    {HUB75_I2S_CFG::HZ_16M, true, false, 120, 8},   // 4
    {HUB75_I2S_CFG::HZ_20M, false, false, 120, 8},  // 5
    {HUB75_I2S_CFG::HZ_20M, true, false, 120, 8},   // 6
};
constexpr uint32_t COUNT = sizeof(VARIANTS) / sizeof(VARIANTS[0]);
constexpr uint32_t MAGIC = 0x54414B54;

// Übersteht den Neustart, nicht aber das Ausschalten
RTC_NOINIT_ATTR uint32_t magic;
RTC_NOINIT_ATTR uint32_t variantIndex;

void setup() {
  Serial.begin(115200);
  if (magic != MAGIC || variantIndex >= COUNT) {
    magic = MAGIC;
    variantIndex = 0;
  }
  const uint32_t i = variantIndex;
  variantIndex = (i + 1) % COUNT;
  const Variant &v = VARIANTS[i];

  HUB75_I2S_CFG config = panelConfig();
  config.i2sspeed = v.clock;
  // Bei FM6124 erzwingt die Bibliothek clkphase = false. Die andere Flanke geht nur mit SHIFTREG,
  // dann entfällt die FM6124-Initialisierung (Variante 1 hat sie nach dem Einschalten schon gesendet).
  config.driver = v.invertedClock ? HUB75_I2S_CFG::SHIFTREG : HUB75_I2S_CFG::FM6124;
  config.clkphase = v.invertedClock;
  config.double_buff = v.doubleBuffer;
  config.min_refresh_rate = v.minRefresh;
  config.latch_blanking = v.latchBlanking;
  auto *panel = new MatrixPanel_I2S_DMA(config);
  const bool ok = panel->begin();
  if (ok) {
    panel->setBrightness8(BRIGHTNESS);
    panel->drawRect(0, 0, SIZE, SIZE, panel->color565(255, 255, 255));
    panel->setTextSize(4);
    panel->setTextColor(panel->color565(255, 255, 255));
    panel->setCursor(22, 4);
    panel->print(i + 1);
    panel->fillRect(2, 8, 16, 20, panel->color565(0, 0, 255));
    panel->fillRect(46, 8, 16, 20, panel->color565(255, 255, 255));
    for (int y = 38; y < SIZE - 2; y++) {
      for (int x = 2; x < SIZE - 2; x++) panel->drawPixelRGB888(x, y, x * 4, (y - 38) * 10, 255 - x * 4);
    }
    if (v.doubleBuffer) panel->flipDMABuffer();
  }
  for (int n = 0; n < 10; n++) {
    delay(1000);
    if (n == 5) {
      Serial.printf("Variante %lu: %lu MHz, Flanke %d, Doppelpuffer %d, %d Hz, %s\n", i + 1, static_cast<uint32_t>(v.clock) / 1000000,
                    v.invertedClock, v.doubleBuffer, panel->calculated_refresh_rate, ok ? "gestartet" : "FEHLER");
    }
  }
  ESP.restart();
}

void loop() {}
