// Schritt 1: Testbild für das Panel L3-B-V2.8+ (FM6124EJ / SM5166PS) am MatrixPortal S3
#include <Arduino.h>

#include "panel_config.h"

MatrixPanel_I2S_DMA *panel = nullptr;

static void fill(const char *name, uint8_t r, uint8_t g, uint8_t b) {
  Serial.printf("Test: %s\n", name);
  panel->fillScreenRGB888(r, g, b);
  delay(2000);
}

// Rahmen, Beschriftung und je eine Farbe pro Ecke: zeigt Drehung, Spiegelung und Versatz
static void orientation() {
  Serial.println("Test: Ausrichtung (Ecken: oben links rot, oben rechts gruen, unten links blau, unten rechts gelb)");
  panel->clearScreen();
  panel->drawRect(0, 0, SIZE, SIZE, panel->color565(255, 255, 255));
  panel->fillRect(2, 2, 8, 8, panel->color565(255, 0, 0));
  panel->fillRect(54, 2, 8, 8, panel->color565(0, 255, 0));
  panel->fillRect(2, 54, 8, 8, panel->color565(0, 0, 255));
  panel->fillRect(54, 54, 8, 8, panel->color565(255, 255, 0));
  panel->setTextColor(panel->color565(255, 255, 255));
  panel->setCursor(20, 16);
  panel->print("OBEN");
  panel->setCursor(17, 40);
  panel->print("UNTEN");
  delay(6000);
}

// Es darf immer nur eine Zeile leuchten. Mehrere gleichzeitig: Adressleitung D oder E fehlt.
static void rows() {
  Serial.println("Test: Zeilen einzeln");
  for (int y = 0; y < SIZE; y++) {
    panel->clearScreen();
    panel->drawFastHLine(0, y, SIZE, panel->color565(255, 255, 255));
    delay(100);
  }
}

static void gradient() {
  Serial.println("Test: Verlauf (Streifen von oben: rot, gruen, blau, grau)");
  for (int y = 0; y < SIZE; y++) {
    for (int x = 0; x < SIZE; x++) {
      const uint8_t v = x * 255 / (SIZE - 1);
      const int band = y / 16;
      panel->drawPixelRGB888(x, y, band == 0 || band == 3 ? v : 0, band == 1 || band == 3 ? v : 0,
                             band == 2 || band == 3 ? v : 0);
    }
  }
  delay(6000);
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.printf("\nTestbild, Flash %lu KB, PSRAM %lu KB, freier Heap %lu\n", ESP.getFlashChipSize() / 1024,
                ESP.getPsramSize() / 1024, ESP.getFreeHeap());

  panel = new MatrixPanel_I2S_DMA(panelConfig());
  if (!panel->begin()) {
    Serial.println("FEHLER: Panel-Initialisierung fehlgeschlagen");
    while (true) delay(1000);
  }
  panel->setBrightness8(BRIGHTNESS);
  Serial.println("Panel initialisiert");
}

void loop() {
  orientation();
  fill("rot", 255, 0, 0);
  fill("gruen", 0, 255, 0);
  fill("blau", 0, 0, 255);
  fill("weiss", 255, 255, 255);
  rows();
  gradient();
  Serial.printf("Durchlauf fertig, freier Heap %lu\n", ESP.getFreeHeap());
}
