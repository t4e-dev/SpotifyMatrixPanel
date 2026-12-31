# Spotify-Cover-Display

LED-Matrix (64x64, HUB75) an einem ESP32-S3, die das Cover des gerade laufenden Spotify-Titels zeigt.
Das Gerät ist ein Geschenk von Robin. Der Beschenkte soll nichts flashen und kein Entwicklerkonto anlegen müssen.

## Stand
- Schritt 1: Testbild auf der Hardware bestanden. WLAN mit laufendem Panel ist noch nicht zuverlässig, siehe Hardware.
- Schritt 2 und 3: Programm `cover` läuft auf dem Board (Anmeldung, Abfrage, Titelwechsel, Farben per Log geprüft). Anzeige auf dem Panel noch nicht bestätigt.
- PlatformIO-Umgebungen: `testbild`, `takttest`, `wlantest`, `stoertest`, `cover`. Aufruf: `uvx platformio run -e cover -t upload`
- Anmeldung für Tests: `python3 tools/spotify_login.py login`, dann `export` (schreibt `include/secrets.h`)
- Diesen Abschnitt und "Offen" aktualisieren, sobald sich etwas klärt.

## Anforderungen
- Cover des laufenden Titels anzeigen und bei Titelwechsel aktualisieren
- WLAN-Einrichtung und Spotify-Login per Handy, ohne Laptop
- Leerlaufanzeige (Uhr), wenn nichts läuft
- Verständliche Anzeige bei WLAN-Ausfall, abgelaufenem Login und API-Limit
- Zurücksetzen löscht WLAN-Daten und Spotify-Tokens vollständig
- Läuft tagelang ohne Eingriff

## Entscheidungen
Von Robin festgelegt:
- Datenquelle ist die Spotify Web API über Robins eigene App. Plan B ist Last.fm.
- Gehäuse aus dem 3D-Drucker (Bambu Lab H2D) mit Diffusor

Vorgeschlagen, von Robin noch nicht bestätigt:
- Mit dem vorhandenen Board starten, Waveshare ESP32-S3-RGB-Matrix nur als Ersatz bei WLAN-Problemen
- Netzteil 5 V / 4 A.
- PlatformIO mit Arduino, zuerst Bibliothek ESP32-HUB75-MatrixPanel-DMA
- Login per Handy über eine statische HTTPS-Seite (Weg B)

## Spotify-Regeln
Geprüft am 31.12.2026. Spotify ändert hier viel, daher vor der Umsetzung erneut in der Doku nachsehen.

- Endpunkt: `GET /v1/me/player/currently-playing?additional_types=track,episode`, Scope `user-read-currently-playing`. `item` kann `null` sein.
- Robin braucht Premium, sonst liefert jede Anfrage 403. Der Beschenkte braucht laut Doku keins, muss aber im Dashboard unter User Management eingetragen sein (max. 5 Nutzer).
- Redirect-URI: HTTPS oder HTTP auf `127.0.0.1` / `[::1]` mit Port. `localhost` und lokale IPs wie `192.168.x.x` gehen nicht.
- Access Token: 1 Stunde gültig, kurz vor Ablauf erneuern.
- Refresh Token: läuft 180 Tage nach der Anmeldung ab, Erneuern verlängert das nicht. Anmeldedatum speichern und rechtzeitig erinnern.
- Kommt beim Erneuern ein neuer Refresh Token mit, sofort speichern. Der alte ist dann ungültig.

| Antwort | Verhalten |
|---|---|
| 401 der API | Token erneuern, einmal wiederholen, danach neue Anmeldung verlangen |
| `invalid_grant` | Tokens löschen, neue Anmeldung verlangen, nicht wiederholen |
| `invalid_client` | Tokens behalten, Konfigurationsfehler anzeigen |
| 403 | Ursache anzeigen: Nutzer nicht eingetragen, Robins Premium oder Scope |
| 429 | `Retry-After` einhalten. Bei `QUOTA_EXCEEDED` bis dahin gar nicht mehr anfragen |
| Netzwerkfehler, 5xx | Tokens behalten, mit wachsendem Abstand erneut versuchen |

- Das Kontingent ist nicht veröffentlicht und gilt für alle Apps von Robin zusammen. Startwert: ca. 5 s bei Wiedergabe, im Leerlauf deutlich seltener.
- Cover nicht beschneiden, überlagern, animieren oder weichzeichnen. Ecken abrunden. Spotify-Logo zeigen, aber nie auf dem Cover (geplant: am Gehäuse).
- Der App-Name darf "Spotify" nicht enthalten.

## Login (Weg B)
1. Das Display zeigt einen QR-Code zur Seite des Geräts im WLAN.
2. Die Geräteseite leitet mit PKCE und zufälligem `state` zu Spotify weiter.
3. Spotify leitet auf die statische HTTPS-Seite, diese gibt `code` und `state` an das Gerät weiter.
4. Das Gerät prüft `state` und tauscht den Code selbst gegen Tokens.

Die HTTPS-Seite darf nur an private IP-Adressen weiterleiten und nichts speichern oder protokollieren.

## Hardware
Vorhanden:
- Panel: P3, 64x64, 1/32-Scan, 192 x 192 mm, Aufdruck `L3-B-V2.8+` (https://de.aliexpress.com/item/1005004050009522.html)
- Board: Nachbau des Adafruit MatrixPortal S3, Produkt 5778 (https://de.aliexpress.com/item/1005010770718716.html). Beim Original 8 MB Flash, 2 MB PSRAM.

Auf den Fotos in `hardware/` abgelesen (31.12.2026):
- Treiberchips FM6124EJ, Zeilenchips SM5166PS. Beide werden von der Bibliothek unterstützt.
- Eingang ist J1 (links, Pfeile zeigen von ihm weg). Belegung: R1 G1 / B1 N / R2 G2 / B2 E / A B / C N / CK LS / OE N.
- E liegt auf Pin 8: Lötbrücke "E" auf dem Board von der Mitte zur 8 schließen. Auf dem Foto wirkt sie noch offen.
- Pin 12 ist mit N (GND) beschriftet, müsste aber D sein. Den Druckfehler kennt die Bibliothek von einem ähnlichen Panel. Von Robin gemessen: kein Durchgang zwischen Pin 12 und GND, passt also zu D. Gegenprobe an Pin 4 (muss Durchgang haben) noch nicht bestätigt.

Pins: R1 42, G1 41, B1 40, R2 38, G2 39, B2 37, A 45, B 36, C 48, D 35, E 21, LAT 47, OE 14, CLK 2

- **Das Panel braucht immer sein eigenes Stromkabel** (4-poliger Stecker am Panel zu den Klemmen 5V/GND des Boards). USB-C am Board versorgt es dann mit. Ohne Kabel läuft es nur über die Datenleitungen: Blau fehlt in gemischten Bildern, es gibt Pixelfehler, und es kann Schaden nehmen.
- Panel-Einstellung in `include/panel_config.h`: `FM6124`, 10 MHz, 143 Hz. Mit externer 5-V-Versorgung am Panel getestet (31.12.2026): 10 und 16 MHz sauber, beide Taktflanken, Blau in Ordnung. Die Stufe 20 MHz (real ca. 23 MHz) macht Bildfehler.
- Noch offen: Kaltstart, WLAN-Dauertest mit versorgtem Panel, endgültige Stromversorgung.
- WLAN: Mit ESP32-HUB75-MatrixPanel-DMA gibt es auf diesem Board bekannte Abbrüche. Reihenfolge: 1. diese Bibliothek testen, 2. Adafruit Protomatter (weniger Farbtiefe, RGB565), 3. Board ersetzen.
- Messung mit `stoertest` (31.12.2026, Board ohne Panel am Rechner, 10 MHz): Ansteuerung aus 0 Fehler bei 12 Verbindungen, an 8 Fehler bei höchstens 12. Mit aufgestecktem Panel zuvor 1 Fehler bei knapp 200 Abrufen (`wlantest`). Der Unterschied ist noch nicht geklärt.
- Ersatzboard Waveshare ESP32-S3-RGB-Matrix: R1 4, G1 5, B1 6, R2 7, G2 15, B2 16, A 18, B 8, C 3, D 42, E 9, LAT 40, OE 2, CLK 41
- Die 5-V-Klemmen des Boards sind nur Ausgänge. Bei externem Netzteil das Panel direkt versorgen und nicht mit diesen Klemmen verbinden.
- Panels mit S-PWM-Treiberchips werden von der Bibliothek nicht unterstützt. Vor dem Kauf eines anderen Panels den Chip klären.
- Helligkeit im Code begrenzen.

## Regeln für die Arbeit
- In den Schritten unten arbeiten. Jeder Schritt muss für sich auf der Hardware testbar sein, der nächste beginnt erst nach bestandenem Test.
- Nichts als funktionierend melden, was nur kompiliert. Sagen, was auf der Hardware getestet wurde und was nicht.
- Keine Zugangsdaten, Tokens oder E-Mail-Adressen ins Repo oder ins Log. Kein Client Secret auf dem Gerät.
- TLS-Zertifikate prüfen, kein `setInsecure()`.
- Netzwerkzugriffe dürfen Anzeige und Bedienung nicht blockieren.
- Versionen von Plattform und Bibliotheken festschreiben.
- Hardware- und API-Angaben an der Quelle prüfen, nicht aus dem Gedächtnis übernehmen.

## Schritte
1. Testbild und WLAN-Test: mehrere Stunden HTTPS-Abrufe bei laufendem Panel
2. Festes Cover: JPEG laden, dekodieren, Gammakorrektur, Diffusor-Muster
3. Spotify mit Robins Konto: Titelwechsel, Podcasts, Pause, Kontingent
4. WLAN-Einrichtung per Handy
5. Login (Weg B) auf iPhone und Android, vor allem der Rücksprung von HTTPS zum Gerät
6. Leerlauf und Fehler, abgelaufenen Login simulieren, Zurücksetzen
7. Dauertest über mehrere Tage und Gehäuse, zuletzt im geschlossenen Gehäuse (Wärme, Empfang)
8. Übergabe: Beschenkten eintragen, Robins Daten löschen, Einrichtung von vorn durchspielen, Kurzanleitung mit 6-Monats-Anmeldung

## Offen
- Welches Netzteil ist vorhanden?
- Ist die Anmeldung alle 6 Monate in Ordnung? Falls nicht, Last.fm neu bewerten.
- Bis wann muss es fertig sein?
- Wo liegt die HTTPS-Seite?

## Quellen
- Refresh Tokens: https://developer.spotify.com/personal/documentation/web-api/concepts/refresh-tokens
- Redirect-URIs: https://developer.spotify.com/personal/documentation/web-api/concepts/redirect_uri
- Limits: https://developer.spotify.com/personal/documentation/web-api/concepts/rate-limits-personal
- Gestaltung: https://developer.spotify.com/personal/documentation/design
- Panel-Bibliothek: https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA
- Board und Panel: https://docs.waveshare.com/ESP32-Peripheral-Tutorials/Display/LED-Matrix
