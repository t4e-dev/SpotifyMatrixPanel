// Schritt 1: WLAN-Test. Lädt laufend ein Cover per HTTPS, zuerst ohne, dann mit laufendem Panel.
#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include <atomic>

#include "panel_config.h"
#include "secrets.h"

constexpr char URL[] = "https://i.scdn.co/image/ab67616d00004851ff9ca10b55ce82ae553c8228";
constexpr uint32_t INTERVAL_MS = 3000;
constexpr uint32_t BASELINE_REQUESTS = 10;  // rund 30 Sekunden ohne Panel als Vergleich
constexpr uint32_t REPORT_EVERY = 20;

struct Stats {
  std::atomic<uint32_t> ok{0}, failed{0}, sumMs{0}, maxMs{0}, disconnects{0};
};
Stats baseline, withPanel;
std::atomic<bool> panelRunning{false};
MatrixPanel_I2S_DMA *panel = nullptr;

static Stats &current() { return panelRunning ? withPanel : baseline; }

// Neue TLS-Verbindung pro Abruf, das ist der ungünstigste Fall
static bool fetchOnce() {
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  if (!http.begin(client, URL)) return false;
  const int code = http.GET();
  const int expected = http.getSize();
  size_t received = 0;
  if (code == HTTP_CODE_OK) received = http.getString().length();
  http.end();
  const bool ok = code == HTTP_CODE_OK && expected > 0 && received == static_cast<size_t>(expected);
  if (!ok) {
    Serial.printf("[%lu s] FEHLER: Code %d (%s), %u von %d Bytes, WLAN %s\n", millis() / 1000, code,
                  code < 0 ? HTTPClient::errorToString(code).c_str() : "HTTP", received, expected,
                  WiFi.isConnected() ? "verbunden" : "getrennt");
  }
  return ok;
}

static void report(const char *name, const Stats &s) {
  const uint32_t ok = s.ok, total = ok + s.failed;
  if (total == 0) return;
  Serial.printf("[%lu s] %s: %lu Abrufe, %lu Fehler, Schnitt %lu ms, Maximum %lu ms, %lu Trennungen, %d dBm, Heap min %lu\n",
                millis() / 1000, name, total, s.failed.load(), ok ? s.sumMs / ok : 0, s.maxMs.load(),
                s.disconnects.load(), WiFi.RSSI(), ESP.getMinFreeHeap());
}

static void networkTask(void *) {
  uint32_t requests = 0;
  while (true) {
    const uint32_t start = millis();
    Stats &s = current();
    if (fetchOnce()) {
      const uint32_t ms = millis() - start;
      s.ok++;
      s.sumMs += ms;
      if (ms > s.maxMs) s.maxMs = ms;
    } else {
      s.failed++;
    }
    requests++;
    if (requests == BASELINE_REQUESTS) {
      report("OHNE PANEL", baseline);
      panelRunning = true;
    } else if (requests % REPORT_EVERY == 0) {
      report(panelRunning ? "MIT PANEL" : "OHNE PANEL", current());
    }
    const uint32_t used = millis() - start;
    if (used < INTERVAL_MS) delay(INTERVAL_MS - used);
  }
}

// Zeichnet das ganze Bild in den Hintergrundpuffer und schaltet dann um, damit nichts flackert
static void drawStatus() {
  panel->clearScreen();
  // Verlauf als wechselndes Bitmuster, damit die Datenleitungen beschäftigt sind
  for (int y = 34; y < SIZE; y++) {
    for (int x = 0; x < SIZE; x++) panel->drawPixelRGB888(x, y, x * 4, y * 4, 255 - x * 4);
  }
  panel->setTextColor(panel->color565(255, 255, 255));
  panel->setCursor(1, 1);
  panel->printf("OK %lu", withPanel.ok.load());
  panel->setTextColor(withPanel.failed ? panel->color565(255, 0, 0) : panel->color565(0, 255, 0));
  panel->setCursor(1, 12);
  panel->printf("Fehl %lu", withPanel.failed.load());
  panel->setTextColor(panel->color565(255, 255, 255));
  panel->setCursor(1, 23);
  panel->printf("%lu min", millis() / 60000);
  panel->flipDMABuffer();
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("\nWLAN-Test");
  // volatile: sonst entfernt der Compiler bei leerer SSID den ganzen Test, und Fehler fallen beim Bauen nicht auf
  const char *volatile ssid = WIFI_SSID;
  if (strlen(ssid) == 0) {
    while (true) {
      Serial.println("FEHLER: include/secrets.h ist nicht ausgefuellt");
      delay(5000);
    }
  }
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    current().disconnects++;
    Serial.printf("[%lu s] WLAN getrennt, Grund %u\n", millis() / 1000, info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, WIFI_PASSWORD);
  while (!WiFi.isConnected()) delay(200);
  Serial.printf("WLAN verbunden, %d dBm\n", WiFi.RSSI());
  baseline.disconnects = 0;  // Fehlversuche beim ersten Verbinden zählen nicht
  xTaskCreatePinnedToCore(networkTask, "netz", 12288, nullptr, 1, nullptr, 0);
}

void loop() {
  if (!panelRunning) {
    delay(200);
    return;
  }
  if (panel == nullptr) {
    HUB75_I2S_CFG config = panelConfig();
    config.double_buff = true;
    panel = new MatrixPanel_I2S_DMA(config);
    if (!panel->begin()) {
      Serial.println("FEHLER: Panel-Initialisierung fehlgeschlagen");
      while (true) delay(1000);
    }
    panel->setBrightness8(BRIGHTNESS);
    Serial.printf("Panel laeuft, Takt %lu MHz, Bildrate %d Hz\n", static_cast<uint32_t>(config.i2sspeed) / 1000000,
                  panel->calculated_refresh_rate);
  }
  drawStatus();
  delay(1000);
}
