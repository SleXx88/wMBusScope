# Plan: schnelle Weboberfläche auf kleinen Boards und Unterstützung vieler ESP32-/Funk-Hardware

Stand: 03.12.2026. Status: **Phase 0 (0.1–0.7 und gestaffelte MQTT-Discovery) umgesetzt in Firmware 0.9.1.**
Abnahme **nicht vollständig**: Beim gleichzeitigen Neuladen von 3 Ansichten mit voller Geräteliste fällt das Byte-Heap-Minimum unter
8 KB (2,9 KB in 0.9.1, 6,8 KB in 0.9.2, 7,3 KB in 0.9.3; siehe `docs/dev/TEST_REPORT.md`). 0.8 ist neu zu bewerten.
**Phase 1 umgesetzt in Firmware 0.9.2, Phase 2 in 0.9.3, Phase 4 Schritt a (Funkschnittstelle mit SX1276) in 0.9.4,
Phase 4 Schritt b (SX1262) und Phase 6 (Heltec V4) in 0.9.5.** Phasen 3 und 5: Plan.

Ziel: MeterScope soll später als öffentliches Projekt auf möglichst vielen ESP32-Boards laufen, mit SX1276 und
SX1262 (weitere Funkchips später). Funktionen werden je nach vorhandener Hardware und freiem Speicher automatisch
zugeschaltet, verkleinert oder abgeschaltet, und zwar sichtbar und mit Begründung statt still.
Der Funkempfang behält dabei immer Vorrang (CLAUDE.md §2).

Reihenfolge: **Phase 0** behebt das aktuelle Hängen auf dem T3 V1.6 (ohne PSRAM). Die Phasen 1–5 bauen die
Hardware-Anpassung auf. Phase 6 nimmt das Heltec WiFi LoRa 32 V4 auf, sobald es da ist.

---

## Phase 0 – Weboberfläche auf dem T3 wieder flüssig machen (sofort)

### Befund (gemessen am 02.12.2026 auf 192.168.1.50, 0.9.0, Laufzeit ~34 min)

| Messung | Ergebnis |
|---|---|
| Einzelabfragen per curl (`/`, `app.js`, `/status`, `/system`) | 35–460 ms, alles 200 |
| Seitenaufbau im Browser, 3× neu geladen | Seite und Kachelwerte nach < 1 s da; **`/telegrams?after_seq=0&limit=8` fünfmal hintereinander 503** (1 Versuch + 4 Wiederholungen, ~6 s) |
| Weitere 503 beim Start | `/ws/ticket`, `/system`, `/status`, `/devices?limit=1` (parallele Anfragen beim Start) |
| Größe Telegrammliste | limit=1: 2,6 KB · limit=4: 10 KB · **limit=8: 12,6 KB** |
| Byte-Heap (8 Bit) | frei ~30 KB, größter Block ~10–21 KB, **Minimum seit Boot 1 488 Byte** |
| WebSocket | 2 Clients verbunden (Obergrenze 2), 25 Ereignisse verworfen, 27 Ablehnungen wegen Speicher |

### Ursachen

1. **Die Telegrammliste ist zu groß für den Speicher.** Beim Start und bei jeder WebSocket-Verbindung lädt die
   Oberfläche (`backfill()` in `web/app.js`) bis zu 8 × 8 Telegramme, und zwar *mit* Record-Liste (~1,5 KB je
   Telegramm). Antwortpuffer plus JSON-Dokument brauchen über 20 KB. Sobald eine zweite Live-Ansicht offen ist,
   passt das nicht mehr: Die Anfrage scheitert jedes Mal und die Wiederholungen nützen nichts. Das Dashboard
   (Signalverlauf, „Telegramme je Zähler“) bleibt leer, bis ein Live-Ereignis kommt, also je nach Sendeintervall
   des Zählers Sekunden bis Minuten. **Das ist das beobachtete Hängen.**
2. **Live-Ansichten verdrängen sich gegenseitig.** Der Server hält höchstens 2 WebSocket-Clients und schließt
   den ältesten (`cleanupClients(2)`). Der verdrängte Tab verbindet sich nach 1 s neu, denn `wsRetry` wird bei
   jedem erfolgreichen Öffnen auf 0 gesetzt, und verdrängt dann seinerseits einen anderen. Bei 3 offenen
   Ansichten (PC, Handy, alter Tab) läuft das im Kreis. Jede Neuverbindung löst Ticket, Handshake und den großen
   `backfill()` aus.
3. **Viele parallele Anfragen beim Start.** Rund 8 gleichzeitige Anfragen, jede mit eigener TCP-Verbindung
   (`Connection: close`), belegen kurzzeitig mehr Heap als frei ist. Einzelne Anfragen bekommen 503 und hängen
   0,6–3 s in den Wiederholungen.
4. **Das Dashboard fragt alle 5 s per Polling ab** (status, health, meters, devices), obwohl der Status ohnehin
   per WebSocket kommt.
5. **Nur 1,5 KB Heap-Reserve im Minimum.** Das ist bis zum nächsten `bad_alloc`-Absturz knapp (siehe D23).

### Maßnahmen

Reihenfolge nach Wirkung zu Aufwand. Jede Maßnahme einzeln messbar.

| # | Maßnahme | Wo | Wirkung |
|---|---|---|---|
| 0.1 | Telegrammliste ohne Records: Parameter `records=0` (Standard bleibt `1`, API rückwärtskompatibel). Oberfläche und Backfill nutzen `records=0`. Records nur in der Detailansicht `GET /telegrams/{seq}`. | `commands.cpp` (`telegrams`), `app.js` (`backfill`), openapi | Liste mit 8 Telegrammen < 3 KB statt 12,6 KB, Backfill klappt auch mit 2 Live-Ansichten |
| 0.2 | Backfill begrenzen: höchstens so viele Telegramme, wie Dashboard und Liste anzeigen (z. B. 24), und nicht bei jeder Neuverbindung neu ab `after_seq=0`, sondern ab `S.lastSeq` (das ist bereits so gedacht, prüfen) | `app.js` | weniger Last bei Neuverbindungen |
| 0.3 | Live-Ansicht in **unsichtbaren Tabs schließen** (`visibilitychange`) und erst beim Zurückkehren neu verbinden. Ein verdrängter Client bekommt einen eigenen Close-Code („andere Ansicht aktiv“) und verbindet sich **nicht** automatisch neu, sondern zeigt „Live-Ansicht pausiert – klicken zum Fortsetzen“. `wsRetry` erst nach 30 s stabiler Verbindung zurücksetzen. | `app.js`, `http_api.cpp` | beendet das gegenseitige Verdrängen |
| 0.4 | Start-Anfragen bündeln: höchstens 2 gleichzeitige API-Anfragen im Browser (kleine Warteschlange in `api()`); optional ein Sammel-Endpunkt `GET /api/v1/overview` (status + health + Zählerkurzliste) für das Dashboard | `app.js`, ggf. `commands.cpp` | keine 503-Welle beim Laden |
| 0.5 | Dashboard-Polling: Status nur noch per WebSocket; Polling alle 5 s nur ohne Live-Verbindung, sonst Zählerliste und Gerätezahl alle 30 s | `app.js` | ~70 % weniger Anfragen im Leerlauf |
| 0.6 | Statische Dateien mit Versionsnamen (`app.<hash>.js`) und `Cache-Control: max-age=31536000, immutable`; `index.html` bleibt `no-cache` | Build-Skript für `data/www`, `http_api.cpp` | Neuladen ohne 45 KB `app.js` und ohne die TCP-Verbindungen dafür |
| 0.7 | Live-Ereignisse schlanker: Telegramm-Event nur mit Kurzdaten (seq, Zeit, Zähler, RSSI, Hauptwert); Details per REST | `http_api.cpp` (WS-Publisher) | kleinere WS-Puffer und weniger verworfene Ereignisse |
| 0.8 | **Abstriche auf Boards ohne PSRAM**, wenn 0.1–0.7 nicht reichen (vorher messen, nicht pauschal): Geräteliste 160 → 96 (spart ~7 KB), nur 1 Live-Ansicht plus Polling-Fallback, Herstellerkatalog-Suche mit kleineren Seiten, „Werte aller Geräte“ nur auf Klick statt in der Liste. Die Geräteliste ist laut D10 ohnehin abschaltbar (spart ~18 KB). | `discovery.h`, `http_api.cpp`, `app.js` | mehr Heap-Reserve |

### Umsetzung (0.9.1, 02.12.2026)

| # | Stand |
|---|---|
| 0.1 | `GET /telegrams?records=0` (ohne Record-Liste, 2,56 → 1,42 KB je Telegramm) reichte nicht für das Ziel, weil die ausgewerteten Zusatzwerte den Rest ausmachen. Zusätzlich `brief=1` (Kurzform wie das Live-Ereignis); die Oberfläche lädt die Liste nur so, in Seiten zu 4, Details nur in der Detailansicht |
| 0.2 | Backfill nur, wenn `hello.newest_telegram_seq` > zuletzt gesehene Seq; nie zwei Backfills gleichzeitig; Ende bei `newest_seq` |
| 0.3 | Tab im Hintergrund: Live-Verbindung nach 10 s zu, beim Zurückkehren neu; verdrängte Ansicht erhält Close-Code 4001 und zeigt „pausiert – fortsetzen“ (Klick); `wsRetry` erst nach 30 s stabiler Verbindung zurück. Server führt die Liste der Live-Ansichten selbst (die Client-Liste der Bibliothek ist nicht threadsicher von außen lesbar) und prüft jede Sekunde statt alle 5 s |
| 0.4 | höchstens 2 gleichzeitige API-Anfragen im Browser; abgebrochene/abgeschnittene Antworten gelten als Fehler (8 s Zeitlimit inkl. Body). Sammel-Endpunkt nicht gebaut (nicht nötig, siehe Messung) |
| 0.5 | Dashboard: mit Live-Verbindung Status per WebSocket, voller Abruf alle 30 s und 1,5 s nach jedem eigenen Telegramm; ohne Live-Verbindung alle 5 s. Periodische Abrufe ruhen in unsichtbaren Tabs |
| 0.6 | `tools/build_web.py` legt `a/app.<hash>.js|css` an; `/a/` mit `Cache-Control: immutable`, `index.html` bleibt `no-cache` |
| 0.7 | Telegramm-Ereignis im WebSocket ohne Entschlüsselung/Auswertung (`records_status: "omitted"`), Details per REST |
| zusätzlich | MQTT-Discovery gestaffelt (40 ms je Nachricht): der Burst beim ersten Telegramm nach dem Start drückte das Heap-Minimum auf 4,7 KB |

### Abnahme Phase 0

- Dashboard mit Signalverlauf und Zählerwerten **in < 2 s sichtbar**, auch mit 2 offenen Ansichten (PC + Handy)
  und einem dritten Tab im Hintergrund.
- Kein 503 bei normaler Bedienung (Seitenwechsel, Neuladen); 503 nur noch unter künstlicher Dauerlast.
- Kein gegenseitiges Verdrängen: Anzahl der WS-Neuverbindungen über 15 min ≤ Anzahl der Tab-Wechsel.
- Byte-Heap-Minimum über 1 h Normalbetrieb **≥ 8 KB** (heute 1,5 KB).
- Funk unverändert: 0 FIFO-Overruns, 0 Queue-Verluste, IRQ-Latenz wie vorher.
- Messung im `docs/dev/TEST_REPORT.md` dokumentieren.

---

## Phase 1 – Hardwareerkennung und ehrliche Fähigkeitsmeldung

Keine Verhaltensänderung, nur erkennen und melden. Vollständig auf dem T3 testbar.

- Beim Boot einmal erfassen: Chipmodell und Kernzahl, Flashgröße, PSRAM-Größe, freier und größter Block im
  Byte-Heap nach dem Start, SD-Karte mountbar, OLED antwortet (I²C), Funkchip-Kennung (SX1276: Register 0x42 =
  0x12; SX1262: Statusabfrage/Registerlesen) an den Pins des Boardprofils.
- Ergebnis als `HardwareInventory` in `AppContext`.
- `GET /api/v1/capabilities` erweitern: jede Funktion mit `state` und `reason`, rückwärtskompatibel (die
  bisherigen Booleans bleiben):

  | state | Bedeutung |
  |---|---|
  | `available` | nutzbar |
  | `not_built` | in dieser Firmware-Variante nicht enthalten |
  | `no_hardware` | z. B. keine SD-Karte erkannt, kein OLED |
  | `insufficient_memory` | z. B. Mail mit TLS ohne PSRAM |
  | `disabled` | vom Nutzer abgeschaltet |

- Die Systemseite zeigt die erkannte Hardware.

### Umsetzung (0.9.2, 02.12.2026)

| Punkt | Stand |
|---|---|
| Inventar | `core::HwInventory` in `app::Context` (`inv`): Chipmodell, Revision, Kerne, Takt, Flash, PSRAM beim Boot; freier Byte-Heap und größter Block einmal 30 s nach dem Start (dann laufen WLAN, Webserver, MQTT, Display). Funkchip-, OLED- und SD-Erkennung gab es schon (`HwDiag`, `storage::stateString()`) und werden mitgemeldet |
| Funkchip | nur SX1276 (RegVersion 0x12 + Schreib-/Lesetest); SX1262-Kennung kommt mit dem Treiber in Phase 4 |
| `GET /capabilities` | neu `hardware` (Inventar + Erkennung) und `features` mit `state`/`reason` für 21 Funktionen; bisherige Booleans unverändert. Zusätzlicher Zustand `error` (Hardware da, aber gestört, z. B. SD voll), weil keiner der fünf geplanten Zustände passte |
| Abgesicherter Modus | WLAN, API, WebSocket, Oberfläche, Display, SD, MQTT, Mail melden `disabled` mit Grund |
| E-Mail mit TLS | `insufficient_memory`, wenn kein PSRAM und der Byte-Heap nach dem Start unter der TLS-Schwelle (60 KB / Block 34 KB) liegt – auf dem T3: 37 KB / 27 KB |
| `GET /diagnostics` | zusätzlich `hardware.inventory` |
| Systemseite | Panel „Erkannte Hardware“ (Kerne, Takt, PSRAM, RAM nach dem Start) und Panel „Funktionen“ mit Status und Grund; Speicherpanel zeigt den Byte-Heap statt nur des Gesamt-Heaps |
| Nicht auf Hardware prüfbar | „kein SD-Slot“, „kein Display“, „Funkchip antwortet nicht“ und abgesicherter Modus: nur Code-Pfad, auf dem T3 ist alles vorhanden |

## Phase 2 – Zentraler Speicherplan statt fester Grenzen

- Neues Modul `core/resource_plan`: berechnet beim Boot aus dem Inventar **einmal** alle Größen. Heute sind sie
  als `constexpr` verstreut:

  | Größe | heute (T3) | ohne PSRAM | mit PSRAM (≥ 2 MB) |
  |---|---|---|---|
  | Geräteliste `kMaxDevices` | 160 | 160 (bzw. Wert aus Phase 0.8) | ~1000 |
  | Telegrammring `kTelegramRing` | 24 | 24 | ~500 |
  | Live-Ansichten | 2 | 2 (bzw. 1) | 4–6 |
  | WS-Warteschlange je Client | 8 | 8 | 32 |
  | Telegramme je API-Seite | 8 | 8 | 32 |
  | Geräte je API-Seite | 8 | 8 | 50 |
  | Mail mit TLS | aus | aus | an |
  | Heap-Reserve für Webserver (D23) | 4 KB / 12 KB | 4 KB / 12 KB | 16 KB / 64 KB |

- Puffer werden einmal beim Start reserviert (`heap_caps_malloc`, mit PSRAM bevorzugt `MALLOC_CAP_SPIRAM`),
  **nie im Funkpfad**. Telegrammring und Geräteliste werden von statischen Arrays auf diese Puffer umgestellt.
- Optional pro Board überschreibbar (Build-Flag) und in Grenzen in den Einstellungen.
- **Abnahme:** Auf dem T3 kommen exakt die heutigen Werte heraus, Heap und Funkwerte wie vorher; alle
  Board-Tests grün.

### Umsetzung (0.9.3, 03.12.2026)

| Punkt | Stand |
|---|---|
| Modul | `core/resource_plan`: `planResources(inventar)` einmal in `setup()` direkt nach dem Inventar, vor allen Puffern; `resources()` liefert die Werte |
| Stufen | `no_psram` (< 1 MB nutzbarer PSRAM): Werte wie bis 0.9.2. `psram` (≥ 1 MB nutzbar): 1000 Geräte, 500 Telegramme, 4 Live-Ansichten, 32 Telegramme / 50 Geräte je Seite, 8 gleichzeitige Antworten, Reserve 64 KB / Block 16 KB. Bis 0.9.4 lag die Schwelle bei 2 MB; ein 2-MB-Chip meldet aber nur 2 095 103 B nutzbar und fiel durch (0.9.5 korrigiert, auf dem Heltec V4 geprüft) |
| Puffer | Geräteliste, Telegrammspeicher und die API-Seitenpuffer über `planAlloc()` (PSRAM bevorzugt, sonst interner RAM), einmal beim Start; bei Fehlschlag halbiert statt ohne Liste |
| Verbraucher | `discoveryCapacity()`, `storeCapacity()` statt `kMaxDevices`/`kTelegramRing`; Seitengrößen, Live-Ansichten, Antwortgrenze und Webserver-Reserve aus dem Plan |
| Webserver-Reserve | misst jetzt nur internen RAM (`MALLOC_CAP_INTERNAL`); ohne PSRAM identisch zu vorher, mit PSRAM sonst wirkungslos |
| Überschreiben | Build-Flags `MS_PLAN_MAX_DEVICES`, `MS_PLAN_TELEGRAM_RING`, `MS_PLAN_LIVE_VIEWS`, `MS_PLAN_TELEGRAMS_PER_PAGE`, `MS_PLAN_DEVICES_PER_PAGE`, `MS_PLAN_JSON_IN_FLIGHT`, mit Grenzen. Einstellung zur Laufzeit: nicht gebaut |
| Nicht im Plan | WS-Warteschlange je Client (`WS_MAX_QUEUED_MESSAGES`, Konstante der Bibliothek beim Bauen; wird gemeldet). Mail mit TLS entscheidet weiter die Speicherprüfung beim Senden, `/capabilities` meldet sie (Phase 1) |
| Bericht | `GET /capabilities` → `resources` (Plan + tatsächlich reserviert mit Bytes); Systemseite Panel „Speicherplan“ |
| Oberfläche | fragt weiter feste Seitengrößen ab (4 Telegramme, 8 Geräte); größere Seiten mit PSRAM erst, wenn ein PSRAM-Board testbar ist |

## Phase 3 – Firmware-Varianten und Feature-Schalter

- Build-Flags `MS_FEATURE_MAIL`, `MS_FEATURE_MQTT`, `MS_FEATURE_SD`, `MS_FEATURE_OLED`, `MS_FEATURE_CATALOG`,
  `MS_FEATURE_DECODERS`, `MS_FEATURE_WEBUI` und drei fertige Varianten:
  - `minimal`: Empfang, eigene Zähler, API, CLI, MQTT; für 4-MB-Boards ohne PSRAM und ohne Display.
  - `standard`: dazu Weboberfläche, OLED, Geräteliste, Decoder, Katalog (heutiger Stand).
  - `full`: dazu Mail mit TLS, große Puffer, später OTA; für PSRAM-Boards.
- Nicht eingebaute oder nicht verfügbare Funktionen blendet die Oberfläche aus oder zeigt sie ausgegraut mit
  dem Grund aus `/capabilities` an („Keine SD-Karte erkannt – Verlauf nicht verfügbar“).
- Logging ohne SD: optional sparsam in LittleFS (kleines Kontingent, gebündelte Schreibzugriffe, Standard
  **aus**, weil Flash-Schreiben Latenz und Verschleiß kostet). **Umgesetzt in 0.9.9** für 16-MB-Boards mit
  eigener Partition `mslog`, siehe D25.

## Phase 4 – Gemeinsame Funkschnittstelle für SX1276 und SX1262

- Schnittstelle `radio::Driver`: `begin(profile)`, `startRx(params)`, `service()` (im Radio-Task),
  `readFrame()`, `rssi()`, `regDump()`, `capabilities()`.
- Jeder Treiber meldet seine Grenzen: unterstützte Modi (C1/T1/S1), **maximale Paketlänge**, RSSI-Verfügbarkeit.
  Die Fähigkeitsübersicht zeigt sie an.
- Umsetzung zuerst mit dem bestehenden SX1276-Code. Keine Funktionsänderung, gleiche Messwerte (Regression mit
  eigenem Zähler und Lastmessung).
- Danach SX1262-Treiber: FSK/GFSK-Paketmodus, Sync-Word, TCXO über DIO3, RF-Schalter über DIO2 oder
  Steuerpins, BUSY-Handshake. **Grenze:** höchstens 255 Byte je Paket. Längere C1- oder T1-Telegramme (bei T1
  nach 3-aus-6-Dekodierung etwa > 170 Byte Nutzdaten) werden erkannt, als abgeschnitten gezählt und nicht als
  CRC-Fehler gewertet. Referenzimplementierungen (z. B. ESPHome-wM-Bus-Komponenten, RadioLib) als Quelle prüfen,
  nicht ungeprüft übernehmen.
- Steuerpins für Antennenschalter und Empfangsverstärker (Liste aus Pin und Pegel im RX) stehen im Boardprofil,
  nicht im Treiber.

### Umsetzung Schritt a (0.9.4, 03.12.2026)

| Punkt | Stand |
|---|---|
| Schnittstelle | `src/radio/driver.h`: `radio::Driver` mit `info()`, `probe()`, `supports()`, `configure()`, `startRx()`, `standby()`, `isReceiving()`, `poll()`, `readFrame()`, `snapshot()`, `lastArmUs()`, `lastArmFailure()`. `ProbeResult` liegt jetzt hier |
| SX1276 | `Sx1276 : Driver`. FIFO-Lesen, Schwellenführung und Präambel-Neustart aus `radio_task.cpp` unverändert in den Treiber verschoben; Registerzugriffe sind privat |
| radio-Task | kennt nur noch `radio::Driver`; Zähler, Zeitmessung, Wiederholung beim Scharfschalten, Befehle und Gesundheitsprüfung unverändert. Länge kommt als Rückruf (`LengthFn`) in den Treiber |
| Auswahl | `radio::boardDriver()` (heute immer SX1276; SX1262-Zweig kommt mit Schritt b). IRQ-Pin aus `info().irq_pin` statt direkt aus dem Boardprofil |
| Profile | `supported` = eingebaut **und** `driver.supports(profil)`; `radio_set` lehnt vom Chip nicht empfangbare Profile mit `not_supported` ab; gespeichertes Profil, das der Chip nicht kann, fällt beim Laden auf den Standard zurück |
| Bericht | `/capabilities` → `hardware.radio.driver` (`family`, `max_frame_bytes`, `frame_length_limited_by_chip`, `rssi`, `irq`). `radio_regs` (USB) zusätzlich `family`; beim SX1276 gleiche Felder wie bisher |
| Kosten | statischer RAM +72 B, Flash +1,9 KB |

### Umsetzung Schritt b (0.9.5, 03.12.2026)

| Punkt | Stand |
|---|---|
| Treiber | `src/radio/sx1262.{h,cpp}`: `Sx1262 : Driver`, nur Empfang (kein TX-Befehl im Code). Befehle und Register aus dem Semtech-Datenblatt, gegengeprüft mit RadioLib `SX126x_commands.h`/`SX126x_registers.h`; Empfangsablauf nach dem getesteten wM-Bus-Empfänger SzczepanLeon/esphome-components `transceiver_sx1262` |
| Paketlänge | **keine 255-Byte-Grenze:** feste Länge 0xFF, beim Auslesen wird `PayloadLength` (0x06BB) immer knapp hinter dem Schreibzeiger `RxAddrPtr` (0x0803) gehalten und der 256-Byte-Ringpuffer fortlaufend gelesen (Semtech AN1200.53). `max_frame_bytes` 440 wie beim SX1276 |
| Ablauf | DIO1 = SyncWordValid → Radio-Task. Danach 8 ms ohne SPI (Störung des Empfangs durch SPI direkt nach dem Sync, SzczepanLeon #464), dann Länge über `LengthFn`, Stillstand 20 ms → Overrun (wenn RxDone) oder Timeout |
| Einstellungen | GFSK, Bitrate/Hub aus dem Profil, Bandbreite C1T1 234,3 kHz (Referenz), C1T1_WIDE 373,6 kHz (abgeleitet), kein Pulsformungsfilter, kein Hardware-CRC, Sync aus dem Profil, RX-Boost (0x08AC = 0x96), Bildkalibrierung 863–870 MHz, DC-DC, Rückfallmodus STDBY_XOSC |
| Auswahl | `MS_RADIO_SX1262` im Env → `boardDriver()` liefert `Sx1262`. SPI-Host je MCU in `spi_bus.h` (ESP32 VSPI, S3 FSPI) |
| Bericht | `ident` (Versionsstring 0x0320) statt `reg_version`, `radio_regs` mit eigenem Layout (Status, IRQ, Fehler, Paketstatus, Zeiger, Gain, Sync, Kennung). `bandwidths()` im Treiber liefert die Bandbreiten für `/radio/profiles` |
| Grenzen | S1 nicht unterstützt (wie SX1276). RSSI = RssiSync aus `GetPacketStatus` |

## Phase 5 – Breite Boardunterstützung und Dokumentation

- Boardprofile erweitern: PSRAM, Flashgröße, SD-Slot, Frontend-Steuerpins, USB-Art (UART-Brücke oder natives
  USB-CDC).
- **Generisches Profil** für Eigenbauten (umgesetzt mit Pins zur Laufzeit, siehe `docs/dev/PLAN_EIGENBAU.md`): Pins aus einer
  validierten Konfigurationsdatei. Der Funk startet nur, wenn der Chip an diesen Pins tatsächlich antwortet; sonst
  Fehlermeldung statt blind geschalteter GPIOs.
- Realistischer Umfang:
  - ESP32 und ESP32-S3: Zielplattformen.
  - ESP32-C3 (ein Kern): nur nach Messung, weil Funk und WLAN sich die CPU teilen.
  - ESP32-C6/H2: brauchen Arduino-ESP32 3.x, also eine eigene Umstellung, später.
- Hardware-Matrix in `docs/HARDWARE.md` mit Teststatus je Board und Modus (`not tested` / `build passed` /
  `hardware tested` / `verified reception`).
- Alle Envs werden bei jeder Änderung gebaut (lokales Skript, später CI).
- Vor dem Öffentlichmachen: Zählernummern, IP und andere persönliche Angaben aus Doku und Tests entfernen.

## Phase 6 – Heltec WiFi LoRa 32 V4 (sobald die Boards da sind)

Bekannte Eckdaten (Heltec-Wiki/Datenblatt V4): ESP32-S3R2, 2 MB PSRAM, 16 MB Flash, SX1262 mit
GC1109-Frontend (28-dBm-Variante), natives USB (kein CP2102), OLED über I²C, **kein SD-Slot**.

| Punkt | Anpassung |
|---|---|
| Build | eigenes Env für ESP32-S3 (PSRAM aktivieren, Partitionstabelle für 16 MB, USB-CDC als serielle Schnittstelle) |
| Funk-Pins | NSS 8, SCK 9, MOSI 10, MISO 11, RST 12, BUSY 13, DIO1 14 (aus Heltec-Pinbelegung; vor dem ersten Start mit Schaltplan gegenprüfen) |
| Frontend GC1109 | Steuerpins und Pegel für Empfang aus dem Heltec-Schaltplan belegen, **nicht raten**. Falsch geschaltet ergibt sehr schlechten Empfang (bekanntes Problem, RadioLib-Diskussion #1665). |
| OLED | SDA 17, SCL 18, RST 21; Versorgungsschalter (Vext) laut Schaltplan prüfen |
| Speicher | Speicherplan „mit PSRAM“ (Phase 2), Mail mit TLS möglich |
| SD | nicht vorhanden → SD-Logging/Verlauf `no_hardware`, optional externes Modul |
| Abnahme | erst „verified reception“, wenn der eigene Zähler auf dem echten Board empfangen und mit dem T3 verglichen wurde (gleicher Standort, gleiche Dauer). Der T3 bleibt bis dahin das Produktivgerät. |

### Umsetzung (0.9.5, 03.12.2026)

| Punkt | Stand |
|---|---|
| Env | `heltec_v4_sx1262`: Board `heltec_wifi_lora_32_V3` als Basis, 16 MB Flash (`default_16MB.csv`), QIO-Flash + QSPI-PSRAM, `ARDUINO_USB_CDC_ON_BOOT=1`. RAM 28,5 %, Flash 21 % von 6,25 MB |
| Boardprofil | Pins wie in der Tabelle oben (gegen Heltec-Wiki und Meshtastic-Variante geprüft); TCXO 1,8 V über DIO3, DIO2 als RF-Schalter, Vext GPIO36 LOW = an |
| Frontend | `src/board/frontend.cpp`: Erkennung GC1109 / KCT8103L über den Ruhepegel von CSD, danach nur Empfangsweg geschaltet. Bericht `/capabilities` → `hardware.radio.frontend`, `/system` → `radio.frontend`. Eigenes Board: **KCT8103L** |
| USB | natives USB-CDC; Byteverluste von Arduino-ESP32 2.0.17 umgangen (64-Byte-Blöcke, Warten auf freien Ring und FIFO). 288 Antworten bis 2,8 KB ohne Fehler |
| Speicher | Stufe `psram` automatisch aktiv (nach Korrektur der Schwelle, siehe Phase 2): Geräteliste 104 KB und Ring 182 KB im PSRAM, Byte-Heap nach Start 1,9 MB |
| Offen | LittleFS-Image (Weboberfläche) noch nicht hochgeladen, WLAN nicht eingerichtet; GC1109-Bestückung nicht auf Hardware geprüft |

---

## Offene Entscheidungen

- Phase 0.8: welche Abstriche auf dem T3 akzeptabel sind (erst nach Messung von 0.1–0.7 entscheiden).
- Mail-Weg auf Boards ohne PSRAM: LAN-Relay ohne TLS, Home-Assistant-Benachrichtigung oder nur auf
  PSRAM-Boards (Phase 3 `full`).
- Name, Lizenz und Bereinigung vor dem Öffentlichmachen des Repos.
