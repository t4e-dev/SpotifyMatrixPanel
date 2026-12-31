// Schritt 2 und 3: zeigt das Cover des laufenden Spotify-Titels
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>

#include <atomic>
#include <memory>

#include "cover_image.h"
#include "panel_config.h"
#include "secrets.h"

constexpr char API_URL[] = "https://api.spotify.com/v1/me/player/currently-playing?additional_types=track,episode";
constexpr char TOKEN_URL[] = "https://accounts.spotify.com/api/token";
constexpr uint32_t POLL_PLAYING_MS = 5000;
constexpr uint32_t POLL_IDLE_MS = 15000;
constexpr uint32_t BACKOFF_MAX_MS = 60000;
constexpr uint32_t BLANK_AFTER_MS = 5 * 60 * 1000;  // Cover nach so langer Pause ausblenden
constexpr size_t MAX_JPEG_BYTES = 300 * 1024;

enum class Status : uint8_t { Connecting, Ok, Idle, LoginNeeded, ConfigError, Forbidden, RateLimited, Offline };

// Zwischen Netzwerk- und Anzeige-Task
SemaphoreHandle_t frameLock;
uint8_t frame[COVER_BYTES];
bool frameVisible = false;
std::atomic<uint32_t> frameVersion{0};
std::atomic<Status> status{Status::Connecting};

// Nur im Netzwerk-Task benutzt
Preferences prefs;
String refreshToken, accessToken, coverUrl;
uint32_t accessTokenSince = 0, accessTokenLifetime = 0;
uint32_t retryAfterMs = 0;

MatrixPanel_I2S_DMA *panel = nullptr;

static void showFrame(const uint8_t *rgb) {
  xSemaphoreTake(frameLock, portMAX_DELAY);
  if (rgb != nullptr) memcpy(frame, rgb, COVER_BYTES);
  frameVisible = rgb != nullptr;
  xSemaphoreGive(frameLock);
  frameVersion++;
}

static String urlEncode(const String &in) {
  String out;
  char buf[4];
  for (const char c : in) {
    if (isalnum(static_cast<unsigned char>(c)) || strchr("-_.~", c)) {
      out += c;
    } else {
      snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned char>(c));
      out += buf;
    }
  }
  return out;
}

static void readRetryAfter(HTTPClient &http) {
  const long seconds = http.header("Retry-After").toInt();
  retryAfterMs = constrain(seconds, 5L, 24L * 3600L) * 1000UL;
}

// Der Token aus secrets.h dient nur als Startwert. Danach gilt der im Flash, weil Spotify ihn austauschen kann.
static void loadRefreshToken() {
  prefs.begin("spotify");
  const String seed = SPOTIFY_REFRESH_TOKEN;
  if (seed.length() > 0 && prefs.getString("seed", "") != seed) {
    prefs.putString("refresh", seed);
    prefs.putString("seed", seed);
    Serial.println("Neue Anmeldung aus secrets.h uebernommen");
  }
  refreshToken = prefs.getString("refresh", "");
}

static Status refreshAccessToken() {
  if (refreshToken.isEmpty()) return Status::LoginNeeded;
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(10000);
  const char *headers[] = {"Retry-After"};
  http.collectHeaders(headers, 1);
  if (!http.begin(client, TOKEN_URL)) return Status::Offline;
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  const int code = http.POST("grant_type=refresh_token&client_id=" SPOTIFY_CLIENT_ID "&refresh_token=" +
                             urlEncode(refreshToken));
  if (code == 429) {
    readRetryAfter(http);
    return Status::RateLimited;
  }
  if (code < 0 || code >= 500) {
    char tlsError[80] = "";
    client.lastError(tlsError, sizeof(tlsError));
    Serial.printf("[%lu s] Token: Netzwerkfehler %d, %d dBm, Heap %lu, TLS: %s\n", millis() / 1000, code, WiFi.RSSI(),
                  ESP.getFreeHeap(), tlsError);
    return Status::Offline;
  }
  JsonDocument doc;
  const bool parsed = !deserializeJson(doc, http.getString());
  if (code == 200 && parsed && doc["access_token"].is<const char *>()) {
    accessToken = doc["access_token"].as<String>();
    accessTokenSince = millis();
    accessTokenLifetime = doc["expires_in"].as<uint32_t>() * 1000;
    const String rotated = doc["refresh_token"] | "";
    if (!rotated.isEmpty() && rotated != refreshToken) {
      refreshToken = rotated;
      if (prefs.putString("refresh", rotated) == 0) Serial.println("FEHLER: Token nicht gespeichert");
    }
    Serial.println("Access Token erneuert");
    return Status::Ok;
  }
  const String error = parsed ? doc["error"] | "" : "";
  Serial.printf("Token: HTTP %d, %s\n", code, error.c_str());
  if (error == "invalid_grant") {
    prefs.remove("refresh");
    refreshToken = "";
    return Status::LoginNeeded;
  }
  return Status::ConfigError;
}

static bool loadCover(const String &url) {
  if (!url.startsWith("https://")) return false;
  const uint32_t start = millis();
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
  const int code = http.GET();
  const int size = http.getSize();
  if (code != 200 || size <= 0 || static_cast<size_t>(size) > MAX_JPEG_BYTES) {
    Serial.printf("Cover: HTTP %d, %d Bytes\n", code, size);
    return false;
  }
  std::unique_ptr<uint8_t, decltype(&free)> jpeg(static_cast<uint8_t *>(ps_malloc(size)), free);
  if (!jpeg || http.getStream().readBytes(jpeg.get(), size) != static_cast<size_t>(size)) {
    Serial.println("Cover: unvollstaendig");
    return false;
  }
  std::unique_ptr<uint8_t[]> rgb(new uint8_t[COVER_BYTES]);
  if (!decodeCover(jpeg.get(), size, rgb.get())) {
    Serial.println("Cover: nicht dekodierbar");
    return false;
  }
  uint32_t sum[3] = {};
  for (size_t i = 0; i < COVER_BYTES; i++) sum[i % 3] += rgb[i];
  roundCorners(rgb.get());
  showFrame(rgb.get());
  constexpr uint32_t PIXELS = COVER_SIZE * COVER_SIZE;
  Serial.printf("Cover geladen in %lu ms, %d Bytes, Mittel R%lu G%lu B%lu\n", millis() - start, size, sum[0] / PIXELS,
                sum[1] / PIXELS, sum[2] / PIXELS);
  return true;
}

// Kleinstes Bild, das mindestens so groß wie das Panel ist
static String pickImage(JsonArrayConst images) {
  String best;
  int bestWidth = INT_MAX;
  for (JsonObjectConst image : images) {
    const int width = image["width"] | 0;
    if (width >= COVER_SIZE && width < bestWidth) {
      best = image["url"] | "";
      bestWidth = width;
    }
  }
  return best;
}

struct PollResult {
  Status status;
  uint32_t remainingMs = UINT32_MAX;
  String imageUrl;
  bool hasItem = false;
};

static PollResult pollOnce(NetworkClientSecure &client, HTTPClient &http, int &code) {
  PollResult result{Status::Offline};
  code = -1;
  if (!http.begin(client, API_URL)) return result;
  http.addHeader("Authorization", "Bearer " + accessToken);
  code = http.GET();
  if (code == 204) {
    result.status = Status::Idle;
  } else if (code == 200) {
    JsonDocument filter;
    filter["is_playing"] = true;
    filter["progress_ms"] = true;
    filter["item"]["duration_ms"] = true;
    filter["item"]["images"] = true;           // Podcast-Folge
    filter["item"]["show"]["images"] = true;   // Podcast
    filter["item"]["album"]["images"] = true;  // Titel
    JsonDocument doc;
    if (deserializeJson(doc, http.getString(), DeserializationOption::Filter(filter))) {
      Serial.println("Abfrage: Antwort nicht lesbar");
    } else {
      JsonObjectConst playing = doc["item"];
      result.hasItem = !playing.isNull();
      result.status = result.hasItem && doc["is_playing"].as<bool>() ? Status::Ok : Status::Idle;
      const uint32_t duration = playing["duration_ms"] | 0U, progress = doc["progress_ms"] | 0U;
      if (duration > progress) result.remainingMs = duration - progress;
      result.imageUrl = pickImage(playing["album"]["images"]);
      if (result.imageUrl.isEmpty()) result.imageUrl = pickImage(playing["images"]);
      if (result.imageUrl.isEmpty()) result.imageUrl = pickImage(playing["show"]["images"]);
    }
  } else if (code == 429) {
    readRetryAfter(http);
    result.status = Status::RateLimited;
  } else if (code == 401) {
    result.status = Status::LoginNeeded;
  } else if (code == 403) {
    result.status = Status::Forbidden;
  }
  if (code != 200 && code != 204) Serial.printf("Abfrage: HTTP %d\n", code);
  http.end();
  return result;
}

static void networkTask(void *) {
  loadRefreshToken();
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  NetworkClientSecure client;  // bleibt offen, spart den TLS-Aufbau bei jeder Abfrage
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setReuse(true);
  http.setTimeout(10000);
  const char *headers[] = {"Retry-After"};
  http.collectHeaders(headers, 1);

  uint32_t backoff = POLL_PLAYING_MS, lastPlaying = millis(), polls = 0;
  while (true) {
    uint32_t wait = POLL_IDLE_MS;
    PollResult result{Status::Offline};
    if (WiFi.isConnected()) {
      Status auth = Status::Ok;
      if (accessToken.isEmpty() || millis() - accessTokenSince + 60000 > accessTokenLifetime) {
        client.stop();
        auth = refreshAccessToken();
      }
      result.status = auth;
      if (auth == Status::Ok) {
        int code;
        result = pollOnce(client, http, code);
        if (code == 401) {
          client.stop();
          accessToken = "";
          result.status = refreshAccessToken();
          if (result.status == Status::Ok) result = pollOnce(client, http, code);
        }
      }
    }

    if (result.status == Status::Ok || result.status == Status::Idle) {
      backoff = POLL_PLAYING_MS;
      if (result.status == Status::Ok) {
        lastPlaying = millis();
        wait = min(POLL_PLAYING_MS, result.remainingMs == UINT32_MAX ? POLL_PLAYING_MS : result.remainingMs + 500);
      }
      if (result.hasItem && result.imageUrl != coverUrl) {
        client.stop();  // Speicher für die zweite TLS-Verbindung frei machen
        if (result.imageUrl.isEmpty()) {
          Serial.println("Titel ohne Cover");
          showFrame(nullptr);
          coverUrl = "";
        } else if (loadCover(result.imageUrl)) {
          coverUrl = result.imageUrl;
        }
      }
      if (result.status == Status::Idle && !coverUrl.isEmpty() && millis() - lastPlaying > BLANK_AFTER_MS) {
        showFrame(nullptr);
        // Pausierter Titel würde sonst sofort neu geladen, daher erst bei Wiedergabe zurücksetzen
      } else if (result.status == Status::Ok && !coverUrl.isEmpty() && !frameVisible) {
        coverUrl = "";
        wait = 0;
      }
    } else if (result.status == Status::RateLimited) {
      wait = retryAfterMs;
      Serial.printf("API-Limit, warte %lu s\n", wait / 1000);
    } else if (result.status == Status::Offline) {
      client.stop();
      wait = backoff;
      backoff = min(backoff * 2, BACKOFF_MAX_MS);
    } else {
      wait = BACKOFF_MAX_MS;
    }
    if (status != result.status) {
      status = result.status;
      frameVersion++;
    }
    if (++polls % 60 == 0) {
      Serial.printf("[%lu min] %lu Abfragen, Heap %lu, min %lu, %d dBm\n", millis() / 60000, polls, ESP.getFreeHeap(),
                    ESP.getMinFreeHeap(), WiFi.RSSI());
    }
    delay(max(wait, 100UL));
  }
}

static const char *statusText(Status s) {
  switch (s) {
    case Status::Connecting: return "Verbinde";
    case Status::LoginNeeded: return "Anmelden";
    case Status::ConfigError: return "App-Fehler";
    case Status::Forbidden: return "Kein\nZugriff";
    case Status::RateLimited: return "API-Limit";
    case Status::Offline: return "Offline";
    default: return "";
  }
}

// Zeichnet in den Hintergrundpuffer und schaltet dann um. Text erscheint nie auf einem Cover.
static void draw() {
  panel->clearScreen();
  xSemaphoreTake(frameLock, portMAX_DELAY);
  const bool visible = frameVisible;
  if (visible) {
    for (int y = 0; y < SIZE; y++) {
      for (int x = 0; x < SIZE; x++) {
        const uint8_t *p = frame + (y * SIZE + x) * 3;
        panel->drawPixelRGB888(x, y, p[0], p[1], p[2]);
      }
    }
  }
  xSemaphoreGive(frameLock);
  if (!visible) {
    panel->setTextColor(panel->color565(120, 120, 120));
    panel->setCursor(0, 24);
    panel->print(statusText(status));
  }
  panel->flipDMABuffer();
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nSpotify-Cover");
  static_assert(SIZE == COVER_SIZE, "Panel und Cover muessen gleich gross sein");
  frameLock = xSemaphoreCreateMutex();
  HUB75_I2S_CFG config = panelConfig();
  config.double_buff = true;
  panel = new MatrixPanel_I2S_DMA(config);
  if (!panel->begin()) {
    while (true) {
      Serial.println("FEHLER: Panel-Initialisierung fehlgeschlagen");
      delay(5000);
    }
  }
  panel->setBrightness8(BRIGHTNESS);
  xTaskCreatePinnedToCore(networkTask, "netz", 16384, nullptr, 1, nullptr, 0);
}

void loop() {
  static uint32_t drawn = UINT32_MAX;
  const uint32_t version = frameVersion;
  if (version != drawn) {
    drawn = version;
    draw();
  }
  delay(50);
}
