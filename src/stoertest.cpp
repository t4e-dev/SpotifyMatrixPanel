// Misst, ob die Panel-Ansteuerung das WLAN stört: schaltet sie blockweise an und aus.
#include <Arduino.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include "panel_config.h"
#include "secrets.h"

constexpr const char *HOSTS[] = {"accounts.spotify.com", "i.scdn.co"};
constexpr int PER_BLOCK = 6;  // Verbindungen je Server und Block
constexpr uint32_t TIMEOUT_MS = 6000;

struct Result {
  uint32_t ok, failed, sumMs, maxMs;
};
Result results[2][2];  // [Ansteuerung an][Server]
MatrixPanel_I2S_DMA *panel;

static void measure(bool on, int host) {
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  client.setHandshakeTimeout(TIMEOUT_MS / 1000);
  const uint32_t start = millis();
  const bool ok = client.connect(HOSTS[host], 443, TIMEOUT_MS);
  const uint32_t ms = millis() - start;
  Result &r = results[on][host];
  if (ok) {
    r.ok++;
    r.sumMs += ms;
    r.maxMs = max(r.maxMs, ms);
  } else {
    char error[80] = "";
    const int code = client.lastError(error, sizeof(error));
    r.failed++;
    Serial.printf("  Fehler: Ansteuerung %s, %s, %lu ms, Code %d, %d dBm\n", on ? "AN" : "AUS", HOSTS[host], ms, code,
                  WiFi.RSSI());
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  HUB75_I2S_CFG config = panelConfig();
  panel = new MatrixPanel_I2S_DMA(config);
  if (!panel->begin()) Serial.println("FEHLER: Panel-Initialisierung fehlgeschlagen");
  panel->setBrightness8(BRIGHTNESS);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (!WiFi.isConnected()) delay(100);
  Serial.printf("Stoertest, %d dBm, Kanal %ld\n", WiFi.RSSI(), WiFi.channel());
}

void loop() {
  static bool on = false;
  if (on) {
    panel->resumeDMAoutput();
  } else {
    panel->stopDMAoutput();
  }
  delay(500);
  for (int i = 0; i < PER_BLOCK; i++) {
    for (int host = 0; host < 2; host++) {
      measure(on, host);
      delay(300);
    }
  }
  if (on) {
    for (int state = 0; state < 2; state++) {
      for (int host = 0; host < 2; host++) {
        const Result &r = results[state][host];
        Serial.printf("[%lu s] Ansteuerung %-3s %-20s ok %lu, Fehler %lu, Schnitt %lu ms, Maximum %lu ms\n",
                      millis() / 1000, state ? "AN" : "AUS", HOSTS[host], r.ok, r.failed, r.ok ? r.sumMs / r.ok : 0,
                      r.maxMs);
      }
    }
  }
  on = !on;
}
