# Testbericht

Statusstufen: `not tested` · `build passed` · `hardware tested` · `verified reception`

## 2026-12-01 – Meilenstein 1: USB-Diagnose und Funkchip-Initialisierung

Testgerät: LILYGO T3 V1.6.x (ESP32-PICO-D4), COM7, Firmware 0.1.0, Env `t3_v1_6_sx1276`.

| Test | Ergebnis |
|---|---|
| Build `t3_v1_6_sx1276` | bestanden (RAM 6,9 %, Flash 22,9 %) |
| Build `t3_v1_3_sx1276`, `ttgo_lora32_v1_0_sx1276`, `ttgo_lora32_v2_0_sx1276` | bestanden, ohne Warnungen |
| Flash über USB (CP210x, 921600 Baud), Hash-Prüfung durch esptool | bestanden |
| Boot-Log über NDJSON (`t:"log"`) | bestanden |
| `ping` / `system` / `diagnostics` per `tools/meterscope.py` | bestanden, Exitcode 0 |
| SX127x: SPI, RegVersion = 0x12, Schreib-/Rücklesetest RegFrfLsb | bestanden |
| OLED-I²C-Probe (0x3C) | bestanden (nur Präsenz, noch keine Anzeige) |
| Unity-Tests `test_wmbus` auf dem Zielgerät | **12/12 bestanden** |

Die Unit-Tests decken ab:

* CRC-Katalogprüfwert (öffentlich, CRC-16/EN-13757 → 0xC2B7)
* Herstellercode QDS = 0x4493
* Frame-A-Längen, Roundtrip, CRC-Fehlererkennung, Längenfehler und Puffergrenzen
* Frame B mit einem und mit zwei Blöcken
* 3-aus-6-Roundtrip und ungültige Codewörter
* Header mit zu kurzen Daten, CI 0x78 und unbekanntem CI (keine geratenen Werte)

Alle Testframes sind **synthetisch**.

### Noch nicht getestet
* Funkempfang jeder Art (Treiber folgt in Meilenstein 3) → `verified reception` offen
* SD, WLAN, Batterie-ADC, OLED-Ausgabe
* Lasttests, Soak-Test

## 2026-12-01 – Meilenstein 3: C1/T1-Empfang

| Board / Modus | Status |
|---|---|
| T3 V1.6 / C1 | **verified reception**: eigener Zähler 12345678, 4/4 Frames mit gültiger CRC, Adresse aus validiertem Header |
| T3 V1.6 / T1 | hardware tested: 10 fremde T1-Frames im Kombiprofil empfangen; der eigene Zähler sendet C1 |
| T3 V1.6 / S1 | not tested (Manchester-Decoder fehlt, Profil deaktiviert) |
| Andere Boards / alle Modi | build passed |

| Test | Ergebnis |
|---|---|
| SX1276-FSK-Konfiguration, Register-Rücklesung | bestanden |
| 30-min-Messung C1+T1 nur unter USB-Last (siehe ANALYSIS.md) | 5 169 Frames; 0 Overruns, 0 Queue-Verluste, 0 Reinits; IRQ-Latenz max. 45 µs |
| Whitelist-Validierung (`5358819X` wird abgelehnt) | bestanden |
| Fremde Frames: weder gespeichert noch ausgegeben (Ringpuffer enthält nur Zähler 12345678) | bestanden |
| Analyzer gegen synthetische Capture-Datei | bestanden |

Offen: Lasttest mit WLAN/HTTP/WebSocket, 24-h-Soak, Profilvergleich, Display-Abgleich.

## 2026-12-01 – Meilenstein 4 (Teil 1): Netzwerk, API, WebUI – Firmware 0.2.0

| Test | Ergebnis |
|---|---|
| Unit-Tests auf dem Board: `test_wmbus` (12), `test_netutil` (7) | **19/19 bestanden** |
| Build ohne Warnungen; Flash 77,6 % von 1,25 MB, statischer RAM 26,6 % | bestanden |
| LittleFS-Image (Web-UI + openapi.json, 21,7 KB gz) flashen und mounten | bestanden |
| Routen ↔ `docs/openapi.yaml` (automatische Prüfung in `tools/build_web.py`) | konsistent |
| **Gefundener Fehler:** HTTP-Server vor dem TCP/IP-Stack gestartet → lwIP-Assert → Boot-Schleife | behoben (Start aus dem net-Task); zusätzlich **Safe Mode nach 3 Crash-Resets** eingebaut |
| Erststart: Setup-AP `MeterScope-XXXX`, 192.168.4.1, zufälliges AP-Passwort | bestanden (per USB-Status geprüft) |
| `auth fetch`: Token lokal gespeichert, nicht ausgegeben; Datei gitignored | bestanden |
| Validierung über USB (9 ungültige Fälle: Netz-/Broadcastadresse, Gateway außerhalb, Maske, Passwortlänge, leere SSID, Hostname, AP aus ohne STA, Kanal 14, Timeout 5 s) | alle abgelehnt mit Feldangabe |
| `network_reset` ohne `confirm: RESET` | abgelehnt (`confirmation_required`) |
| Kandidat mit nicht existierender SSID → automatischer Rollback | bestanden nach 32 s (`connect_failed`), gespeicherte Konfiguration unverändert, AP blieb aktiv |
| Kandidat anlegen, dann Neustart während des Tests | bestanden: `rolled_back_after_reset` |
| Selbsttest (`selftest`) | `pass` |
| Funkempfang mit aktivem AP, 120 s | 418 Frames, 0 Overruns, 0 Queue-Verluste, IRQ-Latenz max. 50 µs, Heap-Minimum 141 KB |

Noch **nicht** getestet (benötigt eine WLAN-Verbindung zum Gerät):
* HTTP-API mit Token, WebSocket, Weboberfläche im Browser und auf dem Smartphone
* Bestätigung einer echten STA-Verbindung, DHCP → statisch → DHCP, NTP, mDNS
* Lasttest gegen den Basisempfang
* Darstellung auf dem OLED (Ausrichtung, Lesbarkeit)

## 2026-12-01 – Meilenstein 4 (Teil 2): Echtes WLAN, HTTP, WebSocket

Das Gerät wurde vom Nutzer über den Setup-AP und die Weboberfläche ins Heim-WLAN gebracht
(DHCP, 192.168.1.50). Getestet wurde vom PC im selben Netz.

| Test / Befund | Ergebnis |
|---|---|
| Erster Einrichtungsversuch: Bestätigung nicht innerhalb von 120 s möglich (Handy wechselt ins Heim-WLAN, neue Adresse = neue Anmeldung) | Gerät fiel korrekt zurück (`confirm_timeout`). **UX-Fix:** Standardfenster 300 s, Bestätigungsdialog erscheint nach der Anmeldung automatisch |
| **Bug:** ESPAsyncWebServer ruft Handler-Filter bei *jeder* Anfrage auf, daher zählte jede Seite als fehlgeschlagene WS-Anmeldung, nach 10 Anfragen Sperre (429) | behoben (Ticketprüfung nur für `/ws/live`) |
| **Bug:** `Preferences::getString()` liefert die Länge inkl. NUL, daher wurden API-Token und AP-Passwort bei jedem Boot neu erzeugt | behoben. Über 3 Neustarts stabil, geprüft nur per SHA-256-Präfix (Werte nie ausgegeben) |
| **Bug:** Fallback-AP startete nach 35 s statt 60 s (Unterlauf bei vorzeichenloser Zeitdifferenz) | behoben |
| Verbindungsaufbau nach Neustart: zuvor zweimal 30-s-Timeout (Treiber meldete 202 `AUTH_FAIL`, ohne erneut zu versuchen) | schneller Wiederholversuch nach 2 s (max. 3) und Protokollierung des Trennungsgrunds. Danach 4 von 4 Neustarts in 1–2 s verbunden |
| Bestätigte Konfiguration bleibt über Neustarts erhalten | bestanden (4 Neustarts) |
| `GET /health` ohne Auth; `/status` ohne oder mit falschem Token | 200 / 401 / 401 |
| 501 (Aufzeichnungen; MQTT seit 0.5.0 implementiert), 405 (falsche Methode), 404 (unbekannt, Telegramm nicht im Puffer), 428 (Reset ohne Bestätigung), 413 (Body > 2 KB), 400 (kaputtes JSON), 422 (S1 nicht implementiert) | alle korrekt, mit `request_id` |
| `/api/v1/openapi.json` (34 Pfade), Startseite gzip | 200 |
| WebSocket ohne Ticket | abgelehnt (404) |
| WebSocket mit Einmal-Ticket, 25 s | hello 1, status 13, statistics 3, ping 2, Sequenzlücken 0 |

### Lasttest (Spezifikation Abschnitt 14) – `tools/load_test.py`

Last: 2 HTTP-Poller (~5 req/s gemischt: status, telegrams, meters, statistics, network) und 3 WebSocket-Clients,
davon 1 „langsamer“, der nie liest. Gerät im Heim-WLAN (STA, −48…−51 dBm), AP aus.

| Lauf | Dauer | Frames | CRC ok | Overruns | Queue-Verluste | Timeouts | Reinits | Radio-Fehler | IRQ-Latenz max | RX-Lücke max | Heap min |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Basis 1: nur USB (Messung 1) | 1802 s | 5 169 | 86,1 % | 0 | 0 | 0 | 0 | 0 | 45 µs | 199 µs | – |
| Basis 2: AP aktiv, ohne Clients | 120 s | 418 | 85,8 % | 0 | 0 | 0 | 0 | 0 | 50 µs | 201 µs | 141 KB |
| Last 1 (vor Fix) | 603 s | 1 956 | 82,8 % | 0 | 0 | 0 | 0 | **1** | 208 µs | 764 µs | 81 KB |
| Last 2 (nach Fix) | 303 s | 1 021 | 83,7 % | 0 | 0 | 0 | 0 | 0 (1 Retry) | 58 µs | 297 µs | 93 KB |

Bewertung:
* **Keine intern verursachten Funkverluste unter Last:** 0 FIFO-Overruns, 0 Queue-Verluste, 0 Timeouts.
  Die Frame-Rate unter Last (195/min bzw. 202/min) liegt nicht unter der Basis (172/min).
* Die CRC-Quote ist unter Last 2–3 Prozentpunkte niedriger. Sie bezieht sich auf alle Sender in der Umgebung,
  und die Messungen liefen zu verschiedenen Uhrzeiten mit wechselnder Senderzusammensetzung. Ein Lasteffekt ist
  daraus **nicht** belegbar und auch nicht auszuschließen. Ein kontrollierter Vergleich (abwechselnde Last-/Ruhephasen)
  steht noch aus.
* **Gefundener Fehler:** Die Warteschleife auf den PLL-Lock konnte bei Unterbrechung des Tasks einen falschen Timeout
  melden (1 von etwa 2 000 RX-Neustarts unter Last). Behoben: abschließende Prüfung nach dem Timeout, µs-Zeitbasis,
  ein Sofort-Wiederholversuch, Ursache wird getrennt gezählt (`arm_retries`, `last_failed_arm.reason`).
* HTTP-Antwortzeiten (ms) p50 / p95 / p99 / max: Lauf 1: 81 / 461 / 1 271 / 1 969, Lauf 2: 71 / 199 / 294 / 528.
  1 Timeout bei 2 996 Anfragen in Lauf 1. Kein 429.
* WebSocket: Die lesenden Clients erhielten alle Ereignisse ohne Sequenzlücke, auch das eigene Telegramm in Lauf 1.
  `ws_events_dropped` = 0. **Einschränkung:** Der nicht lesende Client wurde vom TCP-Empfangspuffer des PCs
  aufgefangen (~100 KB in 10 min). Der Verwerfungspfad bei voller Queue ist damit noch nicht praktisch ausgelöst worden.
* Das Heap-Minimum sinkt unter Last auf 81 KB (ESPAsyncWebServer-Puffer). Beobachten, 24-h-Soak steht aus.

## 2026-12-01 – Firmware 0.3.0: Geräteliste, Zugriffsmodus, Menü (Nutzeranforderungen)

| Test / Befund | Ergebnis |
|---|---|
| `GET /access` ohne Token; im Modus `open`: status, meters, devices, statistics, telegrams, WS-Ticket ohne Token | alle 200 |
| Geschützte Aktionen ohne Token: restart, network/confirm, PUT /access | 401. Mit Token: Durchgriff auf die Fachlogik (409 „keine Transaktion“) |
| **Bug:** `/devices` mit 32 Einträgen/Seite unter parallelen Anfragen: Heap erschöpft, `bad_alloc`, abort, 3 Abstürze, **Safe Mode griff korrekt** | behoben: 16 Einträge/Seite, schlankere Felder, Antwortpuffer exakt vorab dimensioniert, Speicherwächter (503 statt Absturz), Seitenkopie statt Tabellenkopie |
| **Bug:** `network`-Befehle hingen im Safe Mode (Netzwerk nicht initialisiert) | behoben (`unavailable`) |
| Stresstest 4 min: Geräteseite in Dauerschleife und Lasttest (2 Poller, 3 WS, 1 davon langsam) | 2 944 Anfragen, 0 Fehler, 0×503, kein Absturz; Funk 0 Overruns/Verluste, IRQ-Latenz max. 56 µs; Heap min. 60 KB |
| Regression nach Kapazität 192 (2 min, gleiche Last) | 0 Fehler, kein Absturz, Heap min. 84 KB, HTTP p99 213 ms |
| Geräteliste am Referenzstandort | nach 4 min 119 Geräte: 110 Rauchmelder (EIE), 4 Wasserzähler (QDS), 2 Funkkonverter (QDS), 2+1 TCH |
| Menü am PC ein-/ausklappen (wird gespeichert); am Handy über ☰ öffnen, schließen per ✕, Klick daneben, Esc und Linkauswahl | bestanden (Browser, 375 px Emulation) |
| **Bug:** Breite Tabellen drückten die Seite am Handy in die Breite (Grid-Element ohne `min-width: 0`) | behoben: keine horizontale Seiten-Scrollleiste mehr (scrollWidth = 375) |

## 2026-12-01 – Firmware 0.4.0: Verbrauchswerte (EN 13757-3)

| Test | Ergebnis |
|---|---|
| Unit-Tests gesamt (wmbus 17, davon 5 neu für Datensätze; netutil 7) auf dem Board | **24/24 bestanden**. Zwei Fehler lagen im Testcode und wurden dort behoben: falsch kodiertes synthetisches Jahr, falsch gezählte Datensatzanzahl |
| Eigener Zähler 12345678 (C1, Mode 0) | Hauptwert Volumen in m³ und Zähleruhr dekodiert; alle 8 Datensätze lesbar (`records_status: ok`) |
| Geräteliste nach ~5 min, 153 Geräte | 10 Wasserzähler mit Wert; 116 Rauchmelder `key_required` (Mode 5); 6 Geräte `unsupported_format` (herstellerspezifische CI); übrige bisher nur mit CRC-Fehler empfangen |
| Funk während der Messung | 0 Overruns, 0 Queue-Verluste; Heap min. 86 KB, Stack-Reserve Processor 3,2 KB |
| Display-Abgleich eigener Zähler (Nutzer, 2026-12-01 abends) | **bestätigt**: dekodierter Stand passt zur Display-Anzeige, Einheit m³ und Skalierung (VIF 0x13, Liter) korrekt |
| Offen | Gegenprüfung mit wmbusmeters (zweite unabhängige Implementierung) |

## 2026-12-01 – Firmware 0.4.x: Stände eigener Zähler über Neustarts

| Test | Ergebnis |
|---|---|
| Zähler 12345680/12345681 hinzugefügt (QDS-Filter) | ok |
| **Bug:** Name mit Latin-1-Umlaut (aus der Git-Bash) gespeichert, `/meters` lieferte ungültiges JSON | behoben: UTF-8-Prüfung bei add/rename, Kürzen ohne Zerschneiden von Mehrbyte-Zeichen; Namen korrigiert |
| Erster Stand nach Boot wird sofort gesichert | ok: 1 Flash-Schreibvorgang, Dauer 5,5 ms, 0 FIFO-Overruns |
| **Bug:** API/UI zeigten den wiederhergestellten Stand nicht, solange seit dem Boot kein Telegramm kam (`count == 0`) | behoben |
| Harter Reset ohne vorheriges Sichern (Reset nach dem Flashen) | Stand wiederhergestellt (`value_restored: true`), Empfangszeit UTC und Alter korrekt, Zähleruhr unverändert |
| Kontrollierter Neustart (`POST /system/restart`) | vorab gesichert (Code-Pfad), Wiederherstellung wie oben |
| Beobachtung | 12345678/80/81 wurden über ~25 min nach dem Update nicht empfangen, 12345679 schon. Ursache noch offen (siehe ANALYSIS.md) |

## 2026-12-02 – Bedienbarkeit: Hinzufügen, Umbenennen, Entfernen

| Test / Befund | Ergebnis |
|---|---|
| Alle 4 eigenen Zähler empfangen; 12345678 nach Sendepause wieder mit −29,5 dBm | ok, das starke Signal ist kein Problem (lange Schlafzeiten des Zählers) |
| **Bug (UX):** Aktionsknöpfe der Geräteliste lagen außerhalb des sichtbaren Bereichs; `prompt()`/`confirm()` können in manchen Browsern stumm unterdrückt werden | behoben: Aktion in der ersten Spalte, Wert direkt hinter Medium, eigene Dialogfenster für alle Eingaben und Bestätigungen |
| Browser-Test mit synthetischer ID 00000001: hinzufügen (API), umbenennen mit Umlaut (UI), entfernen mit Bestätigung (UI) | bestanden |
| **Bug:** Stände von Zählern, die kurz vor einem Reset ihren ersten Wert bekamen, gingen wegen der 15-min-Drossel verloren | behoben: erster Wert je Zähler und Boot wird sofort gesichert (höchstens 1 Schreibvorgang pro Zähler) |
| Sofortiges Sichern beim ersten Empfang nach Boot | 1 Zähler empfangen, sofort geschrieben (8,7 ms, 0 Overruns). Mehrere Zähler hintereinander wurden nicht vollständig beobachtet, weil die Prüfung zum Feierabend abgebrochen wurde |

## 2026-12-02 – Firmware 0.5.0: MQTT und Home-Assistant-Discovery

| Test | Ergebnis |
|---|---|
| Build ohne Warnungen im eigenen Code; Flash 81,8 %, RAM 36,0 % | ok |
| Flash über COM7, Neustart; Zählerstände aus NVS wiederhergestellt | ok |
| Verbindungstest (Job) gegen nicht vorhandenen Broker 192.168.1.250 | `tcp_connect_failed` nach 3,0 s |
| Verbindungstest mit nicht auflösbarem Namen | `dns_failed` nach 0,1 s |
| Validierung: ungültiger Host, Topic-Präfix mit `#`, „aktiv“ ohne Broker | jeweils `invalid_argument` mit Meldung |
| MQTT aktiv mit unerreichbarem Broker: Backoff 5 s → 10 s → …; Funk währenddessen | 0 FIFO-Overruns, 0 Queue-Drops, 0 Radio-Fehler |
| Echter Broker (EMQX im LAN; Daten vom Nutzer in der Weboberfläche eingetragen): verbunden nach 3 Fehlversuchen während der Eingabe, danach stabil | 1 Verbindung, 0 Abbrüche, 73 Nachrichten in 6,7 min, 0 fehlgeschlagen |
| Home Assistant: Geräte und Entitäten automatisch angelegt (Nutzer bestätigt „daten werden in HA empfangen“) | ok |
| HA-Langzeitstatistik: Zählerstand beider eigener Zähler als `m³`, Einheitenklasse `volume`, `has_sum` (total_increasing); Telegrammzähler und MeterScope-Diagnose ebenfalls | ok (per HA-Recorder abgefragt) |
| Funk während MQTT-Betrieb | 0 FIFO-Overruns, 0 Queue-Drops, 0 Radio-Fehler |

## 2026-12-02 – Firmware 0.5.1: Übernahme aus der Geräteliste

| Test / Befund | Ergebnis |
|---|---|
| Nutzer: Zähler aus „Geräte in Reichweite“ übernommen. Der Eintrag blieb leer und erschien erst nach dem nächsten Telegramm in MQTT/HA. Danach stand „kein Zählwert im Telegramm“, obwohl die Geräteliste einen Stand zeigte | **Ursache:** Die Geräteliste behält den letzten gültigen Wert. Der neue Zählereintrag begann leer, und das Gerät (QDS-Funkkonverter) sendet auch Telegramme ohne Zählwert. Genau zwei solche kamen nach der Übernahme |
| Behebung: Beim Hinzufügen übernimmt der Zähler Kopfdaten, RSSI, letzten Empfang und letzten Stand aus der Geräteliste (`seeded_from_device_list`). MQTT/HA melden ihn sofort an; der Stand wird gesichert | vom Nutzer am echten Gerät bestätigt (Zähler sofort mit Stand in Liste und Home Assistant) |
| Nutzer: Entfernen eines Zählers entfernt das Gerät sofort aus Home Assistant | bestätigt |
| Zählertabelle zeigt das Medium deutsch (wie die Geräteliste) | ok |

## 2026-12-03 – Broker-Ausfall, Firmware 0.5.2

| Test / Befund | Ergebnis |
|---|---|
| Nutzer: Gerät lief über Nacht ohne Auffälligkeiten | Bei der Abfrage am Morgen Laufzeit 11 min, Resetgrund `power_on` (Stromunterbrechung, kein Absturz). Ein durchgehender Nachtlauf ist damit nicht aus Gerätedaten belegt |
| EMQX vom Nutzer heruntergefahren: HA zeigt die Entitäten „nicht verfügbar“ | ok |
| Gerät während des Ausfalls (2,5 min beobachtet) | `tcp_connect_failed`, Backoff 5 → 10 → 20 → 40 → 80 → 160 s, 0 fehlgeschlagene Sendungen, Funk: 0 Overruns, 0 Queue-Drops, 0 Radio-Fehler; Heap stabil ~96 KB |
| Broker wieder gestartet | Gerät nach ≈4 min wieder verbunden (Backoff 300 s), alle Zustände und Discovery neu gesendet, 0 Fehler |
| **Befund:** Nach dem Broker-Neustart zeigte HA das Gerät schon als verfügbar, bevor es verbunden war | Ursache: Der Broker hält das retained `online`. Fährt der Broker selbst herunter, wird kein LWT gesendet. **Behebung:** maximaler Backoff 60 s statt 5 min |
| **Bug:** Health meldete dauerhaft `degraded`, sobald der 32er-Ringpuffer eigener Telegramme überlief (normal im Dauerbetrieb) | behoben: jetzt nur noch als `info`. Neu: Warnung `mqtt_disconnected`, wenn MQTT aktiv und > 5 min getrennt ist; OLED zeigt „MQTT ok/--“ |
| 0.5.2 geflasht: Health `ok`, MQTT sofort verbunden | ok. Backoff-Grenze und Warnung im echten Ausfall noch nicht beobachtet |

## 2026-12-02 – Firmware 0.6.0: Zusatzwerte und QUNDIS-Kurztelegramm

| Test | Ergebnis |
|---|---|
| Build ohne Warnungen im eigenen Code; Flash 82,7 %, RAM 37,3 %; Stack des Processor-Tasks 4096 → 5120 Byte | ok |
| Unit-Tests `test_wmbus` auf dem Board (21 Tests) | 21 bestanden |
| ↳ neu: synthetische Datensätze (Stichtag, Monatswert, VIFE-Durchfluss nicht gemappt, TPL-Status) | bestanden |
| ↳ neu: öffentliche wmbusmeters-Testtelegramme `qwaterv2` (0x78 unverschlüsselt, 0x7A, 0x78 verschlüsselt) | bestanden |
| Eigene Zähler, echte Telegramme 0x7A: Stand, Monatswert mit Datum, Stichtag „nicht gesetzt“, Fehlerdatum leer, Statusbyte 0x00 | ok |
| Eigene Zähler, echte Telegramme 0x78: Stand aus dem Kurztelegramm (`value_source = qds_walk_by`), passend zum vorherigen 0x7A-Stand | ok |
| MQTT nach Flash: 0 Sendefehler, Discovery der Zusatzentitäten gesendet | ok |
| Anzeige der Zusatzentitäten in Home Assistant | offen, Rückmeldung des Nutzers |
| Weboberfläche: Kopfzeile mobil (Design-Knopf rechts, MQTT-Status), Zählerdetails, Telegrammansicht „Ausgewertet“ | ok |

## 2026-12-02 – Firmware 0.7.0: Display-Optionen, WLAN-Fix

| Test | Ergebnis |
|---|---|
| Build ohne Warnungen im eigenen Code; Flash 85,4 %, RAM 37,5 % | ok |
| Board-Display wird über die neuen Einstellungen erkannt (SSD1306 128×64 an 0x3C, SDA 21/SCL 22) | ok |
| I²C-Suche über die API auf den Board-Pins | findet `0x3C`, Display danach wieder aktiv |
| Prüfung: SDA = GPIO 5 (Funk), Taste GPIO 12, Taste GPIO 36 mit Pull-up, keine Seite, `25:00` | jeweils `invalid_argument` mit Begründung |
| Modus „aus nach Zeit“ (8 s): an → nach 10 s aus; „wake“ → an; „next“ → nächste Seite; zurück auf „immer an“ | ok |
| Anzeige auf dem OLED (Seiten, Taste, Nachtmodus, eigene Hardware) | offen, Sichtprüfung durch den Nutzer; eigene Hardware und Taste mangels Aufbau ungetestet |
| **Fehlerfund:** Nach WLAN-Trennung mit Grund 2 (AUTH_EXPIRE) blieb `WiFi.status()` auf WL_CONNECTED; kein Reconnect, HTTP und MQTT bis zum Neustart weg (Funk lief weiter) | behoben: Prüfung zusätzlich über `esp_wifi_sta_get_ap_info` und IP. Danach 3 min stabil; der Reconnect-Pfad ist noch nicht in einer echten Trennung beobachtet |

## 2026-12-02 – Firmware 0.7.1: WLAN nach 36 min nicht mehr erreichbar

| Test | Ergebnis |
|---|---|
| Befund 0.7.0: nach 36 min Station laut Treiber verbunden (IP, −51 dBm, keine Trennung), aber kein ARP/TCP mehr; MQTT `tcp_connect_failed`, PC „Zielhost nicht erreichbar“; Funk lief weiter | reproduziert über USB-Diagnose |
| 0.7.1: `power_save = off`, Gateway-Ping aktiv und beantwortet | ok |
| Dauerbeobachtung 66 min nach Neustart (HTTP alle 30 s) | ok: 130/130 Abrufe, 0 Trennungen, 133 Gateway-Pings beantwortet, 0 Ausfälle, MQTT durchgehend verbunden, Heap min. 50 KB |
| Neuaufbau durch die Gateway-Prüfung in einer echten Störung | noch nicht beobachtet |

## 2026-12-02 – Firmware 0.8.0: SD-Karte und E-Mail (Nachtrag)

| Test | Ergebnis |
|---|---|
| Erster Flash 0.8.0: Absturzschleife bis Safe Mode (OOM-Abbruch in AsyncWebServer/AsyncWebSocket, SD- und Mail-Tasks plus drei FAT-Dateislots ≈ 33 KB) | behoben: Dienste im Loop-Task, ein Dateislot, kleinere Stacks, Webpause während Versand |
| Befund: `ESP.getFreeHeap()` enthält ~41 KB IRAM-Heap (nur 32-Bit-Zugriff); byte-adressierbar frei ~31 KB, Minimum ~18 KB | Speicherwächter der API auf 8-Bit-Heap umgestellt |
| SD-Karte (SDHC 32 GB mit 2-GB-FAT16-Partition) eingebunden, ohne Formatieren | ok |
| Aufzeichnung eigener Telegramme `/meterscope/tel/12345678/2026-12.csv`, Verlauf-API liefert den laufenden Tag | ok |
| TLS-Mailversand | wird mangels RAM sauber abgelehnt (`low_memory`); unverschlüsselter Versand an LAN-Relay ungetestet |
| Tageswechsel, Formatieren, Auswerfen, Download auf Hardware | offen |

## 2026-12-02 – Firmware 0.9.0: Hersteller-, Geräte- und Decodererweiterung

**Ressourcen** (Env `t3_v1_6_sx1276`):

| | vorher (0.8.0) | nachher (0.9.0) |
|---|---|---|
| Statischer RAM | 99 236 B | 99 580 B (+344 B) |
| Flash (App, 1,9-MB-Slot) | 1 386 289 B (70,5 %) | 1 473 281 B (74,9 %, +87 KB) |
| Geräteliste je Eintrag (Heap, 192 Einträge) | 112 B | 112 B (`static_assert`) |
| Weboberfläche (gzip, LittleFS) | – | 58 KB von 128 KB |

**Unit-Tests auf dem Board:**

| Test | Ergebnis |
|---|---|
| `test_wmbus` (bestehende Parser-/Decoder-Tests, Regression) | 21/21 bestanden |
| `test_netutil` (Regression) | 7/7 bestanden |
| `test_catalog`: AES-128 FIPS-197, Katalog (QDS Q water → Stufe 6, EIE → Rauchmelder), Ei6500-Einzelwerte, Techem MK Radio 3 (Stände, Stichtag, Datum), unbekanntes Herstellerformat ≠ „verschlüsselt“, falscher Schlüssel → `decryption_failed` | 7/7 bestanden |

**Referenztest** gegen 467 öffentliche Testtelegramme von wmbusmeters
(`test/test_catalog`, Ergebnis in `tools/catalog/reftest_results.json`):

| Prüfung | Ergebnis |
|---|---|
| Kopf → richtige Gerätefamilie | 374 richtig, 0 falsch zugeordnet; 93 Telegramme gehören zu anderen Gerätetypen derselben Testsammlung |
| Mit veröffentlichtem Testschlüssel entschlüsselt (Mode 5, QUNDIS) | 32 ok, 1 abgelehnt (sanxing: Inhalt beginnt nicht mit 2F 2F) |
| Hauptwert = Wert von wmbusmeters | 127 von 209 vergleichbaren Telegrammen |
| nicht vergleichbar: Kopf meldet Verschlüsselung, Test ohne Schlüssel (vorab entschlüsselte Simulation) | 151 |
| Abweichungen der MeterScope-eigenen Decoder | 0 |
| Messwerte gesamt (Werteliste) | 2191, kein Absturz, keine Bereichsverletzung |

Die 82 Abweichungen betreffen Formate ohne MeterScope-Decoder
(z. B. Apator, IZAR/PRIOS, Kamstrup-Kompaktrahmen, Schneider iEM3000 mit
anderem CI) oder Geräte, bei denen der generische Decoder einen anderen
Datensatz als Hauptwert nimmt (bfw240radio, itronheat, supercal,
qheat_55_us). Diese Familien stehen deshalb auf Stufe 3.

**Unterstützungsstufen der 139 Familien:** Stufe 3: 38, Stufe 4: 66,
Stufe 5: 34, Stufe 6: 1 (siehe [COMPATIBILITY.md](../COMPATIBILITY.md)).

**Befund aus den Referenzdaten:** Bei QUNDIS-Funkmodulen (Typ 0x37) muss der IV
des Kurztelegramms aus der Enhanced-ID des Zählers gebildet werden; mit der
Moduladresse ergab sich ein falscher Stand (3052 statt 3061 kWh). Umgesetzt.

**Auf dem Gerät (Board COM7, 192.168.1.50):**

| Test | Ergebnis |
|---|---|
| Flash 0.9.0, Boot, WLAN, MQTT | ok |
| Geräteliste (192 Geräte, nur zusammengefasst ausgewertet, keine Kennungen): Familie eindeutig erkannt bei Ei6500 (123), Q water (38), Q heat (6), FHKV data III/IV, MK Radio 3/4a, Q smoke, ista Wasserzähler; unbekannte Techem-Varianten mit Geräteart (Stufe 2) | ok |
| Dekodierung realer Telegramme fremder Geräte in Reichweite (nur Status gezählt): Techem FHKV data III 4/4, MK Radio 3 1/1, QUNDIS Q heat 5/6, Q water 36/38 „decoded“; Ei6500 verschlüsselt → „Schlüssel fehlt“ | ok |
| Eigener Zähler 12345678: Q water 5.5, Stufe 6, unverschlüsselt | ok |
| Weboberfläche: Kompatibilitätsseite, Gerätefilter, Schlüsseldialog (abgebrochen, kein Schlüssel gespeichert) | ok |
| **Fehlerfund:** Abstürze (`bad_alloc`) im Webserver bei offener Oberfläche (Antwortpuffer, WebSocket-Puffer, Header) → Safe Mode | behoben bzw. entschärft, siehe [D23](DECISIONS.md) |
| Nach D23: 7 min Normalbetrieb (Oberfläche offen, 2 Live-Ansichten) + 7 min Stresslast (Abfrageschleife ohne Pause) | kein Neustart; 1 829 Anfragen ok, 7 × 503; Heap 8-Bit frei ~30 KB (vorher ~25 KB), Minimum 2,3 KB |
| Funk während aller Lasttests | 0 FIFO-Überläufe, 0 Queue-Verluste, IRQ-Latenz max. 329 µs |
| Schlüssel eines eigenen Zählers (Mode 5 / Q-Kurztelegramm) mit echtem Gerät | offen – kein Schlüssel vorhanden |

### Offene Punkte (Stand 2026-12-02)
* MQTT: WLAN-Ausfall, HA-Neustart (Birth-Message), Warnung `mqtt_disconnected` und 60-s-Backoff im echten Ausfall; TLS
* 24-h-Soak-Test ohne Umstecken (Laufzeit, Heap-Minimum, Zähler)
* SD-Logging, OTA, getrennter Werksreset
* DHCP → statisch → DHCP mit Neustart, WLAN- und Router-Ausfall, 24-h-Soak-Test
* S1-Empfang, Gegenprüfung des Decoders mit wmbusmeters
* OLED-Darstellung (Ausrichtung, Lesbarkeit) vom Nutzer bestätigen lassen
* Langsamer WebSocket-Client: Verwerfungspfad bei voller Queue praktisch auslösen

## 2026-12-02 – Firmware 0.9.1: Weboberfläche ohne PSRAM (PLAN_HARDWARE Phase 0)

Testgerät T3 V1.6 (ESP32-PICO-D4, kein PSRAM), Env `t3_v1_6_sx1276`. Statischer RAM unverändert
(99 620 B), Flash 1 473 849 B (75,0 %). Weboberfläche (gzip) 61 KB von 128 KB.

**Ausgangslage 0.9.0** (53 min Laufzeit, 1–2 Live-Ansichten): Byte-Heap-Minimum seit Start **428 B**;
`GET /telegrams?limit=8` lieferte einmal nur 5,5 KB und hing dann 120 s, beim zweiten Versuch 503;
79 Ablehnungen wegen Speicher, 31 verworfene Live-Ereignisse.

**Größe der Telegrammliste** (eigenes QDS-Telegramm, je Telegramm):

| Form | Größe |
|---|---|
| vollständig (`limit=1`, bisher von der Oberfläche genutzt) | 2 557 B |
| `records=0` | 1 423 B |
| `brief=1` (Oberfläche, Live-Ereignis) | 1 078 B (inkl. Hülle) |
| Detail `GET /telegrams/{seq}` | 3 333 B |

Das Planziel „8 Telegramme < 3 KB“ war zu knapp geschätzt: Den Großteil machen die ausgewerteten
Zusatzwerte aus, nicht die Record-Liste. Deshalb lädt die Oberfläche in Seiten zu 4 (≈ 4,3 KB).

**Browser** (eingebauter Browser, Chromium):

| Prüfung | Ergebnis |
|---|---|
| Seite + Dashboard nach Neuladen | < 1,3 s, alle Anfragen 200, keine 503 |
| Zweites Laden | `app.css` aus dem Cache (0 B), `Cache-Control: immutable` für `/a/` |
| 3 gleichzeitig sichtbare Ansichten | älteste erhält Close-Code 4001 und bleibt auf „pausiert – fortsetzen“; kein gegenseitiges Verdrängen |
| Neuladen bei 3 offenen Ansichten | nach < 1 s live, alle Anfragen 200 |
| Alte, nicht neu geladene Tabs (0.9.0-Code) | verbinden sich weiter nach 1 s neu und verdrängen; nach Neuladen behoben |

**Heap-Messung** (Logger je Minute, `/diagnostics`; auf Nutzerwunsch verkürzt, **nicht 1 h**):

| Lauf | Dauer | Live-Ansichten | Byte-Heap-Minimum | 503 | WS verworfen |
|---|---|---|---|---|---|
| 0.9.1, nach Neustart | 20 min | 1–2 + Neuladen/3-Ansichten-Test | 10,8 KB bis zum ersten eigenen Telegramm, danach **4,7 KB** | 2 | 2 |
| 0.9.1 + gestaffelte MQTT-Discovery | 9 min | 1–2 | **16,7 KB** (inkl. 2 eigene Telegramme) | 0 | 0 |
| derselbe Lauf, weiter bis 19 min (Nachtrag) | 19 min | 1–2, Browsertests mit 3 Ansichten | **2,9 KB** ab Minute 11 | 0 | 0 |

Der Einbruch im ersten Lauf fiel genau auf das erste eigene Telegramm nach dem Start: Dann sendet der
MQTT-Dienst die Home-Assistant-Discovery (34 Nachrichten) direkt hintereinander, und gleichzeitig lädt
das Dashboard neu. Seitdem wartet der MQTT-Task 40 ms nach jeder Discovery-Nachricht. Bei gleicher
Discovery-Menge blieb das Minimum bei 16,7 KB. Einschränkung: Im zweiten Lauf war überwiegend nur eine
Live-Ansicht verbunden, im ersten zwei.

**Nachtrag (beim Start von Phase 1 ausgewertet):** Der zweite Lauf lief nach dem eingetragenen 9-Minuten-Wert
weiter. In Minute 11 fiel das Byte-Heap-Minimum auf 2,9 KB, in derselben Minute kamen 53 HTTP-Anfragen
(Neuladen mehrerer Ansichten bei den Browsertests). Es gab keinen Absturz, keine 503 und keine verworfenen
Ereignisse, aber das Ziel ≥ 8 KB ist damit **nicht** erreicht. Mit 0.9.2 reproduziert, siehe dort.

**Funk** in allen Läufen: 0 FIFO-Überläufe, 0 Queue-Verluste, IRQ-Latenz max. 34–170 µs (vorher 159 µs).

**Abnahme Phase 0:**

| Kriterium | Stand |
|---|---|
| Dashboard < 2 s, auch mit mehreren Ansichten | erfüllt (< 1,3 s) |
| kein 503 bei normaler Bedienung | erfüllt im zweiten Lauf; im ersten 2× beim Discovery-Burst (behoben) |
| kein gegenseitiges Verdrängen | erfüllt mit neuem Code |
| Byte-Heap-Minimum ≥ 8 KB über 1 h | **nicht erfüllt**: 16,7 KB über die ersten 9 min, aber 2,9 KB beim Neuladen mehrerer Ansichten (Nachtrag); 1-h-/Soak-Messung offen |
| Funk unverändert | erfüllt |

## 2026-12-02 – Firmware 0.9.2: Hardwareerkennung und Fähigkeitsmeldung (PLAN_HARDWARE Phase 1)

Testgerät T3 V1.6, Env `t3_v1_6_sx1276`. RAM statisch 99 652 B (30,4 %), Flash 1 479 553 B (75,3 %).
Alle vier Envs (`t3_v1_6`, `t3_v1_3`, `ttgo_lora32_v1_0`, `ttgo_lora32_v2_0`) bauen; geflasht und geprüft
nur `t3_v1_6`.

**`GET /api/v1/capabilities`** (2 152 B, 71 ms) auf dem Board:

| Bereich | Ergebnis |
|---|---|
| Inventar | ESP32-PICO-D4 rev 1, 2 Kerne, 240 MHz, Flash 4 MB, PSRAM 0; Byte-Heap 30 s nach dem Start 37 112 B frei, größter Block 27 636 B (nach dem zweiten Start: 27 KB / 24 KB) |
| Erkennung | SX1276 RegVersion 0x12 erkannt, OLED erkannt, SD `mounted` |
| `available` | radio_rx, mode_c1, mode_t1, payload_decoding, device_list, usb_serial, wifi, http_api, websocket, web_ui, oled, sd_logging, history, mqtt, home_assistant_discovery |
| `not_built` | mode_s1, mqtt_tls, ota, battery (Akku-ADC im Profil, Messung nicht kalibriert) |
| `insufficient_memory` | email_tls: „TLS braucht ca. 60 KB freien RAM (Block 34 KB); nach dem Start frei: 31 KB, größter Block 23 KB, kein PSRAM“ |
| `disabled` | email (vom Nutzer aus) |

Die Systemseite zeigt „Erkannte Hardware“, die Funktionsliste mit Status und Grund und den Byte-Heap
(frei, größter Block, Minimum). Nur als Code-Pfad, nicht auf Hardware geprüft: fehlender SD-Slot, fehlendes
Display, nicht antwortender Funkchip, abgesicherter Modus.

**Heap unter Neuladen-Last** (Logger je Minute, 15 min; bis 23:08 lief zusätzlich der alte Logger aus dem
0.9.1-Test, also doppelte Abfragen):

| Zeitpunkt | Last | Byte-Heap-Minimum | 503 | WS verworfen |
|---|---|---|---|---|
| Start bis 1 min | 1 Ansicht | 26,6 KB | 0 | 0 |
| ~23:00 | 3 Ansichten nacheinander neu geladen, Seitenwechsel Telegramme/Geräte/System | 7,9 KB | 0 | 0 |
| ~23:01 | 3 Ansichten gleichzeitig neu geladen | **5,6 KB** | 3 | 2 |
| danach 13 min | 1–2 Ansichten | unverändert 5,6 KB; frei stabil 33,2–33,9 KB | 0 | 0 |

Nach dem Lastspitzen-Test blieb der größte freie Block bei 14,8 KB (vorher 27–35 KB): Der Heap ist danach
fragmentiert. Kein Absturz, keine HTTP-Fehler außer den 503 der Speicherschutz-Abweisung. Die API-Antworten
selbst sind klein (`/diagnostics` 2,4 KB, `/devices?limit=8` 4,6 KB, `/capabilities` 2,2 KB); die Spitzen
entstehen durch mehrere gleichzeitig ladende Seiten. Netzwerkprotokoll des Browsers dazu: Die Geräteseite
lädt die ganze Liste (160 Geräte) in 20 Anfragen zu je ~4,6 KB, und beim Neuladen der Systemseite kommen
`/system`, `/diagnostics` und `/logs` doppelt (Seite + Start der Oberfläche). Dabei gab es neben 503 auch
eine abgeschnittene Antwort (`ERR_CONTENT_LENGTH_MISMATCH` bei `/diagnostics`). Welcher Anteil die Spitze
verursacht, ist nicht einzeln gemessen.

**Funk:** 0 FIFO-Überläufe, 0 Queue-Verluste, IRQ-Latenz max. 110 µs.

**Bewertung:** Phase 1 erfüllt (nur Erkennung und Meldung, keine Verhaltensänderung). Das Heap-Ziel aus
Phase 0 (≥ 8 KB) wird beim Neuladen mehrerer Ansichten weiter verfehlt. Ohne solches Neuladen lag das
Minimum seit der gestaffelten MQTT-Discovery über 8 KB (16,7 KB in 0.9.1, 26,6 KB in 0.9.2), allerdings nur
über kurze Abschnitte gemessen.

### Nachbesserung 0.9.2: weniger Startabrufe, Grenze für gleichzeitige Antworten

Änderungen (ohne Funktionsverlust):

- Die Oberfläche startet mit einem `/status` statt `/system` + `/network` + `/status`; `/status` liefert dafür
  zusätzlich `board_name` und `network.transaction_state`.
- Die Systemseite lädt `/system` nicht mehr separat (steckt in `/diagnostics`).
- Server: höchstens 3 JSON-Antworten auf GET-Anfragen gleichzeitig im Speicher; weitere bekommen 503 und die
  Oberfläche wiederholt sie (bis 4×). Aktionen (POST/PUT/DELETE) sind ausgenommen.
- Die Geräteseite lud ihre Teilseiten schon vorher nacheinander, nicht parallel (Annahme von oben korrigiert).

Gleicher Neuladen-Test, 15 min Logger:

| Zeitpunkt | Last | Byte-Heap-Minimum | 503 | WS verworfen |
|---|---|---|---|---|
| Start | – | 32,1 KB | 0 | 0 |
| +1 min | 3 Ansichten nacheinander neu geladen, Seitenwechsel (wie oben, dort 7,9 KB) | **8,6 KB** | 0 | 0 |
| +2 min | 3 Ansichten gleichzeitig neu geladen (oben 5,6 KB mit 3 × 503), Geräteliste 77 Einträge | **8,6 KB** (unverändert) | 0 | 0 |
| +4 min | 3 Ansichten gleichzeitig neu geladen, eine davon auf der Geräteseite, Geräteliste 134 Einträge (härter als oben) | **6,8 KB** | 0 | 0 |
| danach 11 min | 1–2 Ansichten | unverändert; frei stabil 33,5–33,9 KB | 0 | 0 |

Die neue Antwortgrenze hat in keinem Durchgang gegriffen (0 Abweisungen). Der Rest der Spitze kommt also nicht
von zu vielen gleichzeitigen Antwortpuffern. Größter freier Block nach der ersten Runde 15,9 KB (Start 34,8 KB).
Funk: 0 FIFO-Überläufe, 0 Queue-Verluste, IRQ-Latenz max. 101 µs.

**Stand Heap-Ziel ≥ 8 KB:** Neuladen mehrerer Ansichten ohne Geräteseite: erfüllt (8,6 KB). Gleichzeitiges
Neuladen von 3 Ansichten mit voller Geräteliste: weiter verfehlt (6,8 KB), aber ohne 503 und ohne verworfene
Ereignisse.

## 2026-12-03 – Firmware 0.9.3: Zentraler Speicherplan (PLAN_HARDWARE Phase 2)

Testgerät T3 V1.6, Env `t3_v1_6_sx1276`. RAM statisch 95 132 B (29,0 %, vorher 99 652 B), Flash 1 482 833 B
(75,4 %). Alle vier Envs bauen; geflasht und geprüft nur `t3_v1_6`.

**Speicherplan auf dem T3** (`GET /capabilities` → `resources`): Stufe `no_psram`, Quelle `auto`, Puffer im
internen RAM. Geräteliste 160 (16 640 B), Telegrammspeicher 24 (8 736 B), Live-Ansichten 2, Telegramme je
Seite 8, Geräte je Seite 8, gleichzeitige Antworten 3, Webserver-Reserve 12 KB frei / Block 4 KB,
WS-Warteschlange 8 (Build-Konstante). Das sind genau die Werte bis 0.9.2. Prüfungen: `/devices?limit=50` liefert
8, Geräteseite zeigt alle 136 Geräte, Systemseite zeigt das Panel „Speicherplan“.

Der statische RAM sinkt um 4,5 KB, weil die Seitenpuffer der API jetzt einmal beim Start aus dem Heap kommen;
der Gerätepuffer hat dabei 8 statt bisher 16 Einträge (genutzt wurden schon vorher höchstens 8), das spart
~0,9 KB. Byte-Heap 11–16 s nach dem Start: 39,6 KB bzw. 36,8 KB (0.9.2: 36,7 KB).

**Gleicher Neuladen-Test**, 15 min Logger:

| Last | 0.9.2 (nach Nachbesserung) | 0.9.3 |
|---|---|---|
| 3 Ansichten nacheinander neu geladen, Seitenwechsel | 8,6 KB | **10,9 KB** |
| 3 Ansichten gleichzeitig neu geladen | 8,6 KB | **10,9 KB** |
| dasselbe mit voller Geräteliste (135 Geräte), eine Ansicht auf der Geräteseite | 6,8 KB | **7,3 KB** |

Kein 503, keine verworfenen Live-Ereignisse, danach frei stabil 34,3–34,5 KB, größter Block 22,5 KB
(0.9.2: 15,9 KB).

**Funk:** 0 FIFO-Überläufe, 0 Queue-Verluste. IRQ-Latenz max. 267 µs (in der Lastrunde) und 323 µs (später
ohne Weblast, um das dritte eigene Telegramm) – höher als in den vorigen Läufen (101–170 µs). Ursache nicht
ermittelt; der Speicherplan ändert am Funkpfad nichts (gleiche Puffer, gleicher Speicherbereich). Zum
Vergleich: Der 64-Byte-FIFO des SX1276 läuft bei C1 (100 kbit/s) frühestens nach ~5 ms voll.

**Bewertung Phase 2:** Abnahme auf dem T3 erfüllt (gleiche Werte, Heap gleich oder besser, alle Envs bauen,
Funk ohne Verluste). Die Stufe `psram` (1000 Geräte, 500 Telegramme, Puffer im PSRAM) ist nur gebaut, nicht
auf Hardware geprüft. Das Heap-Ziel ≥ 8 KB aus Phase 0 bleibt im härtesten Fall knapp verfehlt (7,3 KB).

## 2026-12-03 – Firmware 0.9.4: Funkschnittstelle `radio::Driver` (PLAN_HARDWARE Phase 4, Schritt a)

Testgerät T3 V1.6, Env `t3_v1_6_sx1276`. RAM statisch 95 204 B (+72 B), Flash 1 484 757 B (+1,9 KB). Alle vier
Envs bauen; geflasht und geprüft nur `t3_v1_6`. Reine Umstrukturierung: Der SX1276-Code steckt jetzt hinter
`radio::Driver`, Verhalten und Registerwerte sind gleich.

Nach dem Flashen: `/capabilities` → `hardware.radio.driver` = SX1276, `max_frame_bytes` 440 (kein Chip-Limit),
RSSI ja, IRQ per Interrupt. Selbsttest `pass` (OpMode 4 = FSRX). Registerauszug über USB unverändert
(868,95 MHz, 100 kcps, RxBw 0x02, Sync `543D`). Profile C1T1/C1T1_WIDE unterstützt, S1 nicht.

**Regression** (kurze Messung statt 1 h, gleicher Standort, abends ohne Walk-by):

| | 0.9.3 vorher (12,7 min, ohne Last) | 0.9.4 Ruhe (5 min) | 0.9.4 Last (10 min) |
|---|---|---|---|
| Frames vollständig | 1 191 (94/min) | 488 (98/min) | 963 (96/min) |
| CRC ok | 83 % | 82 % | 84 % |
| eigene Frames / CRC-Fehler eigene | 10 / 0 | 3 / 0 | 8 / 0 |
| FIFO-Überläufe, Queue-Verluste, Timeouts, Reinits, Radio-Fehler | 0 | 0 | 0 |
| IRQ-Latenz max. | 102 µs | 66 µs | 92 µs |
| RX-Lücke nach Frame max. | 225 µs | 263 µs | 263 µs |

Last: `tools/load_test.py --pollers 2 --ws 3 --slow 1`, 603 s. **Bewertung:** keine Funkänderung durch den Umbau,
keine intern verursachten Verluste unter Last. Die IRQ-Latenz von 323 µs aus dem 0.9.3-Lauf trat weder vor dem
Flashen (0.9.3, 102 µs) noch hier auf; sie war ein Einzelwert, die Ursache bleibt offen.

**Nebenbefund Web:** Unter dieser synthetischen Last antwortete der Speicherschutz auf 163 von 2 156 Anfragen mit
503 (`low_memory_rejects` 325, HTTP p50/p95/p99 46/100/135 ms, max. 3 s). Seit 0.9.1 (Antwortgrenze,
Speicherreserve) ist das gewollte Abweisung statt Absturz. Ein Vergleichslauf mit `load_test.py` auf 0.9.1–0.9.3
fehlt, daher ist offen, ob das mehr ist als vorher. Der Treiberumbau berührt den Webpfad nicht.

## 2026-12-03 – Firmware 0.9.5: SX1262-Treiber und Heltec WiFi LoRa 32 V4 (PLAN_HARDWARE Phase 4b und 6)

Testgeräte: T3 V1.6 (`t3_v1_6_sx1276`, COM7, WLAN) und Heltec WiFi LoRa 32 V4 (`heltec_v4_sx1262`, COM8,
natives USB, ohne WLAN, LittleFS nicht hochgeladen). Alle fünf Envs bauen. Heltec: RAM 28,5 %, Flash 21 % von
6,25 MB.

**Heltec – Inbetriebnahme:**

| Prüfung | Ergebnis |
|---|---|
| Funkchip | SX1262 erkannt, Kennung „SX1261 V2D 2D02“, Sync-Register-Schreib-/Lesetest ok |
| Frontend | KCT8103L erkannt (CSD-Ruhepegel HIGH), Empfangsweg mit LNA |
| Registerauszug | Status 0x52 (RX), keine IRQ-/Gerätefehler, RxGain 0x96, Sync `543D` |
| Selbsttest | `pass`, Radio im Empfang |
| OLED | erkannt |
| Speicher | erst `no_psram` (Schwellenfehler, siehe PLAN_HARDWARE Phase 2), nach Korrektur `psram`: 1000 Geräte, 500 Telegramme im PSRAM |
| USB-Kanal | anfangs fehlten Teile langer Antworten (Arduino-ESP32 2.0.17, siehe HARDWARE.md). Nach der Umgehung 288 Antworten (bis 2,8 KB) am Stück fehlerfrei, auch direkt nach Reset |
| Eigene Zähler | per USB eingetragen, bleiben nach erneutem Flashen erhalten |

**Vergleich T3 ↔ Heltec** (kurze Messung statt 1 h: 15,7 min, 19:29–19:45, beide Boards nebeneinander am PC,
Profil C1T1 868,95 MHz, keine Weblast, abends ohne Walk-by). Der T3 lief dabei noch mit 0.9.4, das Heltec mit
dem 0.9.5-Stand; beim T3 ändert 0.9.5 nichts am Funkpfad.

| | T3 (SX1276) | Heltec V4 (SX1262) |
|---|---|---|
| Frames vollständig | 1 093 (70/min) | 844 (54/min) = 77 % |
| CRC ok | 899 (82 %) | 715 (85 %) = 80 % der T3-Menge |
| ungültiger Kopf (`header_invalid`) | 81 | 204 |
| eigener Zähler 12345678 | 1 Frame, −45,5 dBm | 2 Frames, −26/−27 dBm |
| eigener Zähler 12345679 | 1 Frame, −71,5 dBm | 1 Frame, −50 dBm |
| FIFO-Überläufe, Timeouts, Queue-Verluste, Reinits, Radio-Fehler | 0 | 0 |
| IRQ-Latenz max. | 92 µs | 26 µs |
| Heap-Minimum | 41 984 B | 153 684 B (vor PSRAM-Korrektur) |

**Bewertung:**

* Das Heltec V4 empfängt den eigenen Zähler mit gültiger CRC (`verified reception` für C1 auf diesem Board,
  Bestückung KCT8103L). In diesem Lauf hat es ein Telegramm von 12345678 empfangen, das der T3 verpasst hat.
* Insgesamt empfängt es aber nur etwa drei Viertel der Frames des T3 und hat zweieinhalbmal so viele ungültige
  Köpfe. Intern verursachte Verluste gibt es nicht (alle Verlustzähler 0); der Unterschied liegt vor dem
  Treiberausgang (Empfindlichkeit, Synchronisation, Bandbreite, Übersteuerung durch die LNA oder Antenne). Die
  Ursache ist nicht ermittelt.
* Die RSSI-Werte des Heltec liegen etwa 20 dB über denen des T3. Der SX1262 misst hinter der LNA des Frontends;
  die Werte sind deshalb nicht auf den Antennenanschluss bezogen und nicht direkt mit dem T3 vergleichbar.
* Die Antennen sind verschieden: Am Heltec hängt die mitgelieferte, deutlich kleinere Antenne (Angabe des
  Nutzers). Das ist ein naheliegender Grund für die geringere Frame-Zahl und muss vor einer Treiber- oder
  Frontend-Ursache ausgeschlossen werden (Gegenprobe mit getauschten Antennen). Die Messung ist ein
  Nebeneinander-Vergleich, keine Kalibrierung.

Offen: Ursache der geringeren Frame-Zahl (zuerst Antennentausch, dann Vergleichsläufe mit C1T1_WIDE, RX-Gain „power saving“ statt Boost,
abgeschalteter LNA über CTX), S1 auf dem SX1262, GC1109-Bestückung, WLAN und Weboberfläche auf dem Heltec, Lasttest.

**Nachtrag OLED (0.9.5):** Bei der Ersteinrichtung stand das AP-Passwort in der letzten Zeile (y = 54) in 10-px-
Proportionalschrift und war am unteren Rand abgeschnitten und schwer lesbar (Rückmeldung des Nutzers mit Foto vom
Heltec). Neu: eigene Seite „setup“ (nur solange kein WLAN-Client eingerichtet ist, vor den gewählten Seiten) mit
AP-Name als Kopfzeile und dem Passwort in 16-px-Schrift, zwei Zeilen à 7 Zeichen, jedes Zeichen in einer festen
18-px-Zelle. Geprüft: Heltec zeigt 7 Seiten mit `setup` an erster Stelle, der T3 (WLAN eingerichtet) unverändert
6 Seiten. Die Lesbarkeit auf dem Display ist nur vom Nutzer geprüfbar.

## 2026-12-03 – Firmware 0.9.6: WLAN-Einrichtung über den Setup-AP

Anlass: Nutzerbericht (Heltec V4, Einrichtung per Handy über MeterScope-B9F4):
Suche „nicht immer“ erfolgreich, manuelle SSID-Eingabe „funktioniert nicht“.
Testgeräte: Heltec V4 (COM8, nur Setup-AP), T3 V1.6 (COM7/HTTP, im Heim-WLAN).

Befund aus dem Geräte-Log und Nachstellen:

| Ursache | Wirkung | Behebung |
|---|---|---|
| Arduino-`scanComplete()` meldet nach fest 20 × 300 ms = 6 s „fehlgeschlagen“; mit aktivem AP kehrt der Treiber zwischen den Kanälen auf den AP-Kanal zurück, Suchen dauerten teils > 6 s | „Suche fehlgeschlagen“, zufällig (Kontrollmessung alte Firmware: 1 von 3) | eigenes Limit 15 s, Ergebnis erst nach Treiber-Ende abholen; 150 ms je Kanal |
| Suche während eines laufenden Verbindungsversuchs vom Treiber abgelehnt | „fehlgeschlagen“ während Test/Wiederverbindung | Start wird bis 10 s alle 500 ms wiederholt; STA-Versuch wartet, solange eine Suche läuft; Suche erst nach STA-Start |
| SSID von Hand eingetragen, Häkchen „WLAN-Client aktiv“ nicht gesetzt | Gerät testete „STA aus“ (Log: `sta=0`) | Eingabe der SSID setzt das Häkchen; beim Speichern Rückfrage |
| Setup-AP wurde beim Test jeder Kandidatenkonfiguration neu gestartet | Handy flog aus dem AP, Bestätigen schwierig | AP bleibt bei unveränderten AP-Parametern an |
| Bedienung: erfolgreiche Verbindung (Log: IP .148, −52 dBm) wurde nach 28 s verworfen | Einstellungen nicht übernommen | Knopf „Übernehmen“, klarere Hinweise, „Verwerfen“ mit Rückfrage, Seite aktualisiert sich nach Ende |
| Fehlversuch ohne Grund | Nutzer sieht nicht, ob SSID oder Passwort falsch | `transaction.sta_reason` (z. B. 201 Netz nicht gefunden, 202/15/204 Passwort) |
| Link-Check (Gateway-Ping) lief nach Rückfall auf „STA aus“ weiter | unnötige Pings | Ping wird bei jedem Konfigurationswechsel beendet |
| Standard-Hostname `meterscope` auf beiden Boards | Konflikt unter `meterscope.local` | Standard jetzt `meterscope-xxxx` (gespeicherte Konfigurationen unverändert, T3 behält `meterscope`) |
| USB-Serial/JTAG sendet kein Zero-Length-Packet: Antwortzeilen von genau 64 Byte blieben im Host-Treiber hängen | CLI-Zeitüberschreitung bei `network_scan` ab Job-ID 10 (nur USB-Werkzeug) | Zeilen mit Länge ≡ 0 mod 64 bekommen ein `\r` |

Ergebnisse nach der Korrektur:

| Test | Ergebnis |
|---|---|
| Build Heltec V4 und T3 V1.6 | bestanden |
| Heltec, nur Setup-AP: 10 Suchen per USB-CLI | 10/10 mit Ergebnis (17–20 Netze), je ca. 6–7 s; 2 Antworten auf den Startbefehl gingen beim Öffnen des Ports verloren (nur CLI, nicht reproduzierbar: 0/23 bei gezieltem Nachtest) |
| Heltec: 12 Scan-Antworten mit exakt 64 Byte (+`\r`) | 12/12 empfangen |
| Heltec: Kandidat mit nicht vorhandener SSID, 3 Suchen während des Tests | 3/3 erfolgreich; Rückfall `connect_failed`, `sta_reason` 201; AP blieb durchgehend an (kein „AP stopped“ im Log) |
| Heltec: 2 Suchen nach dem Rückfall | 2/2 erfolgreich |
| T3 im Heim-WLAN: 3 Suchen per HTTP | 3/3 (17–20 Netze); Hostname `meterscope` erhalten; Empfang läuft (keine Overruns/Drops) |
| Erfolgreiche Verbindung + „Übernehmen“ über den Setup-AP (Nutzer per Handy, 03.12.2026 abends) | hardware tested: Heltec im Heimnetz (DHCP .148, Kanal 13, RSSI −82 dBm), Hostname vom Nutzer auf `meterscope1` gesetzt, Transaktion bestätigt, Setup-AP aus; danach per HTTP `/status` OK, WLAN-Suche 19 Netze, Weboberfläche 200 |

## 2026-12-03 – Firmware 0.9.7: SX1262 liest den Empfangspuffer seltener

**Änderung:** Der SX1262-Treiber liest den Empfangspuffer während eines laufenden Frames nach der 8-ms-Ruhephase
nicht mehr jede Millisekunde, sondern höchstens alle 12 ms bzw. genau zum erwarteten Frame-Ende. Vorbild:
Kustonium/esphome-wmbus-bridge-rawonly Release 1.32 (dort gemessen: dauernder SPI-Zugriff während des Empfangs
kostet schwache Frames). 12 ms ≈ 150 Byte bei 100 kcps, unter der Grenze von 200 ungelesenen Bytes.

**Kreuzvergleich mit zwei Heltec V4** (kurze Läufe statt 1 h: je 10,6 min, 23:35–23:57, beide Heltecs 10 cm
nebeneinander, alle drei Boards im WLAN und per USB am PC, Profil C1T1, keine Weblast). Zwischen den Läufen wurde
nur die Firmware getauscht, Aufstellung und Antennen blieben gleich. Der T3 (unverändert 0.9.6) dient als Referenz
für die schwankende Funklast. Gezählt: Frames mit gültiger CRC.

| Lauf | T3 | Heltec V4.3 (KCT8103L, COM8) | Heltec V4.2 (GC1109, COM9) |
|---|---|---|---|
| 1 | 613 | 505 = 82,4 % (alter Treiber) | 361 = 58,9 % (neuer Treiber) |
| 2 | 645 | 528 = 81,9 % (neuer Treiber) | 357 = 55,3 % (alter Treiber) |
| `header_invalid` Lauf 1 / 2 | 39 / 23 | 211 alt / 185 neu | 166 neu / 208 alt |

**Bewertung:**

* Effekt des neuen Treibers: V4.3 −0,5 Prozentpunkte, V4.2 +3,6 Prozentpunkte, im Mittel etwa +1,5 Punkte bzw.
  +3 %. Das liegt innerhalb der Zufallsschwankung bei ~350–530 Frames je Lauf (etwa ±5 %), also **kein
  nachweisbarer Unterschied**. Ungültige Köpfe auf beiden Boards mit dem neuen Treiber 12–20 % weniger (Tendenz,
  ebenfalls nicht belastbar). Keine Verluste: FIFO-Überläufe, Timeouts, Queue-Verluste, Reinits, Radio-Fehler 0.
  Die Änderung bleibt drin (Referenzmessung, kein Nachteil, weniger SPI-Last).
* WLAN-Einfluss: Das V4.3 lief am Abend ohne montierte WLAN-Antenne (STA −82 dBm) und erreichte so nur 64 % der
  T3-Menge (Einzelmessung 23:07–23:23, altes Treiberverhalten; mit neuem Treiber 63 %). Ohne WLAN-Verbindung
  waren es zuvor 77 %, mit montierter WLAN-Antenne jetzt 82 %. Eine schwache WLAN-Verbindung kostet auf dem
  Heltec also deutlich Empfang (vermutlich häufigere/längere WLAN-Sendungen nahe der 868-MHz-Antenne).
* Das V4.2 misst bei denselben Zählern rund 30 dB weniger RSSI als das V4.3 10 cm daneben (−60 statt −31 dBm)
  und empfängt nur etwa 70 % der Frames des V4.3. Bauversion oder Standort erklären das nicht; Antennenanschluss
  am V4.2 prüfen (Nutzer). Der GC1109-Zweig ist damit **hardware tested** (empfängt eigene Zähler mit gültiger
  CRC), die Empfindlichkeit ist noch nicht bewertet.
* Verbleibender Abstand V4.3 ↔ T3 (~18 %): Laut Kustonium (Release 1.24) fehlen dem SX1262 die Präambel-
  Fehlertoleranz und die AFC des SX1276; C1-Sender mit unsauberem Signal hört er schlechter. Weitere Kandidaten
  für Kreuzvergleiche: Präambeldetektor 16 statt 8 Bit, Gauß-Filter BT 0,5, GFSK-Registerkorrektur aus RadioLib
  (`fixGFSK`, undokumentiert).

## 2026-12-04 – Firmware 0.9.8: SX1262-Präambeldetektor 16 statt 8 Bit

**Änderung:** `SetPacketParams` mit Präambeldetektor 16 Bit (0x05) statt 8 Bit (0x04). C1 sendet 32, T1 38
Präambel-Chips, 16 Bit lassen also Reserve. Vorbild: Kustonium/esphome-wmbus-bridge-rawonly (Standard 16).
Zum Testen per Build-Flag `MS_SX1262_PREAMBLE_DET` umschaltbar.

**Kreuzvergleich** (je 10,6 min, 00:08–00:33, Aufbau wie bei 0.9.7; der Nutzer hatte vorher die Antenne am V4.2
neu angesteckt, zwischen den Läufen blieb alles unverändert). Frames mit gültiger CRC:

| Lauf | T3 | Heltec V4.3 (KCT8103L) | Heltec V4.2 (GC1109) |
|---|---|---|---|
| 1 | 439 | 457 (8 Bit) | 381 (16 Bit) |
| 2 | 399 | 502 (16 Bit) | 371 (8 Bit) |
| `header_invalid` Lauf 1 / 2 | 39 / 46 | 179 (8) / 125 (16) | 43 (16) / 173 (8) |
| `crc_fail` Lauf 1 / 2 | 190 / 241 | 82 (8) / 105 (16) | 33 (16) / 47 (8) |

**Bewertung:**

* Mit 16 Bit auf beiden Boards mehr gültige Frames: V4.3 +9,8 %, V4.2 +2,7 %. Kreuzvergleich (Verhältnis V4.2 zu
  V4.3, unabhängig von der Funklast): 0,834 gegen 0,739, Effekt etwa **+6 %**. Bei ~370–500 Frames je Lauf ist
  das knapp über der Zufallsschwankung; die Richtung ist auf beiden Boards gleich.
* Deutlich weniger Fehlstarts (ungültige Köpfe): V4.3 −30 %, V4.2 −75 %. Jeder Fehlstart hält den Empfänger
  mindestens 8 ms fest.
* Keine Verluste (Überläufe, Timeouts, Queue, Reinits, Radio-Fehler 0). 16 Bit ist ab 0.9.8 Standard.
* Auffällig: Der T3 hatte in beiden Läufen viele CRC-Fehler (190/241, vorher 100–150) und weniger gültige
  Frames als das V4.3. Ursache unbekannt (nachts andere Sender bzw. Störer?); der T3 wurde nicht verändert. Für
  den Kreuzvergleich spielt das keine Rolle, er nutzt nur das Verhältnis der beiden Heltecs.
* Eigene Zähler: Beide Heltecs empfingen in beiden Läufen 12345678 und 12345679 mit gültiger CRC. Das V4.2 misst
  weiterhin ~30 dB weniger RSSI als das V4.3 (−58,5 statt −27 dBm), auch nach erneutem Anstecken der Antenne.

## 2026-12-04 – SX1262 Gauß-Filter BT 0,5: kein Effekt, bleibt aus

**Test:** Pulsform in `SetModulationParams` 0x09 (Gauß BT 0,5, wie Kustonium) gegen 0x00 (ohne Filter, bisher).
Per Build-Flag `MS_SX1262_PULSE_SHAPE` umschaltbar; Standard bleibt 0x00. Kreuzvergleich wie bei 0.9.8
(je 10,6 min, 00:45–01:09).

| Lauf | T3 | Heltec V4.3 | Heltec V4.2 |
|---|---|---|---|
| 1 | 413 | 497 (ohne) | 385 (BT 0,5) |
| 2 | 151 | 192 (BT 0,5) | 146 (ohne) |

**Bewertung:**

* Verhältnis V4.2 zu V4.3: 0,775 (Lauf 1) gegen 0,760 (Lauf 2), Effekt etwa +1 % – kein Unterschied. Der
  Filter bleibt aus.
* Die Funklast brach zwischen den Läufen ein: Lauf 1 ~39 gültige Frames/min am T3, Lauf 2 von Beginn an nur
  ~14/min (gegen 01:00 senden offenbar viele Geräte seltener). Der Kreuzvergleich gleicht das aus, die
  Aussagekraft von Lauf 2 ist wegen der kleinen Zahl aber geringer (±8 %). Weitere Vergleiche tagsüber messen.
* Keine Verluste (Überläufe, Timeouts, Queue, Reinits, Radio-Fehler 0); eigene Zähler auf beiden Heltecs mit
  gültiger CRC empfangen.

## 2026-12-04 – Heltec V4.2 (GC1109): Frontend ohne Einfluss auf den Empfang

**Frage:** Warum misst das V4.2 so viel weniger RSSI als das V4.3 daneben?

**Methode:** RSSI-Abstand über alle Geräte, die beide Boards empfangen (Gerätelisten im RAM, Mittel aus
Minimum und Maximum je Gerät, ausgewertet lokal, nur der Median der Differenzen ausgegeben). Je Variante
Firmware nur auf dem V4.2 (COM9) getauscht, danach ~6 min gesammelt (01:15–01:50, geringe Funklast).
Steuerlogik vorher geprüft: deckt sich mit dem GC1109-Datenblatt (Empfang: CSD = 1, CTX = 0, CPS egal),
Meshtastic (`variants/esp32s3/heltec_v4/variant.h`) und MeshCore (`variants/heltec_v4/LoRaFEMControl.cpp`).

| Variante am V4.2 | gemeinsame Geräte | V4.2 − V4.3 | V4.2 − T3 |
|---|---|---|---|
| normal (0.9.8: VFEM an, CSD = 1, CPS = 0, CTX über DIO2) | 34 | −36,9 dB | −16,6 dB |
| GC1109 abgeschaltet (CSD = 0) | 40 | −35,8 dB | −15,0 dB |
| DIO2 ohne Funkschalter-Funktion (CTX sicher 0) | 40 | −36,2 dB | −15,1 dB |
| Steuerung wie V4.3 (CSD = 1, GPIO5 = 0) | 43 | −36,0 dB | −14,9 dB |

Zum Vergleich V4.3 − T3: +19,5 bis +20,2 dB (LNA des KCT8103L wirkt).

**Bewertung:**

* Keine Stellung der Steuerpins ändert das RSSI des V4.2 messbar (Streuung ±1 dB). Mit funktionierendem
  LNA (17 dB laut Datenblatt) müsste das Abschalten des GC1109 deutlich schlechter sein als der Normalbetrieb.
  Das Frontend dieses Boards verstärkt also nicht; das Signal erreicht den SX1262 nur stark gedämpft
  (~15 dB unter dem T3 ohne LNA).
* Ein Firmwarefehler ist damit sehr unwahrscheinlich: Die Steuerung entspricht den Referenzen, und die
  Gegenproben zeigen keinerlei Reaktion. Wahrscheinlich ist ein Hardwareproblem (FEM-Versorgung, GC1109 oder
  Antennenpfad/Anschluss). Für einzelne V4.2-Boards ist ähnlich schlechter Empfang öffentlich berichtet
  (MeshCore-Issue 2145), andere Nutzer berichten normalen Empfang.
* Offen (Nutzer): Antennen von V4.2 und V4.3 tauschen. Wandert der Abstand mit der Antenne, liegt es an
  Antenne/Kabel; bleibt er am Board, ist das Board betroffen. Außerdem Aufdruck der Platinenversion und
  Beschriftung des Frontend-Chips ablesen.
* Die Testvarianten waren nur Build-Flags für diesen Versuch und sind nicht im Code geblieben; auf dem V4.2
  läuft wieder 0.9.8.

## 2026-12-04 – Firmware 0.9.9: Aufzeichnung im internen Flash (Heltec V4)

**Ziel:** Telegramme eigener Zähler und Tageswerte ohne SD-Karte dauerhaft speichern, ohne dass der Speicher
überläuft und ohne den Empfang zu stören. Umsetzung siehe [D25](DECISIONS.md).

**Aufbau:** Heltec V4.3 (COM8), neue Partitionstabelle `partitions/meterscope_16MB.csv` mit eigenem
LittleFS-Bereich `mslog` (9 306 112 Byte). Nach dem Flashen der neuen Tabelle wurde das Web-Dateisystem neu
hochgeladen; NVS (eigene Zähler, WLAN, Einstellungen) blieb erhalten. Aufzeichnung für den Test eingeschaltet
(Standard auf Flash: aus).

| Prüfung | Ergebnis |
|---|---|
| Erster Mount ohne Dateisystem | automatisch formatiert (nur weil Block 0/1 keinen LittleFS-Superblock enthielten), danach `mounted` |
| Erster Block-Schreibvorgang (3 Zeilen) | Flush 42 ms, längster Einzelschreibvorgang 11 ms |
| Funk während der Schreibvorgänge | FIFO-Überläufe, RX-Timeouts, Queue-Verluste, Reinits 0; IRQ-Latenz max. 27 µs (danach im Betrieb max. 135 µs) |
| Download Tagesdatei per HTTP | CSV korrekt |
| Überlauftest (Testfirmware `-DMS_FLASH_LOG_FILLTEST`) | synthetische Tagesdateien eines Dummy-Zählers 99999999 à 256 KB, bis weniger als die halbe Reserve frei war: frei 2 784 KB → Aufräumen löschte die 2 ältesten Tagesdateien → frei 964 KB bei Mindestreserve 908 KB; Zustand blieb `mounted`, 0 Schreibfehler, kein Zustand `full` |
| Normale 0.9.9 danach | Testdaten per Format-Aktion gelöscht (201 ms), Schreibintervall wieder 15 min; manueller Flush: 1 Zeile, 55 ms, 0 Fehler |

**Bewertung:**

* Der Überlaufschutz greift: Vor jedem Block-Schreibvorgang wird die Reserve geprüft; fehlt Platz, löscht die
  Firmware die ältesten Tagesdateien (nie die Tageswerte `daily/`). Reicht das nicht, pausiert die Aufzeichnung
  mit Zustand `full`, statt das Dateisystem zu füllen.
* Ein Block-Schreibvorgang dauert 40–60 ms und hat im Test keinen Funkverlust verursacht. Wegen der kurzen
  Laufzeit (~1 h, vom Nutzer gewünschte kurze Tests) ist das kein Nachweis für den Dauerbetrieb.
* Nicht geprüft: Verschleiß über Monate, Stromausfall während eines Schreibvorgangs (LittleFS ist dafür
  ausgelegt, getestet wurde es nicht), T3 mit SD-Karte auf 0.9.9 (der SD-Pfad wurde mit angepasst:
  Kopfzeile nach `stat`, Löschen der ältesten Datei; Regression steht aus).
* Der Testhaken `MS_FLASH_LOG_FILLTEST` bleibt im Code (nur mit Build-Flag aktiv), um den Test zu wiederholen.

## 2026-12-04 – Firmware 0.9.10: Flash-Belastung der Aufzeichnung gemessen und gesenkt

**Frage (Nutzer):** Wie oft wird in den Flash geschrieben, welche Menge ist unbedenklich, muss die Software
angepasst werden?

**Messmethode:** Neue Zähler in `core/flash_wear.cpp` fangen per Linker (`-Wl,--wrap=esp_partition_*`) jede
Lösch- und Schreiboperation der Partitions-API ab und ordnen sie der Aufzeichnung (`mslog`), NVS oder dem Rest
zu. Gezählt werden damit die echten Flash-Operationen einschließlich Kopier- und Metadatenaufwand von
LittleFS. Ausgabe in `GET /storage` → `flash_wear`, in der Oberfläche als „Flash-Belastung“. Heltec V4.3
(COM8), zwei eigene Zähler, tagsüber (~1,2–1,3 eigene Telegramme/min).

Flash-Chip laut JEDEC-ID `684018`: Boya BY25Q128AS (16 MB), Datenblatt: typisch 100 000 Lösch-/Schreibzyklen
je Sektor, 20 Jahre Datenerhalt.

| Lauf | Firmware | Dauer | Schreibblöcke | Zeilen | Blocklöschungen | geschrieben | längster Block |
|---|---|---|---|---|---|---|---|
| A, Intervall 1 min | 0.9.9 | 10 min | 5 | 12 | 13 | 34,7 KB für 3,2 KB Daten | 186 ms |
| B, Intervall 15 min | 0.9.9 | 32 min | 2 | 41 | 39 (17 + 22) | 85,9 KB für 10,9 KB Daten | **1 266 ms** |
| C, 2 × 10 min gesammelt | 0.9.10 | 21 min | 2 | 26 | **6 (3 + 3)** | 16,3 KB für 6,9 KB Daten | **183 ms** |

**Befund 0.9.9:** Etwa eine 4-KB-Blocklöschung je Telegramm, unabhängig vom Intervall. Ursache: Die Telegramme
beider Zähler kommen abwechselnd; bei jedem Wechsel wurde die Datei geschlossen und die andere geöffnet, und
LittleFS kopiert beim Anhängen nach einem erneuten Öffnen den letzten angefangenen Block. Ein
15-Minuten-Block hielt den Flash damit über 1 s beschäftigt.

**Änderung 0.9.10:** Die Zeilen eines Schreibdurchgangs werden in einem 32-KB-Puffer (PSRAM) gesammelt und je
Datei mit einem einzigen Öffnen/Anhängen/Schließen geschrieben. Ergebnis: 3 Blocklöschungen je Block statt
~20, 0,23 statt ~1 Löschung je Telegramm, Blockdauer 183 ms statt bis 1,27 s. Dateien geprüft: je Zähler eine
Kopfzeile, Zeilen in Zeitfolge, keine Dubletten, alle Spalten vollständig. Funkzähler in allen Läufen ohne
Verluste (FIFO-Überläufe, RX-Timeouts, Queue-Verluste, Reinits, Radio-Fehler 0; IRQ-Latenz max. 51 µs).

**Bewertung der Menge (Rechnung, keine Langzeitmessung):**

* Tagesmenge bei zwei Zählern: rund 860 Telegramme (Walk-by 08–18 Uhr alle 112 s, sonst AMR alle 450 s je
  Zähler), also ~96 Blöcke à ~3–4 Löschungen ≈ 300–400 Blocklöschungen am Tag (0.9.9: ~900).
* Die Aufzeichnung verteilt sich über 2 272 Blöcke. Läuft der Bereich voll, löscht die Firmware fortlaufend die
  ältesten Tagesdateien, sodass alle Blöcke nach und nach wiederverwendet werden (LittleFS-Wear-Leveling,
  `block_cycles` 512). Das ergibt ~0,2 Löschungen je Block und Tag; 100 000 Zyklen wären rechnerisch erst nach
  weit über 1 000 Jahren erreicht.
* Unbedenklich ist als Faustwert alles unter ~6 000 Blocklöschungen am Tag: Das hält bei gleichmäßiger
  Verteilung 10 Jahre mit zehnfacher Reserve (nur 10 000 statt 100 000 Zyklen). Der gemessene Betrieb liegt
  bei etwa 5–7 % davon, auch das kleinste Intervall (1 min) bleibt darunter.
* NVS: Die Zählerstände werden höchstens alle 15 min gesichert (~0,5 KB). Gemessen 1 Löschung in 20 min; aus
  der Datenmenge gerechnet ~12 Löschungen am Tag auf 5 Seiten, also ~2–3 je Seite und Tag, rund 100 Jahre bis
  100 000 Zyklen. Nur 20–30 min gemessen.
* Platz: ~265 Byte je Telegramm mit Rohdaten, also ~230 KB am Tag. In den Bereich passen damit etwa 5 Wochen
  Telegramme, danach werden die ältesten Tage gelöscht. Die Tageswerte bleiben unbegrenzt. Ohne Rohdaten (HEX)
  etwa doppelt so lange.

**Nicht geprüft:** Verteilung der Löschungen auf die einzelnen Blöcke über Wochen (nur rechnerisch), Verhalten
bei mehr als 8 Zählern (mehr als 8 Dateien je Durchgang schreiben den Puffer zwischendurch), T3 (Zähler nur
gebaut, nicht auf dem Board).

## 2026-12-04 – T3 (SX1276, SD-Karte): Regression 0.9.6 → 0.9.10

**Anlass:** Mit der Flash-Aufzeichnung (0.9.9/0.9.10) wurde auch der SD-Pfad geändert (Kopfzeile über `stat`
statt Dateiposition, Löschen der ältesten Datei generalisiert, Zähler `flash_wear`). Auf Nutzerwunsch auf dem
T3 (COM7, Produktivgerät) eingespielt; Firmware und Weboberfläche, NVS und SD-Inhalt unverändert.

| Prüfung | 0.9.6 | 0.9.10 |
|---|---|---|
| Flash-Belegung Firmware | 1 493 200 Byte | 1 499 712 Byte (von 1 966 080) |
| Byte-Heap frei ~35 s nach Start | 38,8 KB | 37,7 KB |
| Byte-Heap nach 13 min (frei / Minimum / größter Block) | – | 35,9 / 29,8 / 34,8 KB |
| SD-Karte | eingebunden (SDHC, FAT16) | eingebunden, Einstellungen erhalten |
| Schreiben (13 min) | – | 14 Telegramme, 0 Fehler, 0 verpasst, längster Schreibvorgang 20 ms |
| Monatsdateien `2026-12.csv` beider Zähler | – | je genau eine Kopfzeile, alle Spalten, neue Zeilen in Sequenzfolge, keine Dubletten, an die bestehenden 288/326 Zeilen angehängt |
| Verlauf `/history` | – | Tageswerte 02.–04.12. korrekt aus der Monatsdatei |
| Funk (13 min) | – | 2 182 Frames, 14 eigene; FIFO-Überläufe, Timeouts, Queue-Verluste, Reinits, Radio-Fehler 0; IRQ-Latenz max. 92 µs |
| Flash-Zähler | – | NVS 27 Schreibvorgänge, 0 Löschungen; Chip `C84016` (GigaDevice GD25Q32, 4 MB) |

**Bewertung:** Keine Abweichung im SD-Pfad. Der Byte-Heap ist ~1 KB kleiner als mit 0.9.6 (Code der
Flash-Aufzeichnung und Zähler). Das Öffnen des seriellen Ports hat den T3 vor der Ausgangsmessung neu gestartet
(CP210x), deshalb gibt es für 0.9.6 nur Werte kurz nach dem Start. Lastfall mit offener Weboberfläche nicht
wiederholt.

## 2026-12-04 – Vergleich T3 / Heltec V4.3 (lange 868-MHz-Antenne) / Heltec V4.2 (Spiralantenne)

**Aufbau:** Alle drei Boards gleichzeitig, Profil C1T1 (868,95 MHz), alle im WLAN, Abfrage nur über HTTP
(Zählerstände vor und nach dem Fenster). 10:00–10:11, 10,2 min. Der Nutzer hat dem V4.3 (meterscope1) eine
lange 868-MHz-Antenne gegeben; das V4.2 läuft mit einer kleinen Spiralantenne. T3 und V4.3 0.9.10, V4.2 0.9.8
(Funkteil identisch). Aufstellung der Boards nicht vermessen.

| | T3 | V4.3, lange Antenne | V4.2, Spirale |
|---|---|---|---|
| gültige Frames (CRC ok) | 1 515 (149/min) | 1 269 (125/min, 84 % des T3) | 663 (65/min, 44 % des T3) |
| CRC-Fehler / header_invalid | 360 / 129 | 310 / 268 | 113 / 70 |
| eigene Telegramme im Fenster | 6 | 14 | 14 |
| RSSI eigene Zähler (Median, 12345678 / 12345679) | −44 / −58 dBm | −22 / −56 dBm | −59 / −84 dBm |
| Verluste (FIFO, Timeout, Queue, Reinit, Radio) | 0 | 0 | 0 |

RSSI-Abstand über gemeinsam empfangene Geräte (letzter Wert, nur Median ausgewertet): V4.3 − T3 +20,0 dB
(n = 27), V4.2 − T3 −17,0 dB (n = 24), V4.2 − V4.3 −35,0 dB (n = 108).

**Bewertung:**

* Der T3 empfängt weiterhin die meisten gültigen Frames. Das V4.3 liegt mit langer Antenne bei 84 % (vorher
  77 % mit der mitgelieferten, 82 % mit der WLAN-Antenne; andere Tageszeiten, Streuung einige Prozent). Der
  RSSI-Abstand zum T3 ist mit +20 dB praktisch gleich wie vorher (+19,6 dB): Die lange Antenne bringt hier
  kaum Pegel. Begrenzend ist beim Heltec offenbar nicht der Pegel, sondern die Empfangsstrecke des SX1262
  (doppelt so viele Fehlstarts `header_invalid`).
* Das V4.2 bleibt ~35 dB unter dem V4.3. Der Abstand ist mit Spiralantenne derselbe wie zuvor mit anderer
  Antenne; das spricht weiter für ein Problem auf dem Board selbst.
* Für die eigenen Zähler reichen alle drei: Auch das V4.2 hat jedes Telegramm empfangen (Abstand ~110 s im
  Walk-by-Fenster).
* Auffällig: Der T3 hat im Fenster nur 6 eigene Telegramme empfangen; beim Zähler 12345679 lag der Abstand
  bei 337 s statt 110 s, obwohl der Pegel (−58 dBm) gut ist. Am Vormittag (09:04–09:17) waren es noch
  14 in 13 min. Beide Boards wurden um 09:50/09:56 vom Netz getrennt (Reset-Grund `power_on`), vermutlich
  beim Umstecken der Antennen. Der Nutzer bestätigt: Der T3 hat dabei eine andere, etwas kleinere Antenne bekommen. Ursache der fehlenden eigenen Telegramme trotzdem offen (Pegel ausreichend), beobachten.
* Korrektur (nachträglich): Die Gerätezahlen und RSSI-Abstände gegenüber dem T3 sind unsicher. Das
  verwendete Skript holte die Geräteliste in 8er-Seiten, während sie sich änderte; beim langsamen T3 fielen
  dadurch Geräte heraus (61 im Fenster gezählt, mit `tools/compare_boards.py` in 50er-Seiten schon 100 in
  0,5 min). Ein Kontrolllauf mit dem neuen Werkzeug (0,5 min) ergab V4.3 − T3 +15,2 dB (n = 70), V4.2 − T3
  −15,5 dB, V4.3 − V4.2 +33,0 dB. Die Zahlen gültiger Frames sind davon nicht betroffen (Zähler der Firmware).
  Die Geräteliste des T3 ist voll (160 Einträge, D23).

## 2026-12-04 – SX1262 RX-Bandbreite (Kandidat 1 aus ISSUE_HELTEC_EMPFANG)

**Aufbau:** Testfirmware 0.9.10 + Build-Flag `MS_TEST_BW_PROFILES` auf beiden Heltecs (V4.2 damit erstmals
0.9.10 inkl. LittleFS; Zählerliste und WLAN erhalten). Das Flag fügt Testprofile hinzu, die sich von C1T1
nur im SX126x-Filter unterscheiden; `C1T1_WIDE` nutzt am SX1262 373,6 kHz. Umschaltung zur Laufzeit per
`PUT /radio`, nichts gespeichert, danach zurück auf C1T1. Alle drei Boards gleichzeitig, Auswertung mit
`tools/compare_boards.py` (nur Aggregate). Varianten im Latin Square über beide Heltecs rotiert, jeder Lauf
10,1 min. Der T3 wurde vom Nutzer kurz nach Beginn der ersten Reihe (~10:35) direkt neben die Heltecs
gestellt; seitdem liefert er ~87 statt ~149 gültige Frames/min (vorher günstigerer Standort). Lauf 1 der
ersten Reihe ist am T3 deshalb nicht vergleichbar. Bewertet werden die absoluten Zahlen je Board – die Funklast
war über alle Läufe stabil (T3 ab Lauf 2: 855–886, V4.3 bei 234 kHz: 1220–1245).

Gültige Frames je Lauf (Filterbreite Doppelseitenband):

| Reihe, Ende | V4.3 | V4.2 | T3 |
|---|---|---|---|
| A 10:41 | 1 236 (234 kHz) | 589 (312 kHz) | 1 064 (umgestellt) |
| A 10:51 | 1 167 (312 kHz) | 585 (373,6 kHz) | 855 |
| A 11:01 | 1 137 (373,6 kHz) | 665 (234 kHz) | 883 |
| A 11:12 | 1 172 (312 kHz) | 603 (373,6 kHz) | 863 |
| A 11:22 | 1 138 (373,6 kHz) | 639 (234 kHz) | 868 |
| A 11:32 | 1 245 (234 kHz) | 619 (312 kHz) | 869 |
| B 11:44 | 1 220 (234 kHz) | 647 (187 kHz) | 886 |
| B 11:54 | 1 308 (187 kHz) | 662 (156 kHz) | 874 |
| B 12:04 | 1 299 (156 kHz) | 658 (234 kHz) | 870 |

**Bewertung:**

* Breiter ist schlechter, auf beiden Boards und in jedem Einzelvergleich: 312 kHz −6 % (V4.3) / −7 % (V4.2),
  373,6 kHz −8 % / −8 % gegen 234 kHz. Am V4.3 steigen dabei die CRC-Fehler (628 → 678 / 689 über je zwei
  Läufe). Die Hypothese, dass Frequenzversatz der Zähler das 234-kHz-Filter überfordert, ist damit widerlegt.
* Schmaler: am V4.3 +7 % (187 kHz) bzw. +6 % (156 kHz) gegen drei Läufe mit 234 kHz (1 220–1 245), am V4.2
  kein Unterschied (647 / 662 gegen 639–665). Nur je ein Lauf – noch nicht belastbar, Wiederholung nötig, bevor
  der Standard geändert wird.
* Fehlstarts (`header_invalid`) ändern sich mit der Bandbreite nicht systematisch.
* Am gleichen Standort empfängt der V4.3 in allen Läufen mehr gültige Frames als der T3 (~130–150 %). Der
  frühere Rückstand des V4.3 (77–84 %) kam überwiegend vom Standort der Boards. Eigene Telegramme: T3 4–11,
  Heltecs 12–15 je 10 min – der T3 verpasst eigene Telegramme weiterhin (offen).
* Keine Verluste außer einem einzelnen Zähler am V4.2 (`losses` 1 in zwei Läufen, Art nicht aufgeschlüsselt).
* Kurze Läufe (10 min) statt längerer Messung, wie mit dem Nutzer vereinbart.

## 2026-12-04 – SX1262 Mittenfrequenz ±20 kHz (Kandidat 2 aus ISSUE_HELTEC_EMPFANG)

**Aufbau:** wie Kandidat 1 (Testprofile `C1T1_FM20` = 868,93 MHz, `C1T1_FP20` = 868,97 MHz, Filter 234 kHz),
Latin Square über beide Heltecs, 3 Läufe à 10,1 min, 12:06–12:36, alle Boards nebeneinander.

| Lauf, Ende | V4.3 | V4.2 | T3 |
|---|---|---|---|
| 12:16 | 1 279 (868,95) | 638 (−20 kHz) | 852 |
| 12:26 | 1 229 (−20 kHz) | 650 (+20 kHz) | 886 |
| 12:36 | 1 234 (+20 kHz) | 662 (868,95) | 890 |

**Bewertung:** Beide Verschiebungen kosten auf beiden Boards etwas (V4.3 −4 % / −4 %, V4.2 −4 % / −2 %),
symmetrisch. Es gibt also keinen systematischen Frequenzversatz der Sender, den eine verschobene Mitte
ausgleichen würde; 868,95 MHz bleibt. Fehlstarts unverändert. Keine Verluste, eigene Telegramme auf beiden
Heltecs 13–15 je Lauf, T3 7–11.

## 2026-12-04 – SX1262 RX-Filter 187 kHz: Wiederholung

**Aufbau:** wie oben, `C1T1_BW187` gegen C1T1 (234 kHz), Kreuzvergleich zweimal (Varianten je Lauf getauscht),
4 Läufe à 10,1 min, 12:37–13:17, alle Boards nebeneinander. Danach beide Heltecs wieder mit 0.9.10 ohne
Test-Flag geflasht (Profile C1T1/C1T1_WIDE/S1, aktiv C1T1, Zählerliste unverändert).

| Lauf, Ende | V4.3 | V4.2 | T3 |
|---|---|---|---|
| 12:47 | 1 306 (187 kHz) | 639 (234 kHz) | 850 |
| 12:57 | 1 240 (234 kHz) | 682 (187 kHz) | 923 |
| 13:07 | 1 262 (234 kHz) | 701 (187 kHz) | 888 |
| 13:17 | 1 309 (187 kHz) | 675 (234 kHz) | 862 |

**Bewertung (zusammen mit Reihe B aus Kandidat 1):**

* V4.3: 187 kHz in allen drei Läufen 1 306–1 309 gültige Frames, 234 kHz in sechs Läufen nebeneinander
  1 220–1 279 (Mittel ~1 250) → **+4–5 %**, jeder 187-kHz-Lauf über jedem 234-kHz-Lauf. Im Verhältnis zum T3
  +10 % (153/152 % gegen 134/142 %). CRC-Fehler sinken (297/317 gegen 373/369), Fehlstarts steigen
  (346/350 gegen 284/252).
* V4.2 (Signal ~35 dB schwächer): 187 kHz 647/682/701, 234 kHz 639–675 → im Mittel +3 %, im Verhältnis zum
  T3 ±0. Kein Nachteil.
* Eigene Telegramme auf beiden Heltecs mit 187 kHz vollständig (12–14 je Lauf).
* Vorbehalt: 187 kHz liegt unter der Carson-Bandbreite (2 × (50 + 50) kHz = 200 kHz). Zähler mit größerem
  Frequenzversatz verlieren damit eher Reserve; die ±20-kHz-Messung (mit 234 kHz) zeigte aber keinen Versatz.
* Empfehlung: 187 kHz (0x12) als SX1262-Standard für C1T1 – Entscheidung beim Nutzer, Firmware noch unverändert.

## 2026-12-04 – Firmware 0.9.11: SX1262-Filter 187 kHz, Fehlstart-Diagnose (Kandidat 3)

**Änderungen:** C1T1 nutzt am SX1262 das Filter 187,2 kHz (0x12) statt 234 kHz (Messung oben, Nutzerentscheid).
Neue Zähler ordnen jeden Fehlstart (`header_invalid`) einer Ursache zu – nur Zählerstände, keine Bytes:
C-Kopf (`0x54`, dann Frame-Typ-Byte 1 Bit bzw. weiter von `0xCD`/`0x3D` entfernt, L ungültig) und T-Kopf
(1 bzw. 2–4 von 4 ungültigen 3-aus-6-Symbolen, L ungültig). Dazu RSSI beim Sync in 10-dB-Klassen getrennt für
Fehlstarts und vollständige Frames (`/statistics` → `rssi_at_sync`). `tools/compare_boards.py` zeigt beides.
Alle drei Boards mit 0.9.11 geflasht (T3 mit Nutzerfreigabe über COM7, SD danach wieder eingebunden). Unit-Test
`test_wmbus` (neu: `test_3of6_invalid_symbol_count`) auf dem V4.2 bestanden. Hinweis: Gerätetests bauen seit
0.9.10 nur mit `PLATFORMIO_BUILD_UNFLAGS` für die drei `-Wl,--wrap=esp_partition_*`-Flags (Linkerfehler ohne
`src/core/flash_wear.cpp`), offen.

**Messung:** 15:00–15:10, 10,1 min, alle Boards nebeneinander.

| | T3 (SX1276) | V4.3 | V4.2 |
|---|---|---|---|
| gültige Frames | 846 | 1 310 | 681 |
| Fehlstarts gesamt | 77 | 204 | 66 |
| C-Kopf, Frame-Typ 1 Bit falsch | 25 | 87 | 33 |
| C-Kopf, Frame-Typ weiter entfernt | 2 | 12 | 8 |
| T-Kopf, 1 von 4 Symbolen ungültig | 4 | 5 | 1 |
| T-Kopf, 2–4 Symbole ungültig | 46 | 100 | 24 |
| L-Feld ungültig (C / T) | 0 / 0 | 0 / 0 | 0 / 0 |
| RSSI Fehlstarts (Schwerpunkt) | −100…−90 dBm | −90…−80 dBm | < −100 dBm |
| RSSI vollständige Frames (Schwerpunkt) | −100…−80 dBm | −90…−60 dBm | −110…−90 dBm |

Ein vorheriger Lauf 14:43–14:53 (nur Heltecs ausgewertet) ergab am V4.3 dasselbe Bild (87 / 26 / 10 / 115).

**Bewertung:**

* Nach dem Sync-Wort steht bei Rauschen nur mit Wahrscheinlichkeit 1/256 ein `0x54`. Die C-Köpfe sind deshalb
  echte C-Telegramme. Fast alle haben genau **einen Bitfehler im Frame-Typ-Byte** (`0xCD`/`0x3D`). Am V4.3
  sind das 87 Frames = 6,6 % der gültigen, am T3 25 (3 %). Dieses Byte liegt außerhalb jedes CRC-Blocks; der Rest
  des Telegramms kann intakt sein.
* Die T-Köpfe mit 2–4 ungültigen Symbolen sind Rauschen (bei Zufallsdaten erwartet ~95 % in dieser Klasse) und
  liegen beim Pegel des Grundrauschens. Sie kosten nur Empfangszeit (je ~10 ms, zusammen ~0,2 %).
* Ergebnis Kandidat 3: Der Hebel ist die strenge Prüfung des Frame-Typ-Bytes, nicht Sync-Wort, Präambel oder
  L-Feld → 0.9.12.

## 2026-12-04 – Firmware 0.9.12: C-Frame-Typ mit einem Bitfehler zulassen

**Änderung:** Das Byte nach `0x54` wird als Frame A bzw. B angenommen, wenn es höchstens 1 Bit von `0xCD` bzw.
`0x3D` abweicht (beide unterscheiden sich in 4 Bit, die Zuordnung ist eindeutig). Ob der Frame gültig ist,
entscheiden wie bisher die CRC-Blöcke. Neue Zähler `c_prefix_fixed` und `c_prefix_fixed_crc_ok`. Build-Flag
`MS_STRICT_C_PREFIX` stellt die exakte Prüfung für Vergleiche wieder her. Beide Heltecs geflasht, T3 bleibt als
Referenz auf 0.9.11.

**Messung:** 15:20–15:30, 10,1 min.

| | T3 (0.9.11) | V4.3 (0.9.12) | V4.2 (0.9.12) |
|---|---|---|---|
| gültige Frames | 857 | 1 295 | 695 |
| mit korrigiertem Frame-Typ gelesen | – | 144 | 61 |
| davon CRC gültig (zusätzlich gewonnen) | – | **34 (+2,6 %)** | **19 (+2,8 %)** |
| Fehlstarts gesamt | 70 | 197 | 46 |
| eigene Telegramme | 6 | 12 | 13 |
| Verluste | 0 | 0 | 0 |

**Bewertung:**

* Jeder vierte korrigierte Frame besteht die CRC; die übrigen haben weitere Bitfehler (schwache Signale). Der
  Gewinn ist direkt gezählt: +2,6 % (V4.3) bzw. +2,8 % (V4.2) gültige Frames, die vorher verworfen wurden.
* Im Verhältnis zum T3 liegt der V4.3 mit 151 % etwas unter dem Lauf davor (155 %). Das liegt in der Streuung
  einzelner 10-min-Läufe (±3 %); der Zähler `c_prefix_fixed_crc_ok` ist der belastbarere Nachweis.
* Die fehlerhaften korrigierten Frames belegen den Empfänger je Frame einige Millisekunden (110 Frames, < 0,5 %
  der Zeit) – vertretbar.
* Am V4.3 stieg die Zahl der C-Köpfe mit 2+ Bitfehlern auf 60 (vorher 12–26); der T3 zeigte im selben Fenster
  ebenfalls mehr C-Köpfe (38 statt 27) → schwankende Funklast, kein Effekt der Änderung.
* Auch der T3 würde profitieren (25–33 solcher Frames je 10 min) – Flashen nur mit Nutzerfreigabe.

## 2026-12-04 – RadioLib `fixGFSK` (Kandidat 4): ohne Wirkung bei 100 kcps

**Quelle:** RadioLib `src/modules/SX126x/SX126x.cpp` (Branch master, gelesen 04.12.), Funktion `fixGFSK()`,
aufgerufen nur am Ende von `setBitRate()`. Sie ändert vier undokumentierte Register (Herkunft laut Kommentar
„Semtech repositories“) nur bei 1,2 kbps (0x08B8 Bit 4 = 0) und 0,6 kbps (zusätzlich 0x06D1, 0x089B, 0x06AC);
bei allen anderen Bitraten schreibt sie die Rücksetzwerte: 0x06D1[4:3] = 1, 0x089B[4:2] = 0, 0x08B8[4] = 1,
0x06AC[6:4] = 0.

**Prüfung:** Die Registerabfrage (`meterscope.py radio regs`) liest am SX1262 jetzt zusätzlich diese vier
Register (Bytes 35–38). Beide Heltecs im Betrieb (C1T1, 100 kcps): 0x06D1 = 0x0C, 0x089B = 0x01,
0x08B8 = 0x14, 0x06AC = 0x00 → genau die Rücksetzwerte, die `fixGFSK` bei 100 kcps schreiben würde.

**Bewertung:** Für C1/T1 bewirkt `fixGFSK` nichts; keine Messung nötig, Kandidat verworfen. Für S1 (32,768 kcps)
gilt dasselbe.

## 2026-12-04 – Heltec V4.3: KCT8103L-LNA gegen Bypass (Kandidat 5)

**Aufbau:** Build-Flag `MS_KCT_LNA_BYPASS` setzt am V4.3 CTX (GPIO5) im Empfang auf HIGH (Bypass statt LNA);
`/capabilities` meldet dann `frontend_rx_lna: false`. Nur am V4.3 umgeflasht (der V4.2 hat ein anderes Frontend,
kein Kreuzvergleich möglich), T3 und V4.2 unverändert als Referenz der Funklast. Geplant waren 4 Läufe (A/B/A/B);
nach 2 Läufen à 10 min abgebrochen (Nutzerwunsch nach kürzerer Testdauer, Effekt eindeutig). Beim Abbruch blieb
der V4.3 nach einem unterbrochenen Flash-Vorgang stehen und wurde mit der normalen Firmware neu geflasht.

| Lauf, Ende | V4.3 | gültig | CRC-Fehler | Fehlstarts | RSSI eigene Zähler | T3 | V4.2 |
|---|---|---|---|---|---|---|---|
| 15:45 | LNA (Standard) | 1 313 | 507 | 144 | −24 / −65 dBm | 900 | 688 |
| 15:56 | Bypass | 1 145 (−13 %) | 388 | 74 | −49 / −84 dBm | 905 | 684 |

RSSI-Abstand T3 − V4.3 über gemeinsame Geräte: −17,5 dB mit LNA, +6,8 dB im Bypass (≈ 24 dB Verstärkung).

**Bewertung:** Ohne LNA verliert der V4.3 13 % der gültigen Frames bei unveränderter Last (T3 und V4.2 ±1 %).
Eine Übersteuerung durch starke Sender ist nicht der begrenzende Faktor; der LNA bleibt an. Im Bypass liegt der
V4.3 trotzdem noch bei 127 % des T3. Eigene Zähler in beiden Läufen vollständig.

## 2026-12-04 – Heltec V4.3: Empfang mit und ohne WLAN (Kandidat 6)

**Aufbau:** Build-Flag `MS_TEST_NO_WIFI` startet das WLAN nicht (`WiFi.mode(WIFI_OFF)`, gespeicherte
Netzkonfiguration unverändert). Zähler des V4.3 in beiden Varianten über USB (`meterscope.py stats`), T3 und V4.2
über HTTP als Referenz. Nur der V4.3 umgeflasht, Reihenfolge mit/ohne/mit/ohne, auf Nutzerwunsch 4 × 5 min statt
4 × 10 min (15:58–16:21). WLAN-Pegel des V4.3 inzwischen −50 dBm (früher −82 dBm), Kanal 13. Danach normale
Firmware zurück.

| Lauf, Ende | V4.3 | gültig | CRC-Fehler | Fehlstarts | C-Kopf korrigiert & CRC ok | T3 | V4.2 |
|---|---|---|---|---|---|---|---|
| 16:03 | mit WLAN | 640 | 245 | 72 | 3 | 433 | 341 |
| 16:09 | ohne WLAN | 684 | 194 | 87 | 14 | 411 | 341 |
| 16:15 | mit WLAN | 660 | 215 | 75 | 3 | 428 | 351 |
| 16:21 | ohne WLAN | 708 | 191 | 81 | 13 | 424 | 343 |

**Bewertung:**

* Ohne WLAN +7 % gültige Frames (Mittel 696 gegen 650), im Verhältnis zum V4.2 +8 %, zum T3 +10 %; in beiden
  Paaren gleiche Richtung. Die CRC-Fehler sinken um ~15 %, die über den korrigierten C-Kopf geretteten Frames
  steigen von 3 auf 13–14 je 5 min.
* Keine Verluste in irgendeinem Lauf (Überläufe, Timeouts, Queue 0): Es liegt nicht an der Rechenzeit des
  Funk-Tasks, sondern an Bitfehlern während der Frames. Wahrscheinlich stört die WLAN-Sendeleistung (2,4 GHz,
  bis +20 dBm, wenige Zentimeter neben LNA und Antenne) den 868-MHz-Empfang.
* Auch bei gutem WLAN-Pegel kostet das WLAN also noch ~7 % (früher bei −82 dBm ~15 %).
* Kurze Läufe (5 min, je ~650 Frames) – Effekt liegt über der Streuung, Größe aber ±3 % unsicher.
* Nächster Ansatz (neu): WLAN-Sendeleistung reduzieren (`WiFi.setTxPower`), bei −50 dBm genügt deutlich weniger
  als +20 dBm.

## 2026-12-04 – WLAN-Sendeleistung 8,5 dBm statt 20 dBm (Kandidat 7)

**Aufbau:** Build-Flag `MS_WIFI_TX_POWER=34` (8,5 dBm) setzt die WLAN-Sendeleistung bei jedem STA-/AP-Start;
`/network` meldet neu `tx_power_dbm`. Kreuzvergleich: V4.3 und V4.2 tauschen je Lauf die Variante, T3 unverändert
als Referenz, 5-min-Läufe ab 16:32. Lauf 4 brach ab: Der V4.2 antwortete mit 8,5 dBm bei inzwischen −80 dBm
WLAN-Pegel zu langsam (Geräteliste 13 s). Beide Heltecs danach wieder mit Standardleistung (20 dBm).

| Lauf, Ende | V4.3 | gültig (Anteil T3) | V4.2 | gültig (Anteil T3) | T3 |
|---|---|---|---|---|---|
| 16:37 | 8,5 dBm | 707 (157 %) | 20 dBm | 363 (81 %) | 449 |
| 16:42 | 20 dBm | 632 (150 %) | 8,5 dBm | 344 (82 %) | 420 |
| 16:48 | 8,5 dBm | 682 (160 %) | 20 dBm | 343 (81 %) | 426 |

**Bewertung:**

* V4.3: mit 8,5 dBm +5,5 % gültige Frames im Verhältnis zum T3 (absolut +10 %), CRC-Fehler 205–210 gegen 232.
  Das ist der größte Teil der +7 % aus dem Lauf ohne WLAN. Nur ein Lauf mit 20 dBm – Größe unsicher.
* V4.2: kein Effekt (±1 %).
* Der WLAN-Pegel der Heltecs fiel während der Reihe von −50 auf −77/−80 dBm (T3 unverändert −57). Bei
  schwachem WLAN macht eine feste niedrige Sendeleistung das Board schwer erreichbar. Eine feste Absenkung ist
  deshalb ungeeignet; sinnvoll wäre eine Absenkung abhängig vom WLAN-Pegel – Entscheidung beim Nutzer.

## 2026-12-04 – Firmware 0.9.13: WLAN-Sendeleistung abhängig vom Pegel (D27)

**Änderung:** Auf dem Heltec V4 senkt die Firmware die WLAN-Sendeleistung auf 8,5 dBm, wenn der geglättete
WLAN-Pegel 60 s lang bei −60 dBm oder besser liegt, und schaltet unter −68 dBm, bei Verbindungsabbruch, laufendem
AP, Netzänderung oder WLAN-Suche sofort auf 20 dBm zurück. T3 unverändert (Treiber-Standard). Beide Heltecs
geflasht (17:01), T3 nicht (Verhalten dort unverändert, bleibt 0.9.12).

**Prüfung (17:03–17:06, Abfrage alle 20 s):**

| Board | WLAN-Pegel | Ergebnis |
|---|---|---|
| V4.3 | −50 dBm | 20 dBm nach dem Start, nach ~60 s **8,5 dBm** (`adaptive_reduced`, 1 Wechsel), danach stabil |
| V4.2 | −69 dBm | bleibt bei **20 dBm** (`adaptive_full`, 0 Wechsel) |

Mit 8,5 dBm antwortet der V4.3 normal (Geräteliste und Statistik je < 0,5 s). Der Empfangsgewinn entspricht der
Messung mit fester Absenkung (+5,5 % am V4.3); eine eigene Empfangsmessung für 0.9.13 wurde nicht gemacht.
Nicht real geprüft: das Zurückschalten bei schwächer werdendem WLAN (der Pegel blieb im Test stabil).

## 2026-12-04 – Firmware 0.9.14: Status-LED, Verbrauch auf dem Display, Überarbeitung der Weboberfläche (D28–D30)

**Build:** alle fünf Environments ohne Fehler und ohne Warnungen in `src/` (T3/LoRa32: RAM 30,1 %, Flash 76,8 %;
Heltec V4: RAM 29,5 %, Flash 45,8 %). Beide Heltecs (COM8/COM9) mit Firmware und Web-Dateien geflasht, T3 nicht.

**Geprüft über die API (V4.3 und V4.2):**

| Prüfung | Ergebnis |
|---|---|
| `GET /led` | `gpio_active 35`, Standardwerte, Funktion `status_led` = `available` |
| `POST /led/action` `locate` / `stop` | Muster `locate`, Restzeit 15 s; `stop` beendet |
| `PUT /led` mit GPIO 26 / 17 / Helligkeit 0 | abgelehnt: Flash/PSRAM-Pin, Display-Pin, 1–100 % |
| Display-Konfiguration Version 1 → 2 | `consumption` und `chart` ergänzt, je Zähler 3 Seiten (10 Seiten bei 2 Zählern), Wechsel durchlaufen |
| GPIO-Liste des Displays auf dem S3 | 26–32 gesperrt (vorher angeboten), 33–48 nutzbar, 45 mit Strapping-Hinweis |
| Weboberfläche 1000 × 755 und 390 × 844 | alle überarbeiteten Seiten ohne JS-Fehler (einziger 404: fehlendes `favicon.ico`, unverändert) |

**Nicht geprüft:** Ob die LED an GPIO 35 sichtbar blinkt (kein Blick auf das Board), und die Darstellung der
neuen Display-Seiten auf dem OLED (nur Seitenwechsel per API). Die Verbrauchswerte rechnen aus den Tageswerten;
auf dem V4.3 liegt erst ein Tag vor (heute 66 L laut `/history`), Woche und Monat zeigen deshalb denselben Wert.

## 2026-12-04 – Firmware 0.9.15: Tagesverlauf, Dashboard-Karussell, Zeitzonen-Fix (D31, D32)

Build Heltec V4 und T3 V1.6 ohne Warnungen (T3: RAM 30,4 %, +960 Byte für die Stundenwerte). Beide Heltecs geflasht
(Firmware und Web-Dateien), T3 nicht.

| Prüfung | Ergebnis |
|---|---|
| `GET /history?resolution=hour` am V4.3 nach Neustart | 18 Stunden (0–17), Werte aus der Telegrammdatei neu aufgebaut, `total` 0,070 m³, `partial` (kein Vortag im Flash) |
| dieselbe Abfrage am V4.2 | leere Liste (Aufzeichnung dort ausgeschaltet) |
| Zeitzone vor dem Fix | Telegrammdatei: Ortszeit = UTC (`17:01:57;…T17:01:57Z`), T3 korrekt (`18:14:31;…T17:14:31Z`) |
| Zeitzone nach dem Fix | Stundenliste endet bei der aktuellen Ortsstunde 18 |
| Dashboard 390 × 844 | Karussell mit 2 Zählern, Stundenbalken, Punkte und Pfeile; keine JS-Fehler |
| Verlauf 30 Tage mit einem Datentag | 30 Tagesplätze, ein schraffierter Balken am 04.12. statt eines seitenbreiten Blocks |

Nicht geprüft: Wischen auf einem echten Touchgerät (nur Pfeile und Layout im Browser), Signalansicht im Karussell.
## 2026-12-04 – T3 V1.6: Hänger beim Laden der Weboberfläche, RAM-Entlastung (D33)

T3 nach Freigabe über COM7 mit 0.9.15 geflasht. Beim anschließenden Seitentest (Dashboard, Verlauf, Geräte,
Display; 390 × 844 und 1000 × 755) sank der freie Heap auf 460 Byte, eine Web-Datei kam als 404, danach war der T3
nicht mehr erreichbar. Nach Reset über COM7 Ursache gemessen und behoben, alle 5 Environments gebaut, T3 und beide
Heltecs mit Firmware und Web-Dateien geflasht.

| Stand T3 (dreimal alle vier Seiten in zwei Größen) | freier Heap nach Start | Minimum unter Last | Fehler |
|---|---|---|---|
| 0.9.15 wie zuerst geflasht | ~29,8 KB | 460 Byte, danach Hänger | 404 auf Web-Datei, keine Antwort mehr |
| LED als Timer, Display-Tageswerte auf dem Heap, 503 bei Knappheit | 34,2 KB | 0,7–2 KB | kein Hänger, Web-Dateien geladen |
| zusätzlich CSS eingebettet, Favicon inline | 34,2 KB | 9,0–10,6 KB | keine; `low_memory_rejects` 0, `http_errors` 0 |

Während des letzten Tests lief der Empfang weiter (C1/T1, 40 Frames in 136 s, keine Empfangslücke). Heltec V4.2 und
V4.3: Firmware 0.9.15 mit LED-Timer laufen, `GET /led` zählt eigene Telegramme, „Gerät finden“ endet nach 15 s.

Nicht geprüft: das 503-Neuladen selbst (trat im Test nicht mehr auf), Wischen auf einem echten Touchgerät,
gleichzeitige E-Mail und Seitenaufruf auf dem T3.

## 2026-12-04 – Firmware 0.9.16: Name WMBusRadar (D34), Boardname/Laufzeit nicht abgeschnitten

Alle 5 Environments ohne Fehler gebaut. Beide Heltecs mit Firmware und Web-Dateien geflasht; T3 nur mit den Web-Dateien
der Anzeige-Korrektur (vor der Umbenennung), Firmware 0.9.16 dort noch nicht.

| Prüfung | Ergebnis |
|---|---|
| Seitentitel, Seitenleiste, Brotkrumen (V4.3, 1000 × 700 und 390 × 844) | „WMBusRadar“, Boardname zweizeilig statt „Heltec WiFi LoRa 32 V4 (SX1…“, Laufzeit „1 min“ |
| gespeicherte Netzwerkeinstellungen beider Heltecs nach dem Update | Hostname `meterscope1`/`meterscope2` und AP `MeterScope-…` unverändert (gewollt) |
| MQTT-Präfix (MQTT auf beiden aus, nie gespeichert) | neuer Standard `wmbusradar` |
| `python tools/wmbusradar.py --host … status --json` | Exitcode 0, Token aus vorhandener `meterscope.local.json` gelesen |
| Empfang nach dem Update | beide Heltecs `scanning` C1/T1 |

Nicht geprüft: Neuinstallation ohne gespeicherte Konfiguration (Standard-Hostname/AP-Name), E-Mail-Betreff mit neuem Namen,
Home-Assistant-Discovery mit neuem Gerätenamen (MQTT ist aus).

## 2026-12-04 – T3 V1.6 auf 0.9.16 mit Logo (D34, D35)

T3 nach Freigabe über COM7 mit Firmware 0.9.16 und den Web-Dateien inklusive Logo geflasht. Seitentitel
„WMBusRadar“, `favicon.ico` und `apple-touch-icon.png` liefern 200, Empfang läuft (C1/T1).

Lasttest wie in D33 (je Runde alle vier Seiten in 390 × 844 und 1000 × 755), Minimum des freien 8-Bit-Heaps nach
jeder Runde:

| Oberfläche auf dem T3 | Runde 1 | Runde 2 | Runde 3 | Runde 4 und weitere | 503 (Sicherung D33) |
|---|---|---|---|---|---|
| 0.9.16 mit Logo, `favicon.ico`, Home-Symbol | 9,9 KB | 4,9 KB | 4,9 KB | 4,3 → 3,0 KB | 1 |
| 0.9.16 ohne `favicon.ico` und Home-Symbol | 6,7 KB | 5,4 KB | 5,4 KB | 5,4 KB | 1 |
| dieselbe, in einem weiteren Lauf ohne Neustart (Upload der alten Oberfläche war fehlgeschlagen) | 10,7 KB | 9,9 KB | 2,8 KB | 2,8 KB | 1 |

Bewertung: Das Logo ist nicht die Ursache; die Tiefstwerte streuen stark und treten erst nach mehreren Runden auf, mit
und ohne die neuen Dateien. Der D33-Test für 0.9.15 lief nur drei Runden direkt nach dem Start (9,0–10,6 KB) und war
damit zu optimistisch. Kein Absturz, keine Empfangslücke, `http_errors` 0; die 503-Sicherung griff je einmal und die
Seite lud sich selbst neu. Ursache der späten Tiefstwerte (Fragmentierung, gleichzeitige Live-Ereignisse,
Geräteliste) ist offen.

## 2026-12-04 – Firmware 0.9.17: Heap-Spitzen am T3 eingegrenzt und gesenkt (D36)

T3 V1.6 über COM7 (Freigabe des Nutzers), Lasttest wie zuvor (je Runde vier Seiten in zwei Größen), Werte nach jeder
Runde. Zwei Flash-Versuche scheiterten mit „Wrong boot mode detected (0xb)“ (automatischer Reset in den Bootloader),
der jeweils nächste Versuch gelang; Messungen nur auf dem bestätigten Stand.

| Stand | Minimum nach Runde 1 / 2 / 3 / 4 / 5 / 6 | 503 | erfasste Einbrüche < 8 KB |
|---|---|---|---|
| 0.9.16 (zum Vergleich, vorheriger Bericht) | 9,9 / 4,9 / 4,9 / 4,3 / 3,0 KB | 1 | – |
| 0.9.17 nur mit Rekorder | 4,2 KB ab Runde 1 | 1 | 4: alle bei `/display` und `/devices`, 6,4–7,1 KB |
| + JSON-Dokument vor dem Senden freigegeben | 8,9 / 5,8 / 5,6 / 5,6 / 5,6 KB | 0 | 3: nur beim Laden der Seite, 5,6–7,2 KB |
| + `app.js` nach der Seite (ohne `/display`-Fix) | 8,6 / 6,3 / 2,7 / 2,7 / 2,7 KB | 1 | Seite 8,0 KB; `/display` 3,3 KB (zwei Abrufe zu je 4,7 KB überlappend) |
| + `/display?gpio=0` für die 2-s-Aktualisierung | 11,2 / 6,9 / 6,5 / 5,5 / 5,5 / 5,5 KB | 0 | 3: Seite 6,9–8,0 KB, `/devices` 7,9 KB |

Empfang lief durchgehend (`scanning`, keine Lücke), `http_errors` 0, keine Abstürze. Freier Heap im Leerlauf
unverändert ~31 KB, kein Leck. Heltec V4.2/V4.3 mit 0.9.17 geflasht: keine Einbrüche unter 8 KB, `/display?gpio=0`
840 Byte, Empfang läuft. Alle 5 Environments bauen.

Nicht geprüft: Langzeitbetrieb mit offener Displayseite, Seitenaufbau während einer laufenden E-Mail.

## 0.9.18 – Name wMBusScope und Logo „w S“ (2026-12-04)

| Prüfung | Ergebnis |
|---|---|
| Build aller 5 Envs | bestanden (RAM T3 30,0 %, Heltec 29,4 %) |
| Flash Firmware + Weboberfläche | Heltec V4.3 (COM8), Heltec V4.2 (COM9), T3 V1.6 (COM7), je im ersten Versuch |
| Version und Seitentitel | alle drei Boards melden 0.9.18, Seitentitel „wMBusScope“, `favicon.ico` 200 |
| Gespeicherte Einstellungen | Hostnamen `meterscope1`, `meterscope2`, `meterscope` unverändert (nur neue Konfigurationen bekommen `wmbusscope-xxxx`) |
| Empfang nach dem Neustart | alle drei Boards `scanning`, Profil C1T1 |
| Oberfläche (Edge, 1000 × 755 dunkel, 390 × 844 hell) | Logo und Name in Seitenleiste und Kopfzeile korrekt, keine JS-Fehler |
| heap_watch kurz nach dem Start (Heltec V4.3, T3) | keine Einbrüche unter 8 KB |

Nicht geprüft: Setup-AP-SSID `wMBusScope-XXXX` (alle Boards haben gespeichertes WLAN), MQTT-Discovery mit neuem
Gerätenamen (MQTT ist auf allen Boards aus), E-Mail-Betreff (kein Versand ausgelöst).

## 0.9.19 – Info-Seite, Hilfe, Logo nach Nutzervorlage, Menü-Scrollen (2026-12-04)

| Prüfung | Ergebnis |
|---|---|
| Build | alle 5 Envs bestanden (RAM T3 30,0 %, Heltec 29,4 %) |
| Flash Firmware + Weboberfläche | Heltec V4.3 (COM8), Heltec V4.2 (COM9), T3 V1.6 (COM7); T3-Firmware im zweiten Versuch, sonst erster Versuch |
| `GET /system` | alle drei Boards: `firmware` 0.9.19, neues Feld `arduino` = 2.0.17 |
| Ausgelieferte Seite | Titel „wMBusScope“, Logo in `#7c3aed`, Menüpunkt „Info“, `favicon.ico` 200 |
| Empfang nach dem Neustart | alle drei Boards `scanning`, Profil C1T1 |
| Info- und Hilfeseite (Edge, 1366 × 900 dunkel, 390 × 844, hell) | Darstellung korrekt; Hilfe-Listen auf dem Handy einspaltig |
| Logo-Nachbau gegen Vorlage | 1,6 % abweichende Pixel (nur Kanten) |
| Menü-Scrollen (Edge, 1366/1024/820 × 600, Seite 900 px gescrollt, 4 × Mausrad über dem Menü) | vorher: Menü am Ende, Seite zusätzlich um 900 px mitgescrollt; nachher: Menü am Ende, Seite bleibt stehen, „Info“ sichtbar |
| Menü-Fix auf dem Gerät | Weboberfläche auf COM8, COM9 und COM7 neu geladen, alle liefern das CSS mit `overscroll-behavior: contain` aus; Empfang danach `scanning` |

Nicht geprüft: echtes Tablet mit Touch (nur Desktop-Browser mit Tablet-Fenstergröße), iOS-Startbildschirmsymbol.

## 0.9.20 – Startlogo und Einrichtungsbildschirm mit QR-Code (2026-12-04)

| Prüfung | Ergebnis |
|---|---|
| Build | `heltec_v4_sx1262` (RAM 29,5 %) und `t3_v1_6_sx1276` (RAM 30,1 %, vorher 30,0 %) bestanden |
| Flash Firmware + Weboberfläche | nur Heltec V4.2 (COM9); NVS vorher per esptool gesichert |
| Normalbetrieb nach dem Flashen | `GET /display`: `on`, 10 Seiten wie zuvor (Heim-WLAN eingetragen) |
| Netzwerk-Reset per USB (`network reset --yes`) | Display wechselt sofort in den Einrichtungsmodus: 3 Seiten `setup_logo` → `setup` → `setup_qr`, 42 s beobachtet, Wechsel nach ca. 4/9/12 s |
| QR-Code erzeugt | ja (QR-Seite wird nur bei erfolgreicher Erzeugung eingereiht) |
| Neustart im Einrichtungsmodus | bleibt im Einrichtungsmodus, Empfang `scanning` C1T1 |
| Funk und Ressourcen | 0 FIFO-Überläufe, Stackreserve Display-Task 1864 B (von 4096), Heap-Watch ohne Einbrüche |

Sichtprüfung durch den Nutzer: Startlogo, Einrichtungsseiten und QR-Code in Ordnung, Verbinden per Handykamera
über den QR-Code funktioniert.

Danach NVS-Sicherung auf COM9 zurückgespielt (wieder im Heimnetz, Display im Normalbetrieb mit 10 Seiten) und
0.9.20 samt Weboberfläche auf Heltec V4.3 (COM8) und T3 V1.6 (COM7) geladen, jeweils im ersten Versuch. Alle drei
Boards melden über HTTP `firmware` 0.9.20 und Empfang `scanning`.


## 1.0.0-beta.1 – Release-Dateien auf echter Hardware (2026-12-05)

Geprüft wurden die Dateien aus `dist/1.0.0-beta.1/` (`tools/make_release.py`), also genau das, was im GitHub-Release liegt,
geflasht mit esptool statt `pio run -t upload`.

| Prüfung | Ergebnis |
|---|---|
| Erster Build der Release-Dateien | **Fehler gefunden:** Komplett-Dateien ohne Bootloader und Partitionstabelle (Pfade mit Leerzeichen stehen im PlatformIO-Befehl in Anführungszeichen und wurden übersprungen). Heltec V4.2 startete danach nicht (`invalid header: 0xffffffff`). Behoben vor der Veröffentlichung, das Skript prüft jetzt das Image-Magic `0xE9` am Bootloader-Offset |
| Erstinstallation Heltec V4.2 (COM9): `…-heltec-v4-komplett.bin` an 0x0 + `…-web.bin` an 0xef0000 | startet mit `firmware` 1.0.0-beta.1, leere Einstellungen, Display im Einrichtungsmodus (`setup`) |
| Danach NVS-Sicherung auf COM9 zurückgespielt | Heimnetz verbunden, Display im Normalbetrieb, 2 Zähler erhalten |
| Update Heltec V4.3 (COM8): `…-firmware.bin` an 0x10000 + Web | 1.0.0-beta.1, WLAN und 2 Zähler erhalten |
| Update T3 V1.6 (COM7): `…-firmware.bin` an 0x10000 + Web an 0x3d0000 | 1.0.0-beta.1, WLAN, MQTT und 4 Zähler erhalten |
| Empfang nach ca. 5 min (nachts, nur AMR alle 450 s) | alle drei `scanning` C1T1, je 1 eigenes Telegramm |
| Weboberfläche | gleiches Bundle `app.7994b94d19.js` auf allen drei Boards, Info-Seite mit GPL-3.0-or-later und Hinweis „Vorabversion“ |

Nicht geprüft: die Release-Dateien für T3 V1.3 und TTGO LoRa32 V1.0/V2.0 (keine Hardware), der Browser-Flasher esptool-js.

## Weitere Boards ohne Hardware (2026-12-05, D42)

| Env | Build | RAM | Flash (App-Slot) |
|---|---|---|---|
| `t3_v1_6_tcxo_sx1276` | bestanden, ohne Warnungen | 98 516 B | 1 526 061 B von 1 966 080 B |
| `heltec_v1_sx1276` | bestanden, ohne Warnungen | 98 516 B | 1 526 029 B von 1 966 080 B |
| `heltec_v2_sx1276` | bestanden, ohne Warnungen | 98 516 B | 1 526 145 B von 2 097 152 B |
| `heltec_v3_sx1262` | bestanden, ohne Warnungen | 96 672 B | 1 464 993 B von 2 097 152 B |
| `t3_s3_sx1262` | bestanden, ohne Warnungen | 96 980 B | 1 465 005 B von 1 966 080 B |
| `t3_s3_sx1276` | bestanden, ohne Warnungen | 96 972 B | 1 463 925 B von 1 966 080 B |

Die 8-MB-Partitionstabelle (Heltec V2/V3) ist im erzeugten `partitions.bin` geprüft: `mslog` 0x410000 (3,6 MB),
Weboberfläche 0x7B0000 (256 KB). Die Weboberfläche (94 KB) passt in alle Partitionen.

Status aller sechs: **build passed**. Kein Board davon lag vor, nichts wurde geflasht. Die Änderung am
SX1276-Treiber (TCXO) greift nur bei Profilen mit `radio_tcxo_en`, das T3-V1.6-Profil ist davon nicht betroffen.

## Batterie und Herstellerflags (2026-12-05, D43)

Firmware-Stand nach 1.0.0-beta.1 (noch nicht veröffentlicht), Heltec V4.2 an COM9 (192.168.1.52).

| Test | Ergebnis |
|---|---|
| Build aller 11 Envs | bestanden |
| `test_catalog` inkl. neuem `test_flag_vectors` | 8/8 bestanden |
| `test_wmbus`, `test_netutil` (Regression) | bestanden |
| Eigener QUNDIS Q water nach dem Flashen | `battery`: keine Warnung, Quelle Statusbyte; Weboberfläche zeigt „kein Batteriealarm“ |

`test_flag_vectors` vergleicht die Flagnamen mit dem Text, den wmbusmeters für dieselben öffentlichen
Testtelegramme ausgibt (465 Vektoren aus den Treiberbeschreibungen):

| Ergebnis | Anzahl |
|---|---|
| gleich | 47 |
| abweichend | 0 |
| nicht abgedeckt (Flags aus herstellereigenen Datenblöcken: IZAR, Apator, Hydrodigit, Q heat 5.5 US, Gran-System u. a.) | 17 |
| nur TPL-Status erwartet, kein Flag-Datensatz im Telegramm | 69 |
| übersprungen (verschlüsselt bzw. vorab entschlüsselte Simulation, kabelgebundenes M-Bus) | 332 |

Nicht auf Hardware geprüft: Batteriewarnung aus Herstellerflags (kein eigenes Gerät mit solchen Flags in
Reichweite), Q heat 5.5 Energiedifferenzen (kein eigener Wärmezähler), MQTT-Sensoren für Prozent, Restlaufzeit und
Spannung. Die Herstellerflags der Geräte in Reichweite werden nicht ausgewertet, weil Zusatzwerte nur für eigene
Zähler gebildet werden.

### Nachtrag: alle drei Boards, Dateisystem des T3 voll

Danach wurden auch das Heltec V4.3 (COM8) und der T3 (COM7) mit Firmware und Weboberfläche geflasht. Beim
Dateisystem-Abbild des T3 meldete mklittlefs `File system is full`: Die 128 KB LittleFS-Partition des T3
(`min_spiffs.csv`) war mit den gewachsenen Hilfe- und Batterietexten um einen 4-KB-Block zu klein, `openapi.json`
landete nur abgeschnitten im Abbild. Der Upload selbst meldete trotzdem SUCCESS.

Abhilfe in `tools/build_web.py`:

* Reine Kommentarzeilen in `app.js` werden beim Bau entfernt (gzip 66 491 → 65 146 Bytes, ein Block weniger).
* `favicon.ico` enthält nur noch 16 und 32 Pixel (die Seite nutzt ohnehin das eingebettete SVG), das
  Home-Bildschirm-Symbol ist als Palettenbild gespeichert (5 389 → 2 954 Bytes, optisch gleich).
* Neue Prüfung: Das Skript schätzt die LittleFS-Blöcke (CTZ-Liste je Datei, Verzeichnispaare, 2 Blöcke Reserve)
  und bricht ab, wenn die Dateien nicht in die 128 KB passen; unter 2 freien Blöcken gibt es eine Warnung.

| Prüfung | Ergebnis |
|---|---|
| Schätzung alter Stand | 31 von 30 nutzbaren Blöcken (passt nicht, wie mklittlefs) |
| Schätzung neuer Stand | 28 von 30 |
| mklittlefs mit Füllblöcken | genau 2 weitere 4-KB-Dateien passen, Schätzung stimmt |
| Upload LittleFS auf COM7, COM8, COM9 | ohne Fehlermeldung |
| `/openapi.json`, `index.html`, `app.js` auf allen drei Boards | HTTP 200, JSON gültig |

## TTGO LoRa32 V2.0 unter Linux, Absturz bei Kommando im Bootvorgang (2026-12-06)

Erster Start des Profils `ttgo_lora32_v2_0_sx1276` auf echter Hardware (Debian, `/dev/ttyUSB1`, CP2104).
Bootprotokoll: SX1276 RegVersion 0x12, SPI und Readback in Ordnung, OLED gefunden, C1/T1 auf 868,95 MHz
gestartet, LittleFS eingebunden, Geräte-WLAN aktiv. Empfang eigener Zähler und SD-Karte nicht geprüft.

| Befund | Status |
|---|---|
| **Bug:** `wmbusscope.py status` über USB ohne Antwort: Das CLI startete das Board beim Öffnen neu (Linux), das Kommando kam im Bootfenster an, bevor `net::begin()` den Mutex angelegt hatte → `assert failed: xQueueSemaphoreTake` in `net::transactionState()` → Panic | behoben: Mutexe von net, mqtt, mail und storage werden beim ersten Zugriff threadsicher angelegt (`core/lazy_mutex.h`) |
| **Bug:** dasselbe im Safe Mode, dort wird `net::begin()` nie aufgerufen; `status` über USB stürzte jedes Mal ab | behoben (wie oben); Schreibbefehle für Speicher und E-Mail im Safe Mode jetzt `unavailable` wie bei MQTT und Display |
| **Bug:** `led::fillStatus()` sperrte einen noch nicht angelegten Mutex | behoben (Standardwerte, solange das LED-Modul nicht gestartet ist) |
| **Bug:** Jeder CLI-Aufruf über USB startete das Board unter Linux neu und unterbrach den Empfang | behoben im CLI (siehe D7 Nachtrag) |

| Prüfung | Ergebnis |
|---|---|
| 80 × `status` ab Öffnen des Ports (mit Reset), alte Firmware | Panic nach dem ersten Kommando |
| dasselbe, neue Firmware | 0 Panics, erste Antwort bei 104 ms Uptime |
| 3 CLI-Aufrufe `status` nacheinander | gleiche Boot-ID, kein Reset, je 0,4 s (vorher 1,2 s und Reset) |
| `--reset status` | neue Boot-ID, Antwort nach dem Neustart |
| Testfirmware mit erzwungenem Safe Mode: `status`, `mqtt`, `mail`, `led`, `storage`, `diagnostics` | Antwort ohne Absturz, Empfang läuft (`scanning`) |
| dieselbe: `network`, `storage_format`, `storage_action`, `mail_set`, `mail_test` | `unavailable` |
| Build `heltec_v4_sx1262` (ESP32-S3, Atomics in `lazy_mutex.h`) | build passed, nicht geflasht |
| CLI unter Windows und mit nativem USB (ESP32-S3) nach der Änderung | nicht getestet |

### Nachtrag: Neustart alle 1–2 Minuten ohne SD-Karte (2026-12-06)

Mit Heim-WLAN und ohne eingelegte SD-Karte startete das Board alle 1–2 Minuten neu:
`CORRUPT HEAP: Bad head … assert failed: multi_heap_free`, Backtrace `storage::tryMount()` → `unmountFs()` →
`sdcard_unmount()` → `f_mount(NULL)` → `ff_del_syncobj()` → `vQueueDelete()`.

Ursache in `sdcard_mount()` von Arduino-ESP32 2.0.17: Scheitert `f_mount()` (keine Karte, kein Dateisystem), gibt
`esp_vfs_fat_unregister_path()` das FATFS-Objekt frei, FatFs behält den Zeiger darauf aber in seiner
Laufwerkstabelle. Der nächste Mount-Versuch (alle 30 s) löscht dann einen „Mutex“ aus freigegebenem Speicher.
Betroffen sind alle Boards mit SD-Slot, solange keine Karte steckt.

| Befund | Status |
|---|---|
| **Bug:** Heap-Beschädigung bei Mount-Wiederholung ohne SD-Karte | behoben: eigene `mountCard()` mit denselben Schritten, nach einem Fehlschlag zuerst `f_mount(NULL)`, dann Freigabe |

| Prüfung | Ergebnis |
|---|---|
| Aufzeichnung vor der Korrektur | Absturz nach 36 s Mitschnitt, `reset=panic` |
| 6 min ohne Karte nach der Korrektur, Status alle 30 s | gleiche Boot-ID, 13 fehlgeschlagene Mount-Versuche, freier Heap 84–87 KB ohne Abwärtstrend |
| Mit eingelegter SD-Karte auf diesem Board | nicht getestet (keine Karte eingelegt) |

## SD-Fehler auf dem T3 V1.6 bestätigt (2026-12-06)

Gegenprobe des Mount-Fixes auf einem zweiten Board mit SD-Slot: LILYGO T3 V1.6 an COM7 (CP2104),
Firmware aus `main` nach dem Merge von PR #1, über USB als Update geflasht (Einstellungen und Zähler erhalten).
Mit eingelegter Karte band das Board sauber ein (SDHC 32 GB, FAT16, `mount_failures` 0). Danach die Karte
im laufenden Betrieb gezogen und drei Minuten beobachtet.

| Prüfung | Ergebnis |
|---|---|
| 3 min ohne Karte, Status alle 20 s | gleiche Boot-ID über alle 10 Messungen, Uptime läuft durch (119 → 318 s), kein Neustart |
| Mount-Wiederholungen ohne Karte | `mount_failures` 0 → 8, Zustand `no_card`, `last_error` „telegram file write failed“ |
| Heap während der drei Minuten | 74–85 KB, kein Abwärtstrend |
| Empfang während des Tests | lief weiter (`SCANNING`), abgesicherter Modus aus |

## Eigenbau-Firmware, Phase 1 (2026-12-06)

Stand nach 1.0.0-beta.4, veröffentlicht mit 1.0.0-beta.5 (D48). Geräte: LILYGO T3 V1.6 (ESP32-PICO-D4, SX1276, COM7) und Heltec V4.2
(ESP32-S3R2, GC1109, SX1262, COM9). Beide bekamen die Eigenbau-Firmware, die Pins wurden über das CLI eingetragen.

**Bau und Unit-Tests:** `custom_esp32` (81,7 % des App-Bereichs), `custom_esp32s3` (77,5 %) und alle elf festen Boards
bauen. Auf dem T3 bestehen alle 50 Tests, davon 9 neue in `test_hwcfg`.

**Belegung und Verdrahtungstest:**

| Prüfung | T3 (SX1276) | V4.2 (SX1262) |
|---|---|---|
| Erster Start ohne Einstellung | `radio_not_configured`, kein Fehler, USB antwortet | USB antwortet (Health nicht abgefragt) |
| Gesperrte und doppelte Pins | abgelehnt (Flash, UART, GPIO 12, 16/17 beim PICO, reine Eingänge) | abgelehnt (Flash/PSRAM, USB) |
| CS an freiem Pin | `no_response` | `no_response` |
| RST an freiem Pin | `reset_no_effect` | `reset_no_effect` |
| DIO1 offen | `irq_no_signal` | `irq_no_signal` |
| DIO1 mit DIO0 vertauscht | `irq_no_signal` | – |
| BUSY offen | – | `busy_no_signal` |
| Quarz statt TCXO eingestellt | – | `chip_setup_failed` |
| Falscher Chip eingestellt | `wrong_chip`, nennt SX1276 | `wrong_chip`, nennt SX1262 |
| Richtige Belegung | bestanden, nach 60 s übernommen | bestanden, nach 60 s übernommen |
| Danach eine falsche Belegung | vorherige bleibt aktiv | vorherige bleibt aktiv |
| Mehrfacher Reset während der Prüfung | nicht getestet | beim vierten Start `interrupted`, vorherige bleibt aktiv |
| Ablauf über HTTP | nicht getestet | bestanden |

**Empfang** (10 bis 15 statt 60 Minuten je Lauf, nacheinander gemessen, deshalb nur als grober Vergleich geeignet):

| Firmware | T3: CRC gültig | je min | V4.2: CRC gültig | je min |
|---|---|---|---|---|
| beta.4, Board (rund 47 min davor) | 172 | 3,6 | 125 | 2,7 |
| Eigenbau (15 min) | 63 | 4,2 | 47 | 3,1 |
| neuer Stand, Board (9 min) | 40 | 4,4 | 27 | 3,0 |

In den Läufen mit neuem Stand gab es keine FIFO-Überläufe, Queue-Verluste, Reinitialisierungen oder Funkfehler, und
beide Geräte empfingen eigene Zähler. Ein Nachteil gegenüber der Board-Firmware ist nicht erkennbar. Beim V4 schaltete `rxen` = 2
den Verstärker ein, so wie es die Board-Firmware tut.

Die Board-Firmware lehnt `hardware set` mit `not_supported` ab. Beide Geräte laufen wieder mit beta.4 und ihren vorherigen
Einstellungen.

**Nicht getestet:** Absturz während der Prüfung auf Hardware (nur Unit-Test), WROOM, WROVER, S3 mit Octal-PSRAM,
S3 über UART0, frei verdrahtete Module, Erkennung eines CC1101, `tcxo_en`, `txen`, Lasttest und Dauerlauf.

## Eigenbau-Firmware, Phase 2: CC1101-Treiber (2026-12-06)

Veröffentlicht mit 1.0.0-beta.5 (D49). **Ein CC1101 war nicht vorhanden.** Geprüft sind die Treiberlogik gegen einen simulierten Chip
und auf T3 V1.6 (COM7) und Heltec V4.2 (COM9), dass SX1276 und SX1262 mit der neuen Firmware weiter funktionieren.

**Bau:** `custom_esp32` (82,0 % des App-Bereichs), `custom_esp32s3` (77,8 %) und alle elf festen Boards bauen.

**Unit-Tests auf dem T3:** `test_cc1101` 9 von 9, `test_hwcfg` 10 von 10. `test_wmbus`, `test_netutil` und `test_catalog`
wurden nicht wiederholt. Zwei absichtlich eingebaute Fehler (FIFO während des Empfangs ganz geleert, Statusregister nur
einmal gelesen) haben die Tests erkannt.

**Verdrahtungstest:** Alle Fälle aus Phase 1 bis auf mehrfachen Reset und HTTP wiederholt, alle bestanden. Neu: Ist
„CC1101“ eingestellt, aber ein anderer Chip angeschlossen, meldet die Firmware `wrong_chip` und nennt SX1276 (T3) oder
SX1262 (V4.2).

**Empfang mit SX1276 und SX1262** (11 bis 13 statt 60 Minuten, nicht gleichzeitig mit Phase 1 gemessen):

| Eigenbau-Firmware | T3: CRC gültig | je min | V4.2: CRC gültig | je min |
|---|---|---|---|---|
| Phase 1 (15 min) | 63 | 4,2 | 47 | 3,1 |
| Phase 2 (13,2 / 11,3 min) | 50 | 3,8 | 26 | 2,3 |

Beide Werte sind niedriger als in Phase 1. Bei so wenigen Telegrammen kann das Zufall oder die andere Uhrzeit sein, ein
kleiner Nachteil ist damit aber nicht ausgeschlossen. Die Treiber für SX1276 und SX1262 wurden nicht geändert. Keine FIFO-Überläufe, Queue-Verluste, Reinitialisierungen oder
Funkfehler, auf dem T3 ein wiederholter Empfangsstart (`arm_retries`). Beide empfingen je zwei Telegramme eigener Zähler.

**Testpaket** (`tools/make_testbuild.py`, inzwischen entfernt): Anleitung auf dem T3 mit den Dateien aus dem ZIP durchgespielt. Flashen ab 0x0 und
erster Start in Ordnung. Mit den CC1101-Pins aus der Anleitung kam `no_response` (kein CC1101 angeschlossen), mit den Pins des
T3 wurde der SX1276 übernommen und empfing 8 gültige Telegramme in gut einer Minute. Die Datei für den ESP32-S3 wurde
nicht als Ganzes geflasht, nur dieselbe Firmware einzeln auf dem V4.2.

Beide Geräte laufen wieder mit beta.4 und ihren vorherigen Einstellungen.

**Nicht getestet:** alles am echten CC1101, also SPI-Anbindung, GDO-Leitung, Empfang, Reichweite, Verhalten unter Last und
Dauerlauf. Dafür gibt es `docs/TEST_CC1101.md`.

## Eigenbau-Firmware, Phase 3: Einrichtung in der Weboberfläche (2026-12-07)

Veröffentlicht mit 1.0.0-beta.5 (D50). Gerät: T3 V1.6 (COM7) mit `custom_esp32` und neuer Flash-Aufteilung.

**Bau:** `custom_esp32` (84,9 % des kleineren App-Bereichs), `custom_esp32s3` (80,5 %), `t3_v1_6_sx1276` (79,1 %). Die
übrigen festen Boards wurden nach dieser Änderung nicht neu gebaut. Weboberfläche: 29 von 30 Blöcken auf festen 4-MB-Boards
(unverändert), 30 von 62 in der Eigenbau-Firmware. Unit-Tests auf dem T3: `test_hwcfg` 11 von 11.

| Prüfung im Browser | Ergebnis |
|---|---|
| Wechsel auf die neue Aufteilung | WLAN und Zähler bleiben erhalten |
| Dashboard ohne Funkmodul | Hinweis mit Link zur Einrichtung |
| CC1101 nach Vorschlag, kein Modul angeschlossen | „Kein Funkchip antwortet“ mit den zu prüfenden Leitungen |
| SX1276 mit den Pins des T3 | bestanden, nach 60 s übernommen, Empfang läuft (9 gültige Telegramme kurz danach) |
| CC1101 eingestellt, SX1276 verbaut | nennt den SX1276, vorherige Belegung und Empfang laufen weiter |
| Versuch verwerfen, Funkmodul entfernen | wie erwartet |
| Pflichtfeld leer, Pin doppelt | wird vor dem Speichern gemeldet |
| Test von einem anderen Client gestartet | Seite zeigt ihn an und sperrt das Speichern |
| Breite 375 Pixel | kein seitliches Scrollen |

**Nicht getestet:** Einrichtung über das Geräte-WLAN, SX1262 und ESP32-S3 mit der neuen Seite und Aufteilung auf Hardware,
echtes Handy, CC1101.

## 1.0.0-beta.5: WLAN-Einrichtung, Installationsseite, SD-Pins (2026-12-07)

D51 bis D53. Geräte: T3 V1.6 (COM7, mehrfach komplett gelöscht) und Heltec V4.2 (COM9,
Einstellungen erhalten). Das Hauptgerät wurde nicht angefasst.

**Unit-Tests auf dem T3:** 68 von 68, davon neu `test_improv` (6, mit den DNS-Antworten) und `test_sd_card`.

**Offenes Einrichtungs-WLAN** (Eigenbau-Firmware auf dem gelöschten T3, Client war ein PC):

| Prüfung | Ergebnis |
|---|---|
| Einrichtungsseite, Umleitung fremder Adressen, DNS | in Ordnung |
| 68 übrige API-Befehle, WebSocket, App der Weboberfläche | abgelehnt |
| Abschluss ohne Heim-WLAN und ohne Passwort | abgelehnt |
| Falsches WLAN-Passwort | gemeldet, nichts gespeichert, neuer Versuch möglich |
| Richtiges Passwort | verbunden, AP-Passwort gespeichert, offenes WLAN nach 67 s zu |
| Betrieb ohne Heim-WLAN | Geräte-WLAN startet mit Passwort neu, volle Oberfläche |
| 15 Minuten ohne Einrichtung | WLAN aus, Einrichtung über USB geht weiter |
| BOOT-Taste (über DTR nachgebildet) | 4 s und 33 s ohne Wirkung, 12 s setzt das Netzwerk zurück |

**Improv über USB:**

| Prüfung | T3, Eigenbau | V4.2, feste Firmware | T3, feste Firmware |
|---|---|---|---|
| Zustand, Geräteinfo, WLAN-Suche | in Ordnung | in Ordnung (natives USB) | in Ordnung |
| JSON und Improv gemischt, abgebrochenes Paket | in Ordnung | in Ordnung | nicht getestet |
| WLAN nicht vorhanden oder Passwort falsch | bisherige Einstellung bleibt | bisherige bleibt (nicht vorhandenes WLAN) | nicht getestet |
| Richtiges WLAN | verbunden, Adresse stimmt | nicht getestet | nicht getestet |
| Passwort in der seriellen Ausgabe | nein | nein | nicht getestet |

**SD-Pins** (T3, Eigenbau): fehlender, doppelter und gesperrter Pin sowie Pins des Funkmoduls werden abgelehnt, ebenso
SD-Pins beim Funkmodul. Mit den Pins des T3 sucht die Firmware die Karte und meldet `no_card`. Es steckte keine Karte,
deshalb ist das Schreiben auf eine Karte mit der Eigenbau-Firmware **nicht getestet**. Entfernen und Hinweistexte auf den Seiten
„Aufzeichnung“ und „Verlauf“ in Ordnung.

**Installationsseite** (fertige Dateien, echtes Fenster von ESP Web Tools, echter T3; nur die Anschlussauswahl des Browsers war durch
eine Testbrücke ersetzt):

| Prüfung | Ergebnis |
|---|---|
| Update eines Entwicklungsstands von beta.4 | 109 s, Testzähler und Funkmodul-Einstellungen erhalten |
| Wechsel von fester auf Eigenbau-Firmware mit „Erase User Data“ | in Ordnung, danach kommt die WLAN-Frage mit Netzliste von selbst |
| WLAN-Frage übersprungen | Gerät wird mit beta.5 erkannt, WLAN lässt sich weiter einrichten |

**Eigenbau-Firmware auf dem ESP32-S3** (V4.2, Dateien und Befehl aus `FLASHEN.txt`, neue Flash-Aufteilung): startet ohne
Einstellungen, SX1262 nach Eingabe der Pins erkannt und nach 60 s übernommen. Nach 7,6 Minuten 488 gültige und 131 fehlerhafte
Telegramme, keine FIFO-Überläufe, Queue-Verluste, Reinitialisierungen oder Funkfehler. Danach wieder beta.4 mit den vorherigen
Einstellungen.

**Feste Boards mit der neuen Firmware:** V4.2 per Update (Einstellungen erhalten, WLAN verbunden, Health `ok`, nach 6,6
Minuten 413 gültige Telegramme, davon 9 eigene, 118 fehlerhafte, keine FIFO-Überläufe). T3 gelöscht und nach `FLASHEN.txt` neu
installiert: startet, Display erkannt, Empfang läuft, Geräte-WLAN weiter mit WPA2. Das sind Kurztests, kein Vergleich der
Empfangsrate und kein Dauerlauf.

**Nicht getestet** (Stand der Veröffentlichung): Anschlussauswahl in Chrome oder Edge, Einrichtungsseite auf dem Handy
und ihr automatisches Öffnen, Heim-WLAN auf einem anderen Kanal als 6, Ablehnung eines zweiten Handys im Einrichtungs-WLAN, Displayseiten zum offenen WLAN,
SD-Karte mit der Eigenbau-Firmware, CC1101 auf echter Hardware.

**GitHub-Workflow der Installationsseite** (bei der Veröffentlichung am 07.12.2026): Der erste Lauf baute die Seite,
scheiterte aber beim Ausrollen, weil GitHub das eben hochgeladene Paket noch nicht kannte. Der zweite Lauf war
erfolgreich. Seitdem sind Bauen und Ausrollen zwei getrennte Jobs.

**Nachtrag, Test durch den Nutzer** (07.12.2026, nach der Veröffentlichung): Installation im Browser erfolgreich, das Gerät
hat sich danach mit dem WLAN verbunden. Browser und Board sind nicht festgehalten. Die übrigen Punkte unter „Nicht
getestet“ bleiben offen, ebenso Firefox und Chrome auf Android.

## CC1101: erste Rückmeldung mit echtem Modul (2026-12-07, Untersuchung läuft)

Quelle: [Issue 2](https://github.com/SleXx88/wMBusScope/issues/2). ESP32 im D1-mini-Format, CC1101-Modul mit 868-MHz-Aufdruck,
GDO2 an GPIO16, 1.0.0-beta.5. Die Messungen stammen vom Autor des Issues, nicht von eigener Hardware. **Gültige Telegramme
gibt es bisher nicht**, der Vermerk „noch nicht auf echter Hardware getestet“ bleibt deshalb stehen.

| Messung | IRQs | Sync erkannt | ungültiger Anfang | vollständig | CRC gültig |
|---|---|---|---|---|---|
| 1 (Profil und Dauer unbekannt) | 58 | 15 | 15 | 0 | 0 |
| 2 (`C1T1_WIDE`, rund 15 min) | 177 | 77 | 68 | 9 (C1, Frame A) | 0 |

* **Verdrahtung:** Der Einrichtungstest ist bestanden, Interrupts kommen an. Keine FIFO-Überläufe, Timeouts oder Queue-Verluste.
* **Verworfene Anfänge (Messung 2):** 63-mal mindestens zwei ungültige T1-Symbole, 3-mal genau eines, 2-mal falsches
  C-Präfix. Bei reinem Zufall wären unter den 66 T1-Anfängen rund 3 mit genau einem ungültigen Symbol zu erwarten, das
  passt zu Rauschen.
* **Die 9 C1-Telegramme** sind sehr wahrscheinlich echt: Durch Zufall wären bei 77 Versuchen etwa 0,02 solcher Anfänge zu
  erwarten. RSSI: 2 zwischen -100 und -90 dBm, 6 zwischen -90 und -80, 1 zwischen -80 und -70. Warum alle beschädigt sind,
  ist offen.
* **T1:** kein Telegramm. Die Wasserzähler des Autors kamen mit ESPHome als T1 an.
* **Vergleich mit seinem ESPHome-Treiber** (SzczepanLeon 4.1.4, Frequenz nicht angepasst): Frequenz und Modemregister sind
  gleich wie in `C1T1_WIDE`, der Ablauf beim Auslesen ist im Wesentlichen gleich. Eine Frequenzkorrektur ist deshalb
  vorerst nicht geplant. Ein Fehler im eigenen Treiber ist nicht ausgeschlossen.

**Angefragt, Antwort offen:** 30 Minuten mit `C1T1_WIDE` in 1 bis 2 m Abstand zum Wasserzähler, dazu die Ausgabe von
`/api/v1/statistics` und die Anzahl unter „Geräte in Reichweite“. Kommt auch dort nichts Gültiges an, Gegenprobe mit
ESPHome am selben Platz.

**Wie es weitergeht:**

* Gültige Telegramme neben dem Zähler: Der Treiber empfängt, dann geht es um Antenne, Standort und Filterbreite.
* Starkes Signal, aber weiter beschädigt, oder ESPHome empfängt am selben Platz: Fehler im Treiber suchen, dafür eine
  Testversion mit mehr Messwerten bauen (Lage des ersten defekten Blocks, FREQEST, LQI).
* Bis dahin bleibt der Treiber unverändert. [Issue 3](https://github.com/SleXx88/wMBusScope/issues/3) (Upload in einen
  S3-Speicher) kommt danach und ist noch nicht beantwortet.

## 2026-12-08 – SX1276: AFC-Wert löschen (Issue 4, Untersuchung läuft)

**Anlass:** Issue 4. Ein T3 V1.6.1 mit 1.0.0-beta.5 empfängt einen Sensus iPERL (T1, rund −36 dBm, unter 2 m Abstand) nur
selten. In 23,9 Stunden mit `C1T1_WIDE` kamen 4 Telegramme an, bei einem nanoCUL am selben Zähler 11. Alle 4 waren gültig,
Überläufe und CRC-Fehler 0, fremde Telegramme 0, dazu 345 Präambeln ohne Sync-Wort. Mit `C1T1` kam laut Meldung nichts
Gültiges an.

**Vermutung:** Der SX1276 behält den Korrekturwert der AFC (`RegAfc`), bis die nächste AFC läuft. Löst Rauschen die AFC aus,
wartet der Empfänger verstimmt auf das nächste Telegramm.

**Änderung (noch nicht veröffentlicht):** `RegAfcFei` (0x1A) mit `AfcAutoClearOn`, dazu `AfcClear` vor jedem neuen Warten auf
eine Präambel. Neu in `/statistics`: `freq_offset`, die von der AFC ausgeglichene Abweichung in Stufen von 10 kHz. Das
Build-Flag `MS_TEST_AFC_HOLD` ergänzt für den Vergleich zwei Profile mit dem alten Verhalten (`…_AFCHOLD`).

**Messung am T3 V1.6** (USB, ohne WLAN): vier Einstellungen im Wechsel, je 4 Blöcke zu 150 s, zusammen rund 10 min je
Einstellung. Referenz daneben: Heltec V4 mit 1.0.0-beta.4, unverändert `C1T1`.

| Einstellung | CRC gültig | T1 (gültig und ungültig) | CRC ungültig | Präambel ohne Sync | Referenz gültig | AFC beim Warten über 30 kHz |
|---|---|---|---|---|---|---|
| `C1T1` neu | 36 | 10 | 10 | 305 | 45 | 0 % |
| `C1T1` alt | 38 | 12 | 15 | 281 | 47 | 51 % |
| `C1T1_WIDE` neu | 26 | 3 | 0 | 41 | 39 | 0 % |
| `C1T1_WIDE` alt | 34 | 9 | 0 | 41 | 44 | 53 % |

* Die Verstimmung beim Warten ist nachgewiesen (Stichproben von `RegAfc` etwa alle 3 s), mit der Änderung tritt sie nicht auf.
* Ein besserer Empfang ist **nicht** nachgewiesen: neu 62, alt 72 gültige Telegramme, Verhältnis 0,86 (95 % Vertrauensbereich
  0,61 bis 1,21). Die Stichprobe ist zu klein, um eine Verschlechterung auszuschließen.
* FIFO-Überläufe, Timeouts, Queue-Verluste und Funkfehler: 0 in allen Einstellungen.
* Ob die Änderung bei Issue 4 hilft, ist offen. Andere mögliche Ursachen sind Übersteuerung durch den kurzen Abstand und eine
  Frequenz- oder Taktabweichung von Zähler oder Board.

**Offen:** längerer Vergleich über Nacht. Die Änderung kommt nur in die nächste Version, wenn der Empfang dabei mindestens
gleich gut bleibt. Der Melder testet außerdem mit 5 bis 10 m Abstand.

## 2026-12-08/09 – CC1101 auf eigener Hardware: Starthänger behoben, erste gültige Telegramme

**Aufbau:** ESP32-D0WDQ6 (4 MB, ohne OLED) mit CC1101-Modul (Version 0x04), SCK 18, MISO 19, MOSI 23, CSN 5, GDO an GPIO4.
Daneben T3 V1.6 (SX1276) und Heltec V4 (SX1262). Ob Modul und Antenne für 868 MHz ausgelegt sind, ist noch nicht bestätigt.

**Fehler in 1.0.0-beta.5:** Nach einem normalen Reset bleibt der Start nach „oled not found“ stehen, USB und Weboberfläche
antworten nicht. Nach jedem Reset des Chips liegt an GDO0 ein Takt von rund 135 kHz (`IOCFG0` = 0x3F). Ist GDO0 die
Interrupt-Leitung, weckt er den Funk-Task ununterbrochen, und der Rest des Starts kommt nicht mehr an die Reihe. Direkt nach
der Einrichtung fällt das nicht auf, weil der Verdrahtungstest die Leitung vorher umstellt. GDO2 führt diesen Takt nicht.
Behoben: Der Treiber legt beide GDO-Leitungen nach jedem Reset auf Low. Danach 5 von 5 Neustarts in Ordnung, Treibertests auf
dem Board 9 von 9 bestanden.

**Empfang:** Im schmalen Profil kam zunächst nichts Gültiges an, im breiten wenig. Eine Testfirmware (Build-Flag
`MS_TEST_CC1101`, USB-Kommando `cc1101_test`) misst Pegel und `FREQEST`, während T3 und V4 zeigen, wann ein Telegramm in der
Luft war. Bei starken Signalen lag `FREQEST` bei 47 bis 50, also rund +75 bis +79 kHz. Der Chip kann im breiten Profil höchstens
etwa 81 kHz ausgleichen, im schmalen 58 kHz. Mit `FSCTRL0` = 0x32 lag `FREQEST` bei -3 bis 0, das Modul weicht also um rund
76 kHz ab.

| Einstellung CC1101 | Dauer | CRC gültig | Vergleich in derselben Zeit |
|---|---|---|---|
| `C1T1` | 5 min | 0 | T3 15, V4 21 |
| `C1T1_WIDE` | 4 min | 7 | T3 17, V4 23 |
| `C1T1_WIDE` | 4 min | 2 | T3 18, V4 19 |
| `C1T1_WIDE`, `FSCTRL0` 0x32 | 2,5 min | 3 | T3 9, V4 12 |
| `C1T1`, `FSCTRL0` 0x32 | 2,5 min | 3 | T3 13, V4 10 |

Kurze Stichproben, daraus folgt noch keine Empfangsquote. T1 kam beim CC1101 bisher nicht an, und viele Telegramme liegen bei
ihm deutlich schwächer als bei den anderen Boards. Ob dieselbe Abweichung Issue 2 erklärt, ist offen.

## 2026-12-09 – Nachtmessung mit drei Boards: AFC (Issue 4) und Frequenzausgleich beim CC1101

**Aufbau:** T3 V1.6 (SX1276, Testfirmware mit `MS_TEST_AFC_HOLD`), Heltec V4 (SX1262, 1.0.0-beta.4, immer `C1T1`, Referenz)
und ESP32 mit CC1101 (Testfirmware mit `MS_TEST_CC1101`, Antenne ein Stück Draht von rund 8,2 cm), alle drei nur über USB,
ohne WLAN-Last. Blöcke zu 5 min, T3 und CC1101 wechseln in jedem Durchgang in gemischter Reihenfolge zwischen vier
Einstellungen. Jedes Telegramm mit gültiger CRC wird über Adresse und Zeit (±3 s) einzeln zwischen den Boards abgeglichen.
Kennungen bleiben im Messskript, ausgewertet werden nur Zahlen.

**Dauer:** 00:33 bis 06:33 Uhr, 68 Blöcke, kein Ausfall und kein Neustart. Ab etwa 05:45 Uhr stieg die Zahl der Telegramme in
der Umgebung auf das Zehnfache. Dabei lief die Geräteliste des T3 über, und die Abfrage wurde zu langsam für den Abgleich
einzelner Telegramme. Ausgewertet sind deshalb die 59 Blöcke bis 05:41 Uhr (5,0 Stunden, rund 75 min je Einstellung).
Bereichsangaben sind 95-%-Vertrauensbereiche, blockweise gezogen.

**T3: AFC alt gegen neu.** Anteil der Telegramme des V4, die der T3 ebenfalls gültig empfängt:

| Einstellung T3 | Anteil | AFC beim Warten über 30 kHz |
|---|---|---|
| `C1T1` neu | 64,7 % (238/368) | 0 % |
| `C1T1` alt | 65,4 % (208/318) | 65 % |
| `C1T1_WIDE` neu | 59,5 % (204/343) | 0 % |
| `C1T1_WIDE` alt | 61,3 % (215/351) | 26 % |

* Neu gegen alt, beide Profile zusammen: −1,1 Prozentpunkte (−5,4 bis +3,1). Einzeln `C1T1` −0,7 (−7,6 bis +5,8),
  `C1T1_WIDE` −1,8 (−6,7 bis +3,4). Ein Unterschied im Empfang ist nicht nachweisbar, eine Verschlechterung über etwa
  5 Punkte ist unwahrscheinlich.
* Die Verstimmung beim Warten ist mit der Änderung verschwunden.
* Breites gegen schmales Profil am T3: bei starken Signalen +24 Punkte (+18 bis +30), bei T1 −14 Punkte (−23 bis −5),
  insgesamt −4,6 Punkte. Das Standardprofil bleibt `C1T1`.
* Entscheidung: Die Änderung kommt in 1.0.0-beta.6 (D54). Die Hilfe empfiehlt „C1T1 breit“ jetzt nur noch für starke
  Signale am SX1276 (neuer Abschnitt „Welches Profil?“), vorher riet sie bei schwachem Signal dazu.

**CC1101: mit und ohne Ausgleich von 76 kHz** (`FSCTRL0` = 0x30). Anteil der Telegramme des V4:

| Einstellung CC1101 | Anteil | CRC gültig / ungültig | Abweichung bei starkem Signal (Median) |
|---|---|---|---|
| `C1T1` | 10,7 % (38/356) | 40 / 17 | +57 kHz (Grenze des Chips) |
| `C1T1`, Ausgleich | 21,0 % (76/362) | 81 / 25 | +2 kHz |
| `C1T1_WIDE` | 18,3 % (55/300) | 56 / 26 | an der Grenze von ±81 kHz |
| `C1T1_WIDE`, Ausgleich | 12,4 % (45/362) | 46 / 36 | +2 kHz |

* Im schmalen Profil bringt der Ausgleich +10,3 Punkte (+4,3 bis +16,8), bei starken Signalen +24 Punkte. Im breiten Profil
  bringt er nichts (−5,9 Punkte), mit Ausgleich ist das schmale Profil besser als das breite (+8,6 Punkte).
* Auch ohne Ausgleich kommen im schmalen Profil gültige Telegramme an (40 in 76 min). Daraus kann die Firmware die
  Abweichung selbst lernen, ein breites Startprofil ist nicht nötig.
* Der CC1101 empfängt dieselben Telegramme im Median 27 dB schwächer als der V4 (T3: 18 dB). Mit der Drahtantenne ist das
  kein Vergleich der Funkchips, sondern des ganzen Aufbaus.
* T1: kein gültiges T1-Telegramm am CC1101 in 5 Stunden. Die sechs T1-Geräte in Reichweite kommen schon am V4 nur mit −66 bis
  −74 dBm an, beim CC1101 also bei etwa −93 bis −100 dBm. Das stärkste davon kam zweimal fehlerfrei an (−90,5 dBm). Der
  Pegel erklärt das Fehlen, ein Fehler im T1-Pfad ist damit nicht nachgewiesen, aber auch nicht ausgeschlossen.
* Entscheidung: automatischer Frequenzausgleich in der normalen Firmware (D55).

## 2026-12-09 – WLAN mit mehreren Zugangspunkten gleichen Namens (Issue 5)

**Anlass:** Issue 5. In einem Mesh-Netz verbindet sich das Gerät mit einem weit entfernten Zugangspunkt, obwohl ein näherer
mit demselben Namen viel stärker ankommt.

**Ursache:** Arduino-ESP32 2.0.17 stellt beim Verbinden `WIFI_FAST_SCAN` ein. Der ESP32 nimmt dann den ersten Zugangspunkt
mit passendem Namen, den er beim Durchgehen der Kanäle findet, nicht den stärksten.

**Änderung:** `WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN)` und `WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL)` vor dem ersten
Verbinden (`net_manager.cpp`). Das gilt für jeden Verbindungsversuch, auch nach einem Abbruch. Solange die Verbindung steht,
wechselt das Gerät nicht (kein Roaming).

**Test:** Zwei Test-Zugangspunkte mit demselben Namen und Passwort, ein ESP32 auf Kanal 1 mit 2 dBm Sendeleistung, ein zweiter
auf Kanal 11 mit 19,5 dBm. Am Heltec-V4-Testgerät kamen sie mit −57 und −26 dBm an. Das Gerät bekam die Testdaten über USB
als unbestätigte Netzwerkänderung (`network_set`) und wurde danach jedes Mal mit `network_rollback` ins Heim-WLAN
zurückgesetzt.

| Firmware | gewählter Zugangspunkt | Zeit bis verbunden | zurück im Heim-WLAN |
|---|---|---|---|
| 1.0.0-beta.4 | 3 von 3 Kanal 1, −57 dBm | 2 s | 3 von 3, 2 s |
| 1.0.0-beta.6 | 4 von 4 Kanal 11, −27 dBm | 6 s | 4 von 4, 6 bis 9 s |

* Behoben. Der Verbindungsaufbau dauert rund 4 s länger, weil alle Kanäle abgesucht werden.
* Ein erster Versuch mit vertauschten Rollen war nicht aussagekräftig: Wegen der Abstände kam der Zugangspunkt mit 2 dBm
  stärker an als der mit 19,5 dBm, beide Versionen wählten ihn.
* Das Heim-WLAN hat selbst drei Zugangspunkte gleichen Namens (Kanal 1 und zweimal Kanal 13). Je nach Pegel wählte beta.6
  nach den Rücksetzungen Kanal 1 oder 13, beide lagen innerhalb weniger dB.
* Nicht geprüft: FRITZ!Box-Mesh mit Band Steering, WPA3. Die Rückmeldung des Melders steht aus.

## 2026-12-09 – 1.0.0-beta.6 auf drei Boards

**Release-Dateien:** alle 13 Varianten mit `tools/make_release.py` gebaut, ohne Fehler. Aufgespielt als Update (Bereich der
Einstellungen ausgespart): T3 V1.6 (`t3-v1.6`), Heltec-V4-Testgerät (`heltec-v4`), ESP32 mit CC1101 (`eigenbau-esp32`).
Einstellungen, Zähler, WLAN und Pinbelegung blieben erhalten.

**CC1101-Diagnose vor dem Update** (Testfirmware mit Fehlerort je CRC-Block, 10 min, Frequenzausgleich aktiv, morgens mit
vielen Sendern): 329 C1-Telegramme, davon 78 mit Fehlern. Die Fehler hängen am Pegel, nicht an einer Stelle im Frame:

| Pegel am CC1101 | Telegramme | mit Fehlern |
|---|---|---|
| unter −92 dBm | 45 | 96 % |
| −92 bis −88 dBm | 39 | 36 % |
| −88 bis −84 dBm | 51 | 8 % |
| −84 bis −78 dBm | 44 | 25 % |
| über −78 dBm | 150 | 4 % |

Ein Fehler beim Auslesen des FIFO oder ein Taktschlupf würde ab einer Stelle alles zerstören, auch bei starkem Signal.
Das zeigen nur 4 der 194 Telegramme über −84 dBm, was zu Überlagerungen mit anderen Sendern passt. Die Abweichung der
Telegramme lag im Median bei +77 kHz (66 bis 85), über der Grenze von 58 kHz, die der Chip ohne Ausgleich schafft.

**CC1101 mit 1.0.0-beta.6:**
* Start mit GDO0 als Interrupt-Leitung: 4 von 4 Neustarts über USB in Ordnung, jeweils nach 8 s Empfang und WLAN.
* Frequenzausgleich: Die ersten Telegramme mit voller Korrektur kamen 18 s nach dem Start (morgens, viele Sender). Nach
  10 min lagen 254 von 257 gültigen Telegrammen in der Stufe ab +60 kHz, Überläufe, Timeouts und Funkfehler 0.
* Unit-Tests auf dem Board: `test_cc1101` 11 von 11 (davon neu `test_offset_tracker` und `test_offset_correction`),
  `test_catalog`, `test_hwcfg`, `test_improv`, `test_netutil`, `test_wmbus` bestanden.

* Eigene Zähler: 3 gültige Telegramme in 7 min nach dem letzten Aufspielen (der V4 empfing in derselben Zeit mehr). Damit
  ist der Empfang eigener Zähler mit dem CC1101 nachgewiesen.
* Einmal fand ich das Board kurz nach dem Aufspielen mit unter einer Minute Laufzeit vor, Grund `power_on` (Reset-Leitung
  oder Spannung, kein Absturz). Das Öffnen des Ports über `tools/wmbusscope.py` startet es nicht neu (zweimal geprüft,
  gleiche Boot-ID). In den folgenden 7 min und in der Nacht (6 h) kein weiterer Neustart. Ursache offen.

**T3 und V4 mit 1.0.0-beta.6:** Empfang läuft, Überläufe, Timeouts, Funkfehler und Queue-Verluste 0. Beim T3 lagen nach
12 min 1009 von 1064 gültigen Telegrammen in der Stufe 0 bis +10 kHz.

**Nicht geprüft:** Lasttest mit Weboberfläche und MQTT auf dem CC1101, Dauerbetrieb über Tage, `custom_esp32s3` mit
CC1101, T1 mit dem CC1101.

## 2026-12-09 – T-Beam-Profil und Akkuwerte (in 1.0.0, D57)

Firmwarestand nach 1.0.0-beta.6 (Versionsnummer noch unverändert). Testgeräte: Heltec V4 (zweites Board, COM9) und
LILYGO T3 V1.6 (COM7), beide per USB als Update geflasht (Einstellungen blieben erhalten). Einen T-Beam gibt es hier nicht.

| Test | Ergebnis |
|---|---|
| Build `tbeam_sx1276`, `tbeam_sx1262`, `heltec_v4_sx1262`, `t3_v1_6_sx1276`, `t3_s3_sx1276`, `custom_esp32` | bestanden, ohne neue Warnungen (T-Beam: Flash 82,3 %) |
| T-Beam auf Hardware (AXP192/AXP2101 erkennen, Funkversorgung, Akkuwerte, OLED auf geteiltem I²C) | **nicht getestet**, keine Hardware |
| `/power`, `power` in `/status`, Diagnose `hardware.battery` auf beiden Boards | bestanden: Quelle `adc`, `valid`, 3 Abfragen im Abstand von 4 s |
| Heltec V4: Spannung am Akkuanschluss (GPIO1, ADC_CTRL 37) | 4,36 V, über 3 Abfragen gleich; Wert plausibel für die Ladeschaltung, ein Akku war nicht bewusst angeschlossen. Genauigkeit gegen ein Messgerät **nicht geprüft** |
| T3 V1.6: Spannung am Akkuanschluss (GPIO35) | 4,14–4,17 V, ebenfalls ohne bewusst angeschlossenen Akku. Genauigkeit **nicht geprüft** |
| Displayeinstellungen: Seite „Akku“ nach dem Update eingeschaltet (Migration Version 2 → 3) | bestanden auf beiden Boards |
| Displayseite „Akku“ in der Rotation (V4, per `display_action next` bis `page.name = power`) | bestanden, 11 Seiten; Inhalt am Display selbst nicht angesehen |
| Weboberfläche: Systemseite mit Abschnitt „Stromversorgung“, Dashboard mit Zeile „Akkuanschluss“ | bestanden (Screenshot Test-V4) |
| MQTT-Diagnosewerte Akku | nicht geprüft (MQTT auf den Testboards aus) |
| Unit-Tests auf dem T3: `test_hwcfg`, `test_netutil` | bestanden, danach normale Firmware wieder aufgespielt |

Offen: Rückmeldung von einem T-Beam (Issue 6), Vergleich der ADC-Spannung mit einem Multimeter bei angeschlossenem Akku.

## 2026-12-09 – Firmware-Update über die Weboberfläche (in 1.0.0, D58)

Firmwarestand nach 1.0.0-beta.6 mit eingebetteter Weboberfläche. Für die Tests wurden Abbilder mit den Versionen
`1.0.0-beta.7-test` und `1.0.0-beta.7-crash` gebaut (nur die Versionsnummer geändert, beim zweiten zusätzlich
`MS_OTA_TEST_CRASH`: Absturz 15 s nach dem Start). Testgeräte: Heltec V4 (zweites Board, ESP32-S3) und das Eigenbau-
Gerät mit CC1101 (ESP32, `custom_esp32`). Der T3 hat kein WLAN und wurde nur über USB geflasht.

| Test | Ergebnis |
|---|---|
| Weboberfläche aus der Firmware: `/` gzip mit ETag, erneuter Abruf mit `If-None-Match` | bestanden, 200 bzw. 304 |
| Zufallsdaten (300 KB) hochladen | abgelehnt („Keine Firmware-Datei“), Empfangspause 90 ms, Empfang läuft weiter |
| Firmware des T3-S3 (gleicher Chip, anderes Board) auf den V4 | abgelehnt, sobald die Kennung gelesen war: Empfangspause 1,1 s (vorher, mit Prüfung erst am Ende: 5,9 s) |
| Firmware des T3 V1.6 (ESP32) auf den V4 (ESP32-S3) | abgelehnt am Dateikopf („anderer ESP32-Typ“) |
| Gültige Firmware V4 per `tools/wmbusscope.py update` | bestanden: 1,62 MB in 9,0 s übertragen, nach 18 s läuft die neue Version aus `app1`, nach 60 s „bestätigt“ |
| Absturz-Abbild per Update | Version lief 13 s aus `app0`, stürzte ab, danach startete der Bootloader wieder die vorherige Version aus `app1`; Systemseite „zurückgenommen“ |
| USB-Flash (`pio run -t upload`) nach Netzwerk-Updates | bestanden: Gerät startet aus `app0` mit der neuen Firmware |
| Eigenbau CC1101 (ESP32) per Update | bestanden: 1,77 MB in 20,4 s, neue Version nach 30 s, Funkchip-Einstellungen erhalten, Empfang C1T1 läuft, nach 60 s bestätigt |
| Weboberfläche (Chromium, Playwright): falsche Datei wählen | „passt nicht“, Knopf gesperrt |
| Weboberfläche: richtige Datei installieren | Fortschritt, „Geschrieben und geprüft“, nach 18 s „fertig“, Seite lädt die neue Oberfläche |
| Übertragung nach 3 s abbrechen (curl, 100 KB/s) | Gerät verwirft das Abbild („Verbindung zum Browser abgebrochen“), Empfang nach 4,0 s wieder an |
| Update in der Prüfminute nach einem Update | abgelehnt („wird noch geprüft“); die Oberfläche sperrt den Knopf in dieser Zeit |
| T3 V1.6 über USB, Start mit eingebetteter Oberfläche | bestanden (`ota_status` über USB: 5 Dateien, Update verfügbar); Weboberfläche ohne WLAN nicht geprüft |

**Speicher:** Die Firmware wird durch die eingebettete Oberfläche um etwa 97 KB größer (Eigenbau 108 KB). Am engsten
ist `custom_esp32` mit 92,8 % des App-Bereichs (1,76 von 1,81 MB).

**Nicht geprüft:** Update über ein langsames WLAN, das Zeitlimit für hängende Übertragungen (20 s ohne Daten), Update mit eingeschalteter Token-Prüfung (in dieser Firmware abgeschaltet), T-Beam.

## 2026-12-09 – Online-Update (in 1.0.0, D59)

Testgeräte: Heltec V4 (zweites Board, ESP32-S3 mit PSRAM, rund 160 KB interner RAM frei) und das Eigenbau-Gerät mit
CC1101 (ESP32 ohne PSRAM, rund 49 KB frei). Für die Tests zeigte `MS_UPDATE_URL` per Build-Flag auf einen lokalen
HTTP-Server (mit `Access-Control-Allow-Origin: *` wie GitHub Pages), der eine `update.json` im Format von
`tools/make_installer.py` und Testabbilder `1.0.0-beta.7-test` bereitstellte. Die echte Adresse (GitHub Pages, HTTPS)
wurde nur für die Suche geprüft: Dort gibt es `update.json` erst mit dem nächsten Release.

| Test | Ergebnis |
|---|---|
| V4: Suche gegen GitHub Pages (HTTPS, Zertifikat von Let's Encrypt) | Verbindung und Zertifikat ok, Antwort 404, Meldung „Datei nicht gefunden“ |
| V4: Suche gegen den Testserver | „neue Version 1.0.0-beta.7-test“, Größe und Link stimmen |
| V4: Installieren mit falscher SHA-256 in `update.json` | abgelehnt nach dem Download, Empfang nach 8,8 s wieder an |
| V4: Installieren über die Weboberfläche (Chromium, Playwright) | 1,6 MB in etwa 8 s, nach 15–19 s läuft die neue Version, Seite lädt neu |
| V4: Home Assistant (eigener MQTT-Testbroker statt HA) | Discovery `update/…/firmware/config` mit `device_class: firmware`; Zustand zeigt die neue Version; `install` auf `…/update/install` startet das Update, Fortschritt in 10-%-Schritten, nach dem Neustart installiert = neueste |
| V4: automatische Installation zur eingestellten Stunde | startet direkt nach der Suche, neue Version läuft |
| V4: erste Fassung (eigener Task auf Kern 0) | **einmal Watchdog-Neustart** während eines automatischen Updates im schnellen LAN; danach umgebaut |
| V4: umgebaute Fassung, 5 Durchläufe Online-Update und Rückweg per Datei-Update | alle bestanden, kein Watchdog-Reset (serielle Ausgabe mitgeschnitten) |
| CC1101: Suche des Geräts selbst (HTTPS) | erste Fassung: Handshake scheitert, freier RAM fiel auf 304 Bytes; jetzt versucht das Gerät es unter 64 KB nicht und meldet `device_fetch: false` |
| CC1101: Online-Update über den Browser | Hinweis auf zu wenig Speicher, „Über diesen Browser suchen“ findet die Version, Installation 1,8 MB, nach 28 s läuft die neue Version |
| `tools/make_installer.py` mit den Dateien von 1.0.0-beta.6 | `update.json` mit 13 Boards, Größe und SHA-256 je Firmware |

**Speicher:** etwa 16 KB mehr Firmware als mit dem Datei-Update allein. `custom_esp32` liegt jetzt bei 94,1 % des
App-Bereichs.

**Nicht geprüft:** vollständiger Download über HTTPS von GitHub Pages (erst mit einem Release möglich), echtes Home
Assistant, Umstellung der Uhr über die Stunde der automatischen Installation, T-Beam und Boards ohne Test-Hardware.


## 2026-12-09 – Mesh: Zugangspunkte anzeigen und Wechsel zum stärkeren (in 1.0.0, D60)

Aufbau wie beim Test zu Issue 5: zwei ESP32 als Test-Zugangspunkte mit demselben Namen, einer auf Kanal 1 mit
2 dBm Sendeleistung (LILYGO T3), einer auf Kanal 11 mit 19,5 dBm (Eigenbau-Board), der erst per USB-Befehl
eingeschaltet wird. Testgerät: zweiter Heltec V4, Bedienung über USB. Einstellungen des V4 vorher gesichert und danach
zurückgeschrieben.

| Test | Ergebnis |
|---|---|
| Verbinden, nur schwacher Zugangspunkt an | Kanal 1, −58 dBm, nach 4 s verbunden, Änderung bestätigt |
| Suche von Hand bei ausgeschaltetem Wechsel | abgelehnt mit `conflict` „roaming is switched off“ |
| Wechsel eingeschaltet, Suche mit nur einem Zugangspunkt | nach 7 s „kein deutlich besserer Zugangspunkt“, Verbindung bleibt |
| Starker Zugangspunkt an, WLAN-Suche | beide Einträge mit BSSID, Kanal 11 −25 dBm, Kanal 1 −57 dBm als verbunden markiert |
| Suche von Hand mit starkem Zugangspunkt | nach 9 s gewechselt: Kanal 11, −26 dBm (vorher −58 dBm), Zähler 1 Wechsel, 0 Fehlschläge |
| Erneute Suche am starken Zugangspunkt | „kein deutlich besserer Zugangspunkt“, bleibt auf Kanal 11 |
| 60 s später | weiter verbunden auf Kanal 11 |
| Ausschalten | gespeichert, Status `enabled: false` |

**Nicht geprüft:** der automatische Auslöser (5 Minuten unter −75 dBm; der schwache Test-Zugangspunkt kam am Testplatz
nicht unter −58 dBm), ein fehlgeschlagener Wechsel mit Sperre des Zugangspunkts, das Tageslimit, ein echtes
Mesh-System mit eigenem Client Steering, die Anzeige in der Weboberfläche im Browser (nur Syntaxprüfung des
JavaScripts und die Daten der API).

## 2026-12-09 – Diehl IZAR (PRIOS) für eigene Zähler (in 1.0.0, D61)

Katalogtest `test_catalog` auf dem LILYGO T3 (`pio test -e t3_v1_6_sx1276 -f test_catalog`): 12 Tests, 0 Fehler.

* `izarv2`: 6 von 6 öffentlichen Testtelegrammen von wmbusmeters liefern denselben Zählerstand, Adresse bei allen 6
  erkannt (vorher 1). Alle übrigen 138 Familien unverändert gegenüber dem Lauf vom 2026-12-05.
* Neuer Einzeltest `test_diehl_izar`: Sappel-Telegramm ohne Freigabe als eigener Zähler ergibt
  `scrambled`/keine Werte; nach dem Entschlüsseln Zählerstand 3,488 m³, Stichtagswert 3,486 m³ am 30.09.2019,
  Batterie 14,5 Jahre, Sendeintervall 8 s, Alarme „METER_BLOCKED UNDERFLOW“. Diehl-Telegramm (DME): Zählernummer aus
  dem vertauschten Adressfeld wie bei wmbusmeters, Zählerstand 16,76 m³.

**Nicht geprüft:** ein echter IZAR-Zähler über Funk, die Anzeige im Browser.

## 2026-12-09 – 1.0.0-beta.7 auf drei Boards

Release-Dateien aller 15 Boards mit `tools/make_release.py` gebaut, Installationsseite mit `tools/make_installer.py`
probeweise lokal erzeugt (`update.json` mit 15 Boards).

| Gerät | Weg | Ergebnis |
|---|---|---|
| Heltec V4 (Testgerät) | Datei-Update über das Netz (`wmbusscope.py update --file`) | 1,65 MB in 10 s übertragen, nach 19 s läuft beta.7, Empfang aktiv |
| Eigenbau ESP32 mit CC1101 | Datei-Update über das Netz | 1,80 MB in 17 s, nach 27 s läuft beta.7 |
| LILYGO T3 V1.6 | USB wie in `FLASHEN.txt` (otadata löschen, Firmware an 0x10000) | läuft beta.7, Empfang aktiv |

Das Primärgerät (Heltec V4 mit MQTT) ist nicht aktualisiert. Das Online-Update gegen GitHub Pages lässt sich erst
nach der Veröffentlichung prüfen.

## 2026-12-10 – Kosten, Menü und Ansicht auf Handy, Tablet und Computer (in 1.0.0, D62)

Gebaut für Heltec V4 und LILYGO T3 V1.6 (beide ohne Fehler), per Datei-Update über das Netz auf dem Test-Heltec-V4.

* **Durchsicht aller Seiten** mit Edge (Playwright) bei 390 × 844 (Handy), 820 × 1180 (Tablet) und 1366 × 900
  (Computer), vor und nach dem Umbau, jeweils mit Prüfung auf seitlichen Überlauf. Vorher: Tablet mit festem Menü und
  Kacheln 3 + 1, Tabellen auf dem Handy seitlich abgeschnitten, Systemseite auf dem Handy 5 392 px hoch, Werte mit
  Einheit umgebrochen, auf dem Tablet Überlauf unter „Eigene Zähler“. Nachher: kein Überlauf, Systemseite 1 327 px,
  Diagnose 1 395 px, Geräteliste mit 10 Geräten als Karten.
* **Kosten-API:** Tarif mit zwei Preiszeiträumen gespeichert und wieder gelesen; ungültiges Datum (`2026-13-01`)
  abgelehnt (`invalid_argument`), Tarif für eine fremde Nummer abgelehnt (`not_found`). Ein Fehler beim Ausgeben der
  Zähler-ID (Zeichensalat, Seite meldete „Antwort unvollständig“) wurde dabei gefunden und behoben.
* **Rechnung über den Zählerstand** auf dem Gerät nachgerechnet: 0,978 m³ × 5,40 €/m³ + Grundgebühr 9 € × 12 / 365 ×
  344 Tage = 107,07 €, Prognose 113,60 €, Abschläge 360 €, Erstattung 246,40 €, wie angezeigt.
* **Rechnung über den Verlauf** mit erzeugten Tages- und Monatswerten in Node nachgerechnet (heute, Ø je Tag bei
  Preiswechsel, laufender Monat mit anteiliger Grundgebühr, Vormonat, Vorjahresmonat, Abrechnungsjahr aus
  Monatswerten, Prognose mit altem Preis für die Vergangenheit und neuem für den Rest, Abschläge, Abrechnungsbeginn
  1. Juli und 15. Dezember). Dabei korrigiert: Die Prognose rechnete anfangs das ganze Jahr zum heutigen Preis.
* **Tarif-Editor im Browser** (Handygröße) automatisiert: Preise mit Komma eingegeben, Preisänderung ergänzt,
  Abschlag und Beginn 1. Juli gewählt, gespeichert, per API geprüft und wieder entfernt; keine Skriptfehler. Dabei
  behoben: Beim Hinzufügen einer Preiszeile gingen getippte Werte mit Komma verloren.

**Nicht geprüft:** Kosten aus echten Tages- und Monatswerten (das Testgerät hat noch keinen Verlauf), Entfernen eines
Zählers mit Tarif (Zähler des Nutzers nicht angetastet), Boards ohne PSRAM im Browser, helles Design.
Der Test-V4 hat beim ersten Zähler weiter den Beispieltarif „Test“.

## 2026-12-10 – Kosten im Gerät, per MQTT und in den E-Mail-Berichten (in 1.0.0, D64)

Gebaut für Heltec V4 und LILYGO T3 V1.6 (beide ohne Fehler; T3: RAM 31,6 %, Flash 89,3 % der App-Partition), auf dem
Test-Heltec-V4 per USB aufgespielt.

* **Gerätetest `test_costs`** auf dem Test-V4 (`pio test -e heltec_v4_sx1262 -f test_costs`): 6 Tests, 0 Fehler.
  Die Rechnung (`src/costs/cost_calc.cpp`) bekommt erzeugte Tageswerte: 60 Tage mit zwei Tagen ohne Empfang,
  Preiswechsel am 1. November, Faktor 1,2, Abschlag, Abrechnungsbeginn 15. Oktober. Die Erwartungswerte stammen aus
  der bisherigen Browser-Rechnung (`web/app.js` von Commit 15deeaf) mit denselben Zeilen, also aus einer unabhängigen
  Umsetzung: heute, Monat, Vormonat, Ø je Tag (32 Tage), Abrechnungsjahr, Prognose, Abschläge und Saldo stimmen auf
  1e-5 überein. Dazu von Hand gerechnet: Rechnung über den Zählerstand, Zählerwechsel (Stand unter Anfangsstand),
  nur ein Teil des Jahres aufgezeichnet, Abrechnungsjahr über den Jahreswechsel und im Schaltjahr, Kosten eines
  Zeitraums mit Preiswechsel (E-Mail). Dabei behoben: Ein wiederverwendetes Ergebnis wurde nicht ganz zurückgesetzt.
* **API `/costs`** liefert je Zähler `summary`; Rechnung über den Zählerstand nachgerechnet (0,982 m³ × 5,05 €/m³ +
  6,50 € × 12 / 365 × 344 Tage = 78,47 €), Seite „Kosten“ zeigt dieselben Werte in allen drei Größen.
* **MQTT** gegen einen Mitschnitt-Broker auf dem PC (Test-V4 vorübergehend umgestellt, danach wieder aus): je Zähler
  mit Tarif 8 Entitäten (Preis `EUR/m³` mit `measurement`, sieben Geldbeträge `monetary` ohne `state_class`) und
  der Zustand `…/meter/<id>/costs` (retained) mit denselben Zahlen wie die API. Tarif entfernt: alle 8 Entitäten und
  der Zustand werden leer überschrieben; Tarif wieder angelegt: 8 Entitäten und Zustand erneut gesendet.
* **E-Mail** gegen einen Mitschnitt-SMTP-Server auf dem PC: Monatsbericht als Vorschau mit „Kosten seit 01.01.2026“,
  „Prognose Abrechnungsjahr“ und „Voraussichtlich Erstattung“, Werte wie API und Seite. Schalter „Kosten“ unter
  „Inhalt der Berichte“ vorhanden (Textumbruch mit Verweis dabei korrigiert).
* **Lasttest der API** (je Runde 4 parallele Abrufe von `/meters`, `/costs`, `/storage`, `/status`, bei 429 kurz
  warten): Vorher war in jeder 25. bis 35. Runde die Antwort von `/costs` kaputt (`"currency":""` statt `"EUR"`, danach
  Restbytes). Ursache: ArduinoJson speichert Texte aus `const char[N]` nur als Zeiger, die Kostenübersicht lag beim
  Senden schon nicht mehr im Speicher. Nach dem Umbau auf ausdrückliches Kopieren an allen solchen Stellen: 80 Runden
  (320 Antworten) und weitere 50 Runden über 12 Endpunkte ohne Fehler.

**Nicht geprüft:** Kosten aus echten aufgezeichneten Tageswerten auf dem Gerät (Testgerät ohne Verlauf; die Rechnung
selbst ist durch den Gerätetest abgedeckt), Kosten-Entitäten in einem echten Home Assistant, E-Mail über einen echten
Mailserver mit Kosten, Heap des T3 mit eingerichtetem Tarif.

## 2026-12-10 – 1.0.0 auf drei Boards

Release-Build aller 15 Boards ohne Fehler (`tools/make_release.py`, `dist/1.0.0`). Die Release-Dateien laufen auf:

* **Heltec V4 (Testgerät):** per Datei-Update über das Netz von 1.0.0-Entwicklungsstand, bestätigt, Empfang C1T1.
* **Eigenbau ESP32 + CC1101:** per Datei-Update über das Netz von 1.0.0-beta.7 auf 1.0.0, bestätigt, Empfang C1T1,
  Heap 83 kB frei (Minimum 72 kB).
* **LILYGO T3 V1.6:** per USB (`otadata` gelöscht, `…-firmware.bin` an 0x10000), Empfang C1T1 nach wenigen Sekunden,
  Heap 94 kB frei (Minimum 84 kB). Ohne WLAN und ohne eingetragene Zähler.

Nach der Veröffentlichung: `update.json` der Installationsseite nennt 1.0.0 mit `prerelease: false` und 15 Boards.
Der Test-V4 findet 1.0.0 online („aktuell“), Größe und SHA-256 stimmen mit `SHA256SUMS.txt` überein. Das Eigenbau-Gerät
(klassischer ESP32, 48 kB frei, 64 kB nötig) lädt wie vorgesehen nicht selbst, sondern über den Browser.

Das Haupt-Gerät des Nutzers ist nicht aktualisiert. Ein Online-Update von einer Beta auf 1.0.0 gibt es nicht: Betas
bis 1.0.0-beta.6 haben noch kein Online-Update und aktualisieren einmal per USB.

## 2026-12-10 – Sicherung und Wiederherstellung der Konfiguration (D65)

Testgeräte: Heltec V4 (Testgerät, Flash-Aufzeichnung) und LILYGO T3 V1.6 (ohne SD-Karte, ohne WLAN). Das Haupt-Gerät
wurde nicht verwendet. Prüfung über die API, das CLI und ein eigenes Python-Skript; ausgegeben wurde nur die Struktur
der Dateien, keine Werte von Passwörtern oder Schlüsseln.

* **Export ohne Passphrase (V4):** 15 Zeilen, 3,3 KB, im RAM, Download mit Dateinamen. Keine Passwörter und keine
  AES-Schlüssel in der Datei (geprüft mit einem synthetischen Schlüssel), Hinweis darauf in der Antwort.
* **Export mit Passphrase (V4):** Container `WMBSENC1`, mit Python (`hashlib`, `cryptography`) unabhängig
  entschlüsselt, Prüfsumme stimmt, gleiche Zeilen wie die einfache Datei plus Geheimnisse. Schlüsselableitung
  (PBKDF2, 20 000 Iterationen): 4,1 s auf dem ESP32-S3, 4,8 s auf dem klassischen ESP32 (T3).
* **Prüfen:** ohne Passphrase `passphrase_required`, falsche Passphrase `wrong_passphrase` (vorher fälschlich „Zeile 1
  ist kein gültiger Eintrag“; jetzt wird zuerst nur die Prüfsumme geprüft), ein verändertes Byte `wrong_passphrase`
  („Passphrase falsch oder Datei beschädigt“), abgeschnittene Datei `bad_file` („Ende fehlt“). Zusammenfassung ohne
  geheime Werte.
* **Wiederherstellen auf demselben Gerät:** alle Bereiche; Zähler und Netzwerk „unverändert“, Empfang ohne Lücke
  weiter (`gaps: 0`).
* **AES-Schlüssel:** synthetischer Zähler 99999901 mit Zufallsschlüssel angelegt, verschlüsselt gesichert (Schlüssel
  in der Datei stimmt), Zähler gelöscht, nur „Zähler“ wiederhergestellt: Zähler mit Name und Schlüssel wieder da
  (`added 1, keys 1`). Danach wieder gelöscht.
* **Wechsel auf ein anderes Board:** Sicherung des V4 mit Kopf, Hardwarezeile, Gerätename und AP-Name eines T3
  (`t3_v1_6_sx1276`, `wmbusscope-b4d0`) auf dem V4 wiederhergestellt: Hardware „übersprungen“ (anderes Board), Tarife,
  Display, Funk, Aufzeichnung, MQTT, E-Mail übernommen, Gerätename und AP-Name des alten Geräts nicht übernommen
  (jetzt mit Hinweis), Heim-WLAN gleich und daher unverändert.
* **T3 ohne Speichermedium:** Export brach zuerst mit `low_memory` ab, weil 32 KB am Stück reserviert wurden (ohne
  PSRAM kein so großer freier Block). Jetzt wächst der Puffer in Schritten ab 4 KB: einfache und verschlüsselte
  Sicherung (2,7 KB) über USB erstellt.
* **CLI:** `backup status`, `export`, `inspect`, `decrypt` gegen den V4; Passphrase nur aus Umgebungsvariable oder
  verdeckter Abfrage.

**Nicht geprüft:** echter Umzug von einem T3 auf einen V4 (der T3 ist nicht im WLAN, eine Datei lässt sich nur über
das Netz hochladen), Wiederherstellen des Netzwerks auf einem Gerät ohne Heim-WLAN, Verbrauchshistorie (das Testgerät
hat noch keine Tageswerte, der T3 keine SD-Karte), Bedienung der Weboberfläche im Browser, Sicherung auf SD-Karte.


## 2026-12-10 – Eigenbau-ESP32 ohne TLS (D66) und paralleler Build aller Boards

* **Build:** `tools/build_all.py` nach einer Änderung an `platformio.ini` (alle Build-Ordner werden geleert), 15
  Boards, 4 gleichzeitig: alle 15 ok in 1678 s. Nacheinander dauerte derselbe vollständige Neubau 1748 s; der Rechner
  ist dabei durch Festplatte und Virenscanner begrenzt, nicht durch die Prozessorkerne. Der eigentliche Gewinn: Die
  Versionsnummer steht in `include/fw_version.h` und das Release-Skript ändert `platformio.ini` nicht mehr, daher
  baut ein Versionssprung nicht mehr alle Boards von Grund auf neu. Erster Versuch mit gleichzeitigem Aufräumen der
  Build-Ordner scheiterte (`WinError 2`, die Builds löschten sich gegenseitig Dateien); jetzt baut das erste Board
  allein, die übrigen mit `--disable-auto-clean`.
* **Programmbereich:** `custom_esp32` 91,4 % von 1,81 MB (vorher 981 Byte zu groß), `custom_esp32s3` 95,3 %,
  T-Beam 94,6 %, T3 V1.6 92,4 %, Heltec V4 55,6 %.
* **`flash_args.json`:** wird nach jedem Build geschrieben (`tools/pio_flash_info.py`); Chip, Flash-Modus,
  -Frequenz, -Größe und Adressen (Bootloader 0x1000 bzw. 0x0 beim S3, Partitionen 0x8000, otadata 0xe000, App
  0x10000) stimmen für `custom_esp32` und `heltec_v4_sx1262` mit den bisherigen Werten überein.

**Nicht geprüft:** Eigenbau-ESP32 ohne TLS auf Hardware (E-Mail ohne Verschlüsselung, Online-Update über den
Browser); es gibt kein solches Gerät im Test.

## 2026-12-10 – Messstelle, Zählerwechsel und Verbrauchskorrektur (D67)

Testgerät: Heltec V4 (Testgerät, MQTT aus). Das Haupt-Gerät wurde nicht verwendet. Für Wechsel, Korrektur und
Ablesungen dienten nur synthetische Zählernummern (99999901, 99999902, 99999903), danach wieder gelöscht.

* **Rechnung (Gerätetest `test/test_point`, ESP32-S3):** 4/4 bestanden. Einlesen mit Komma oder Punkt, höchstens 6
  Nachkommastellen und 12 Vorkommastellen, Ausgabe, Addition des Versatzes. Beispiel des Nutzers exakt: neuer Zähler
  2,350 m³ + Versatz 128,450 m³ = 130,800 m³; zwei Wechsel nacheinander; negativer Versatz; feinere Auflösung als
  10⁻⁶ bleibt erhalten.
* **API (27 Prüfungen, alle ok):**
  * Wechsel 99999901 → 99999902 mit Endstand 128,450 und Anfangsstand 0,000: Der Eintrag trägt die neue Nummer, die
    Messstelle behält die alte Kennung, Versatz 128,45, Abruf auch über die Kennung der Messstelle.
  * Abgelehnt werden: Wechsel auf einen anderen eigenen Zähler (409), ein Datum in der Zukunft (400) und
    7 Nachkommastellen (400).
  * Letzten Wechsel bearbeiten: Tippfehler 128,540 und zurück (mit Komma).
  * Korrektur desselben Zählers 2,350 → 0,000: Versatz 130,8.
  * Referenzablesungen für alten und neuen Zähler, die des alten mit Stand der Messstelle 128,45. Ablesung für einen
    fremden Zähler wird abgelehnt.
  * Korrektur rückgängig, dann Wechsel rückgängig: Der Eintrag hat wieder die alte Nummer, Versatz 0. Ohne Wechsel
    liefert „Rückgängig“ 404.
* **Echter Zählerstand:** Korrektur um 0,001 am eigenen Zähler des Testgeräts. Stand der Messstelle = Anzeige am
  Zähler + 0,001, Zählernummer und Schlüssel unverändert. Danach rückgängig gemacht, alles wie vorher.
* **Sicherung:** Der Zähler mit Wechsel und Ablesung steht mit Feld `point` (Kennung, Versatz, Wechsel, Ablesung) in
  der Datei. Zähler gelöscht und nur „Zähler“ wiederhergestellt: `added 1, points 1`, Messstelle vollständig zurück.
* **Browser (Test-V4):** Zähler → „Wechsel“ öffnet die Messstelle, Formular mit Vorschau „Neuer Versatz: 128,450“,
  Bestätigung, Wechsel in der Tabelle; Ablesung 2,350 am neuen Zähler zeigt Stand der Messstelle 130,8; „Rückgängig“
  mit Bestätigung stellt die alte Nummer und Versatz 0 wieder her. Keine Fehler in der Konsole. Ohne Live-Wert zeigt
  die Seite Endnullen nicht an (128,45 statt 128,450), mit Live-Wert gelten dessen Nachkommastellen.
* **Speicher:** statischer RAM +2,9 KB auf dem V4 (größere Zählereinträge in vier Kopien und ein Arbeitspuffer). Die
  Puffer für API und Sicherung werden nur bei Bedarf belegt; ein erster Stand mit festen Puffern lag bei +6,5 KB.

**Nicht geprüft:**
* Verschieben schon aufgezeichneter Tageswerte (`shiftDays`): Das Testgerät hat keine Tageswerte.
* Weiterlaufender Zählerstand in Home Assistant über einen echten Wechsel.
* Eigenbau- und T-Beam-Firmware auf Hardware.

## 2026-12-10 – Modbus TCP (D68), Test-Heltec-V4

* **Build:** alle 15 Umgebungen ok. Flash: T3 V1.6 95,0 % (vorher 93,6 %), T-Beam 97,5 %, Eigenbau ESP32 94,3 %,
  Eigenbau ESP32-S3 98,1 %, Heltec V4 57,2 %. Statischer RAM auf dem V4 +0,3 KB; Task und Puffer entstehen erst beim
  Einschalten.
* **Gerätetest `test/test_modbus` (ESP32-S3):** 10/10 bestanden. MBAP-Länge und ungültige Kopfzeilen, Float32 in
  beiden Wortfolgen (130,8 → 0x4302 0xCCCD), Funktion 03 gleich 04, freier Block (NaN, −32768, 0xFFFFFFFF, Status 0),
  Bit „veraltet“, Ausnahmen 01/02/03, Systemblock mit Testwert 1234,5, Device Identification, Ganzzahl mit Exponent,
  Einheiten (MJ → kWh, W → kW, m³/min → m³/h).
* **Netz (eigener Python-Client, kein Fremdwerkzeug):**
  * Block 1 und 2 der beiden eigenen Zähler automatisch belegt. Zählerstand, Ganzzahl mit Exponent −3, Einheit m³,
    Zählernummer, Status 0x0003 (Stand aus dem Speicher, noch kein Telegramm seit dem Neustart), Alter aus der
    gespeicherten Empfangszeit. Ohne Aufzeichnung ist der Tagesverbrauch NaN, Systemstatus Bit 2 aus.
  * Systemblock: Version 1, 2 belegte Blöcke, Unix-Zeit, Firmware 1.0.0, Funk „Empfang“, Testwert 1234,5.
  * Funktion 06, 16 und 01: Ausnahme 01. Adresse 1600: 02. Menge 126: 03. Menge 125: ok. Unit-ID 255 und Funktion 03:
    ok. Anfrage in zwei TCP-Segmenten und zwei Anfragen in einem Segment: beide beantwortet. HTTP-Text auf Port 502:
    Verbindung getrennt. Device Identification: `wMBusScope`, `heltec_v4_sx1262`, `1.0.0`.
  * Höchstens 2 Verbindungen: die dritte wird getrennt. Erlaubte Clients `10.0.0.1`: Verbindung getrennt,
    `192.168.1.0/24`: ok. Ungültige Liste und Port 80 werden mit 400 abgelehnt.
  * Nach einem Neustart läuft der Server mit der gespeicherten Einstellung wieder an.
* **Last (10 min):** eine Verbindung, 20 Anfragen/s abwechselnd 125 Register (Block 1–2) und 18 Register (System),
  10.055 Anfragen, 0 Fehler, Antwortzeit Median 7,5 ms, P95 19,3 ms, max. 108 ms (WLAN). Funk im selben Zeitraum: 129
  vollständige Frames, 3 eigene, FIFO-Überläufe 0, Queue-Verluste 0, Queue-Tiefe max. 1, IRQ-Latenz max. 29 µs, RX
  wieder scharf nach max. 277 µs. Stack des Modbus-Tasks danach 1,3 KB frei von 4 KB; auf 6 KB erhöht (3,4 KB frei),
  weil das Lesen der Tageswerte aus Dateien im Test nicht lief.
* Danach Modbus auf dem Testgerät wieder ausgeschaltet. (Nachtrag 11.12.: Am 11.12. war es dort eingeschaltet,
  vermutlich durch einen späteren Test; nicht verändert.)

**Nicht geprüft:**
* Tagesverbrauch und Vortag aus echten Tageswerten (auf dem Testgerät ist die Aufzeichnung aus).
* Leistung, Temperaturen, Durchfluss: Die eigenen Zähler sind Wasserzähler ohne diese Werte.
* Eine echte Leittechnik (z. B. Siemens Desigo PXC7) oder ein fremdes Modbus-Werkzeug.
* Die Modbus-Seite der Weboberfläche im Browser (Freigabe des Browsers stand aus); die Syntax ist geprüft, die API
  dahinter ja.
* Boards ohne PSRAM (T3) mit eingeschaltetem Modbus.

## 2026-12-11 – Absturz auf der Kostenseite und Suchlauf auf Anforderung (D69)

**Befund am Hauptgerät (Heltec V4, Stand `c2e9530`):** Nach etwa 16 h Laufzeit meldete die Weboberfläche auf „Kosten“
und „Geräte in Reichweite“ „nicht erreichbar“, danach war das Gerät im Netz weg. Über USB: `reset_reason panic`,
abgesicherter Modus nach drei Abstürzen in Folge (Funk lief, Netz und Web aus). Nach einem Neustart über USB ließ
sich der Absturz mit `GET /costs` zweimal hintereinander auslösen, ebenso auf dem Test-V4. Mitschnitt über USB:
`Stack canary watchpoint triggered (async_tcp)`. Backtrace, aufgelöst mit einem Build desselben Stands:
`ApiHandler::handleRequest` → `api::dispatch` → `costs::fill` → `costs::summarize` → `loadTariff` →
`Preferences::isKey` → NVS → Flash-Lesen.

| Funktion | Stackrahmen `c2e9530` | in 1.0.0 |
|---|---:|---:|
| `handleRequest` | 576 B | 304 B |
| `api::dispatch` | 1.152 B | 1.024 B |
| `costs::fill` (701-B-Puffer) | 928 B | 928 B |
| `costs::summarize` | 272 B | 272 B |
| `loadTariff` (701-B-Puffer) | 912 B | 912 B |

Der Webserver-Task hatte 6 KB Stack. Mit Sicherung (D65) und Messstelle (D67) wuchsen `handleRequest` und `dispatch`
um 400 B, damit reichte es nicht mehr. Die veröffentlichte 1.0.0 ist auf Hardware nicht nachgeprüft. Die drei Abstürze
lagen je innerhalb einer Minute nach dem Neustart: Der Browser lud die Kostenseite wieder. Die Seite „Geräte in
Reichweite“ war nicht beteiligt (145 Geräte in 19 Anfragen, 0,7 s).

**Fix:** Tarif-Puffer auf dem Heap; Stack des Webservers 10 KB auf ESP32-S3, 8 KB auf klassischem ESP32; Warnung
`low_stack` im Health-Status unter 768 B; Programmgröße für `/system` und `/diagnostics` nur einmal je Start
ermitteln (vorher zwei SHA-256-Prüfungen des ganzen Images je Aufruf, 583 ms auf dem T3, jetzt 44 ms).

| Prüfung | Test-V4 | T3 V1.6 |
|---|---|---|
| Alle API-Seiten einzeln, kleinster freier Stack des Webservers | 4.992 B von 10.240 | 3.404 B von 8.192 |
| `/costs` 50 × hintereinander, mit Tarif | ✅ 0 Fehler, kein Neustart | ✅ 0 Fehler, kein Neustart (synthetischer Zähler 99999901 mit Tarif, danach entfernt) |
| Health nach dem Test | ok, keine Warnung | ok, keine Warnung |

**Suchlauf (D69), Test-V4:**
* Ohne Suchlauf: Liste leer, kein Speicher belegt, fremde Telegramme nur gezählt (`foreign_frames` +100 in 60 s),
  `values_decoded` steigt nur mit eigenen Telegrammen.
* Suchlauf 2 min: nach 60 s 125 Geräte, stärkstes −24 dBm, Restzeit 60 s. Stopp: Liste bleibt (125, nach 20 s
  unverändert). Leeren: Speicher frei. Suchlauf 1 min läuft von selbst aus, Liste bleibt.
* Ungültige Dauer und Betriebsart: 400. Alter Schalter `enabled: true|false` ergibt `continuous|off`.
* Funk währenddessen: Queue-Verluste 0, FIFO-Überläufe 0.

**Weboberfläche (Edge headless über Playwright, Test-V4):**
* Laufender Suchlauf: Überschrift mit Countdown, der weiterzählt; 271 Geräte, die ersten 15 nach RSSI absteigend
  (−8 bis −38,5 dBm).
* Filter „nur Zähler“: 42 von 271, nur Wasser-, Kaltwasser-, Warmwasser-, Wärmezähler und Heizkostenverteiler.
  Zusätzlich „besser als −80 dBm“: 38, schwächster −78 dBm.
* „Suchlauf beenden“: Liste bleibt, Startknopf erscheint. Neuer Suchlauf 10 min: Liste leer mit „Noch keine Geräte
  empfangen – bitte warten“, nach 12 s 28 Geräte.
* Dashboard-Kachel „32 · Suche“. Kostenseite mit zwei Tarifen lädt, Gerät bleibt erreichbar. Keine Fehler in der
  Konsole. Screenshots danach gelöscht (fremde Kennungen).

**Suchlauf, T3 V1.6 (ohne PSRAM):**
* Freier Byte-Heap, Tiefststand seit dem Start: ohne Suchlauf 41–44 KB, im Suchlauf ohne Anfragen 25,7 KB (Liste
  160 Geräte, 17,9 KB).
* Liste seitenweise in schneller Folge geladen (10 Runden mit je 8 Anfragen plus Status, Diagnose, System, Health,
  Zähler): keine Fehlerantwort, aber kurze Einbrüche bis 2,7 KB (Heap-Aufzeichnung: jeweils bei `/devices`, unter
  100 ms). Das Abfragemuster ist dasselbe wie in 1.0.0, nur lag die Liste dort dauerhaft im Speicher.
* Ursache: eine Seite mit 8 Geräten ist 4,9 KB JSON; Dokument, Text, Sendepuffer des Webservers und TCP-Puffer belegen
  kurz rund 20 KB. Eine Pause von 0,2 s zwischen den Anfragen half nicht (3,4 KB). Seitengröße ohne PSRAM auf 4
  gesenkt (2,6 KB JSON), Neuladen im Suchlauf alle 20 s: gleicher Test zweimal nach Neustart, Tiefststand 15,4 und
  17,5 KB, keine Einbrüche unter 8 KB, keine Fehler.
* Weboberfläche auf dem T3 (Edge headless): Countdown, RSSI absteigend, Filter, Beenden, neuer Suchlauf, Kachel wie
  auf dem V4, keine Konsolenfehler; Heap danach mindestens 15,3 KB.

**Nicht geprüft:**
* Kostenseite mit Tageswerten von einer SD-Karte auf dem T3 (keine Karte eingelegt).
* Das Hauptgerät mit dem Fix (nicht geflasht).

## 2026-12-11 – 1.1.0 auf zwei Boards

Release-Build aller 15 Boards ohne Fehler (`tools/make_release.py`, `dist/1.1.0`). Die Release-Dateien laufen auf:

* **Heltec V4 (Testgerät):** per Datei-Update über das Netz (`wmbusscope.py update`, 19 s), nach dem Neustart 1.1.0,
  Empfang C1T1, Health ok, `/costs` 200, Suchlauf aus.
* **LILYGO T3 V1.6:** per USB (`otadata` gelöscht, `…-firmware.bin` an 0x10000), 1.1.0, Empfang C1T1, Health ok,
  `/costs` 200, Byte-Heap mindestens 44 KB (Suchlauf aus).

Das Hauptgerät des Nutzers läuft mit dem Entwicklungsstand `3984db4` (meldet 1.0.0) und ist nicht auf 1.1.0 gebracht.

## 2026-12-11 – FIFO-Überläufe nach Zeit und Anteil (D70)

Anlass: Das Hauptgerät (Heltec V4, Entwicklungsstand 3984db4) zeigte dauerhaft die Warnung „FIFO-Überläufe“.
Diagnose nach 5,1 h Laufzeit: 1 Überlauf bei 51.447 vollständigen Frames, 0 Queue-Verluste, 0 Timeouts,
0 Neuinitialisierungen, längstes Frame-Lesen 30 ms. Test-V4 (4,4 h, 38.251 Frames) und T3 (4,4 h, 30.552 Frames):
0 Überläufe.

| Prüfung | Ergebnis |
|---|---|
| Build `heltec_v4_sx1262`, `t3_v1_6_sx1276` | bestanden |
| Datei-Update übers Netz, Test-V4 und T3 | 19 s bzw. 24 s, beide laufen |
| `GET /health` ohne Überlauf | Status ok, kein `fifo_overruns`-Eintrag |
| `GET /diagnostics` | `fifo_overrun_ago_ms` vorhanden, `null` ohne Überlauf |
| Ausgelieferte Weboberfläche | neuer Warntext und Hilfeabschnitt enthalten |
| Warntext mit synthetischen Werten (Node) | 1 von 51.447 → „0,0019 %, zuletzt vor 3 h 2 min“; ohne Zeitpunkt und ohne Details sinnvolle Kurzform |

Nicht getestet: ein echter Überlauf auf der neuen Firmware. Er lässt sich nicht gezielt auslösen; die Umschaltung
Warnung/Hinweis nach einer Stunde ist nur im Code geprüft. Das Hauptgerät ist nicht aktualisiert.

## 2026-12-13 – Projektwebsite (D71), lokal

Gebaut mit den Dateien des Releases 1.1.0, vor der Veröffentlichung. An der Firmware wurde nichts geändert.

| Prüfung | Ergebnis |
|---|---|
| `tools/make_site.py` in einem frischen Klon mit den Paketen aus `website/requirements.txt` (Windows, Python 3.14) | 116 Seiten, gleiches Ergebnis wie im Arbeitsordner |
| `tools/check_site.py` | 0 Fehler: HTML, Titel, Beschreibungen, kanonische Adressen, strukturierte Daten, interne Links, Sitemap |
| Links nach außen | keiner tot; Buy Me a Coffee und Silicon Labs weisen Skripte ab (403) |
| `update.json`, Manifeste, Firmwareteile, ESP Web Tools gegen die Live-Seite | alle 103 Dateien bytegleich |
| Installationsseite im Browser (localhost) | alle 14 Einträge laden ihr Manifest, alle Firmwareteile erreichbar, Knopf wird freigegeben |
| Breiten 320, 375, 900 und 1280 Pixel | keine Seite breiter als der Bildschirm |
| Kontrast, hell und dunkel | alle Texte mindestens 4,5:1 |
| Gewicht der Startseite | rund 110 KB, nichts von fremden Servern |
| Bestätigung für die Search Console mit Testwerten | Meta-Tag und Datei landen an der richtigen Stelle |

Nicht getestet: der Workflow auf GitHub, das Flashen eines Boards über die neue Adresse und die Anzeige in der Google-Suche.
Das geht erst nach der Veröffentlichung.

## 2026-12-14 – Bis zu 16 eigene Zähler (D72)

Testgeräte: Heltec V4 (mit PSRAM) und LILYGO T3 V1.6 (ohne). Alle zusätzlichen Zähler sind erfunden (`990000xx`),
Schlüssel zufällig. Verglichen wurden jeweils ID, Name, Hersteller, Schlüssel vorhanden, Stand, Zählerwechsel,
Ablesungen, Versatz, Tarif und Modbus-Platz.

| Prüfung | Ergebnis |
|---|---|
| Unit-Tests auf dem V4: `test_meterlist` (neu), `test_costs`, `test_modbus`, `test_point` | 27 von 27 bestanden |
| V4: Update von 1.1.0 mit 8 Zählern (6 Tarife mit Schlüsseln, ein Zählerwechsel, eine Ablesung) | keine Abweichung, Kapazität 16 |
| V4: 16 Zähler mit Schlüssel, Tarif und Ablesungen, Neustart | keine Abweichung; der 17. wird mit 409 abgelehnt |
| V4: automatischer Rückfall auf 1.1.0 bei 12 Zählern | die ersten 8 vollständig; nach erneutem Update alle 12 wieder da |
| V4: 9 Zähler entfernt, Neustart | 7 Zähler, keine Abweichung |
| V4: verschlüsselte Sicherung mit 16 Zählern und je 8 Ablesungen (Liste in 2 Zeilen), Wiederherstellung nach dem Entfernen von 9 | 16 Zähler, 13 Schlüssel, 16 Messstellen, 16 Tarife, keine Abweichung |
| V4: Antwortzeiten mit 16 Zählern | `/meters` 0,03 s, `/costs` 0,21 s, `/modbus` 0,04 s |
| V4: freier interner Heap mit 16 Zählern | 150 KB, kleinster Task-Stack 1,8 KB (OLED) |
| V4: die zwei echten eigenen Zähler auf Platz 9 und 10, Neustart | empfangen, Stände aus `v2` nach dem Neustart wieder da |
| V4: MQTT Discovery gegen einen Testbroker am PC, 10 Zähler | beide empfangenen Zähler angemeldet und mit Werten, freier MQTT-Stack 2,0 KB |
| V4: regulärer Tagesbericht an einen Test-SMTP-Server, Neustart, zweiter Bericht | alle 10 Zähler enthalten, Bezugswerte der Plätze 9 und 10 (`st2`) erhalten |
| T3: Update von 1.1.0 mit 8 Zählern, Schlüsseln, Tarifen und je 3 Ablesungen | keine Abweichung, Kapazität bleibt 8, der 9. wird abgelehnt |
| T3: freier Byte-Heap nach 60 s | 53,0 KB statt 53,8 KB mit 1.1.0 |

**Gefundener Fehler:** Ohne zweiten Einstellungsbereich war der NVS des V4 mit 12 Zählern voll, weitere Speicherversuche
scheiterten mit „NVS write failed“. Mit dem zweiten Bereich lief der Test durch. Auf dem T3 trat beim Anlegen des
Bereichs ein FIFO-Überlauf auf, weil dabei einmalig 32 KB Flash gelöscht werden.

Nicht getestet: gleichzeitiger Empfang von mehr als 8 echten eigenen Zählern (es sind nur zwei vorhanden), die geänderte
Weboberfläche im Browser, T3-S3, T-Beam und Eigenbau. Das Hauptgerät ist nicht aktualisiert.

**Release-Dateien 1.2.0:** alle 15 Boards gebaut (`tools/make_release.py`). V4 und T3 laufen mit den Dateien aus
`dist/1.2.0`, aufgespielt per Datei-Update von 1.1.0 (T3, 7 Testzähler) und vom Teststand (V4): keine Abweichung,
Health ok, Empfang läuft. Website lokal gebaut und geprüft, 117 Seiten, 0 Fehler.

## 2026-12-18 – OMS Security Mode 7 als Beta (D73), Version 1.3.0

`pio test -e heltec_v4_sx1262 -f test_catalog` auf dem Test-V4: 15 von 15 bestanden, auch nach dem Umbau der
AFL-Positionen auf einzelne Bytes.

| Test | Ergebnis |
|---|---|
| AES-CMAC, die vier Prüfwerte aus RFC 4493, dazu Eingabe in mehreren Teilen | stimmt |
| XEE-Beispieltelegramm (wmbusmeters-Doku) ohne Schlüssel | `Encrypted`, AFL-Felder an den erwarteten Stellen (MCR 18, MAC 22, 8 Bytes) |
| dasselbe mit falschem Schlüssel | MAC passt nicht, `DecryptFailed`, Daten unverändert |
| dasselbe mit richtigem Schlüssel | 2F 2F an Stelle 36, Werte: Temperatur 20 °C, Firmware 010500 |
| Techem FHKV data IV (Aufbau: ELL 8C, AFL, Mode 7, N = 1) | Werte gelesen |
| Referenztelegramme der Mode-7-Familien (xeeny, fhkvdataiv, elster, hagersmoke, pipersberggas) | alle verglichenen Werte stimmen |

**Release-Dateien 1.3.0:** alle 15 Boards gebaut (`tools/make_release.py`), Flash zwischen 57,6 % (V4) und 98,7 %
(Eigenbau ESP32-S3). Test-V4 per USB von der Testfirmware auf `dist/1.3.0` aktualisiert: Health ok, beide Zähler
erhalten, Empfang läuft, die Weboberfläche liefert die neuen Texte aus.

Nicht getestet: ein echtes verschlüsseltes Mode-7-Telegramm (kein solcher Zähler vorhanden, Rückmeldung aus Issue #8
steht aus), Sichtprüfung im Browser, T3 und die übrigen Boards. Das Hauptgerät ist nicht aktualisiert. Die Katalogstufen
der Mode-7-Familien sind nicht neu erzeugt, nur die Hinweistexte in Geräteliste und Website.
