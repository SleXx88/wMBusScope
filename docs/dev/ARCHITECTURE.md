# Architektur

## Empfangspfad

```
SX1276 DIO1 (FifoLevel, GPIO33)
   │  ISR: nur Zeitstempel + vTaskNotifyGiveFromISR (IRAM)
   ▼
radio-Task   (Core 1, Prio 20, 4 KB Stack, exklusiver Besitzer des Funkchips)
   │  über radio::Driver (hier Sx1276): Frame lesen – beim SX1276
   │  FIFO in 16-Byte-Bursts leeren –, Länge aus den ersten 3 Bytes,
   │  RX sofort neu scharf schalten, RSSI beim ersten Byte latchen
   │  xQueueSend(…, 0)  → bei voller Queue: queue_drops++
   ▼
Queue (6 × RxFrame, vorallokiert, ~2,7 KB)
   ▼
wmbus_proc-Task (Core 1, Prio 10)
   │  3-aus-6 (T1) → CRC/Frame A/B → Header → Whitelist
   │  fremd: Zähler und Geräteliste im RAM; eigen: Ringpuffer + Statistik
   ▼
Ringpuffer (eigene Telegramme, Größe je nach RAM, Mutex, sequenzbasiert)
   ▼
Verbraucher: serial_api-Task (Core 0, Prio 2) – Befehle, optionales Streaming
             HTTP-API, WebSocket, MQTT, OLED, Aufzeichnung, E-Mail
             modbus-Task (Core 0, Prio 1, nur wenn eingeschaltet, D68)
```

### Zeitbudget (gemessen, nicht geschätzt)
* Bei 100 kcps dauert ein Byte 80 µs. 16 Bytes, also die Schwelle für FifoLevel,
  sind nach 1,28 ms da; der 64-Byte-FIFO läuft nach 5,1 ms über.
* Die maximale Latenz von IRQ bis zur Bedienung im radio-Task lag in der
  ersten Messung bei **40 µs** (Erstmessung über 63 s). Die Reserve bis zum
  Overrun beträgt also mehr als zwei Größenordnungen.
* Ein Frame wird während des Empfangs gelesen. Das längste beobachtete Lesen
  dauerte 19,4 ms, bestimmt von der Sendedauer des Frames, nicht von der CPU.
* Nach einem Frame ist RX nach höchstens 180 µs wieder scharf.

### Funkschnittstelle `radio::Driver` (seit 0.9.4)
Der radio-Task spricht den Chip nur über `src/radio/driver.h` an: `probe`,
`supports(profil)`, `configure`, `startRx`, `standby`, `isReceiving`, `poll`
(→ `FrameStart`, `Overrun`, `PreambleRestart`, `None`), `readFrame` (liest einen
Frame, schaltet RX nicht neu scharf), `snapshot` (Registerauszug) und `info()`
(Chipfamilie, maximale Framelänge, RSSI, IRQ-Pin). Welche Implementierung
läuft (`Sx1276`, `Sx1262`, `Cc1101`), legt `radio::boardDriver()` fest: bei festen Boards
über das Boardprofil, in der Eigenbau-Firmware nach dem eingestellten Funkchip. Zähler,
Zeitmessung, Befehlsqueue und Statusmaschine bleiben im radio-Task und gelten
damit für jeden Chip gleich. Die wM-Bus-Längenbestimmung reicht der Task als
Rückruf an den Treiber (`LengthFn`).

### Ablauf im radio-Task (SX1276)
1. Warten auf die Notification mit 5 ms Timeout. Bei Timeout erfolgt eine
   Housekeeping-Abfrage.
2. Ist FifoLevel gesetzt, wird ein Frame gelesen. Dabei wird die FIFO-Schwelle
   dynamisch auf die Restlänge gesetzt, damit auch der letzte Block per IRQ
   gemeldet wird.
3. Ein FifoOverrun wird gezählt, danach wird RX neu gestartet.
4. Steht eine Präambel ohne Sync über zwei Abfragen an, wird der Demodulator
   neu gestartet. Sonst bliebe die AGC/AFC auf Rauschen eingerastet.
5. Einmal pro Sekunde wird geprüft, ob der Chip in FSRX/RX ist. Wenn nicht,
   wird er neu initialisiert und die Lücke als `reinit` ausgewiesen.
6. Befehle kommen nur über die Befehlsqueue: Start, Stop, Profil,
   Register-Dump. Ein Profilwechsel erzeugt eine dokumentierte Empfangslücke
   (`gaps`, `gap_total_ms`).

### Ablauf beim CC1101 (nur Eigenbau-Firmware, D49)
Die Logik steht ohne Arduino-Abhängigkeit in `lib/cc1101`, `src/radio/cc1101.cpp` verbindet sie mit SPI und radio-Task.

1. Der Interrupt kommt nach 4 Byte (0,32 ms). Aus den ersten 3 ergibt sich die Länge, danach liest der Task in Blöcken
   ab 16 Byte. Bis zum Überlauf des 64-Byte-FIFO bleiben dann noch rund 3,8 ms.
2. Im FIFO bleibt immer ein Byte, bis das Frame vollständig ist (Errata). Die letzten höchstens 19 Byte werden in einem
   Zug gelesen. Auf die allerletzten Bytes wartet der Task ohne Schlaf, normalerweise höchstens 0,3 ms.
3. Statusregister werden gelesen, bis zwei Werte gleich sind (Errata).
4. Jeder Empfangsstart kalibriert den Oszillator neu. Nach einem Frame fehlen dadurch rund 0,8 ms Empfang (Datenblatt,
   nicht gemessen), beim SX1276 sind es höchstens 0,18 ms.
5. Nach 10 s ohne Frame wird der Empfang neu gestartet, aber nie während ein Frame ankommt. Das hält die Kalibrierung
   aktuell und löst einen hängenden Empfänger. Diese Pausen von rund 0,8 ms zählen nicht als `gaps`.
6. Frequenzausgleich (D55): Beim Lesen eines Frames merkt sich der Treiber `FSCTRL0` + `FREQEST`. Hat das Frame eine
   gültige CRC, gibt der Prozessor-Task diesen Wert über eine atomare Variable an den radio-Task zurück (nur der neueste
   zählt). Der Treiber bildet den Median der letzten 9 Werte und schreibt ihn beim nächsten Empfangsstart in `FSCTRL0`.
   Kein SPI-Zugriff außerhalb des radio-Tasks, nichts wird gespeichert.

## Zustände
App: BOOT → SELF_TEST → SCANNING | IDLE | DEGRADED | ERROR. MAINTENANCE ist für
OTA vorgesehen und noch ungenutzt.

Radio: `stopped`, `scanning`, `reconfiguring`, `error`.

## Datenschutz im Datenpfad
* Die Adresse (Hersteller und ID) wird erst gegen die Whitelist geprüft, wenn
  der CRC von Block 1 gültig ist. Erst dann ist die Adresse vertrauenswürdig.
* Fremde Frames: Kopfdaten, Signalstärke und unverschlüsselte Werte stehen nur in
  der Liste „Geräte in Reichweite“ (D10, D12). Sie liegt im RAM, ist nach einem
  Neustart leer und lässt sich abschalten. Rohdaten fremder Geräte werden nicht
  behalten, und nichts davon geht an MQTT, E-Mail, Aufzeichnung oder Logs.
  Zusätzlich gibt es die anonymen Zähler `foreign_frames` und `foreign_qds`.
* Telegramme eigener Zähler mit fehlerhaftem späteren Block werden mit
  `crc_status: invalid` gespeichert und fließen nicht in die Statistik ein.

## Persistenz (NVS)
| Namespace | Inhalt | Geschrieben bei |
|---|---|---|
| `ms_meters` | Whitelist: `list` mit den ersten 8 Einträgen, `list2` mit Nr. 9 bis 16 auf Boards mit PSRAM (D72) | meters_add / meters_remove / meters_rename |
| `ms_radio` | Profil-ID, Autostart | radio_save |
| `ms_mval` | letzte Stände eigener Zähler (D13), `v1` und ab Nr. 9 `v2` | Wertänderung, max. alle 15 min |
| `ms_disp` | Display-Einstellungen (Seiten, Einschaltdauer, Nachtmodus, Taste, Hardware) | Speichern auf der Display-Seite |
| `ms_hw` | nur Eigenbau-Firmware: Funkchip und Pins, Kandidat und Testergebnis (D48), Pins der SD-Karte (D53) | `hardware set/test/reset/sd-set/sd-off`, danach beim Teststart und beim Ergebnis |
| `ms_net` | bestätigte, vorherige und zu testende Netzwerkeinstellung. Eigenbau: Ohne bestätigte Einstellung gilt das Gerät als nicht eingerichtet (D51) | PUT /network, Bestätigung, Improv, Netzwerkreset |
| `ms_keys` | AES-Schlüssel eigener Zähler (16 Byte je Zähler-ID, write-only, D22) | Setzen/Löschen über API/CLI, Entfernen des Zählers |
| `ms_sd` | SD-Aufzeichnung: an/aus, Rohdaten, Aufbewahrung | Speichern auf der SD-Seite |
| `ms_mail` | E-Mail: Konfiguration `cfg` (Passwort write-only), Berichtsstand `st` (Bezugswerte, letzte Berichte), Bezugswerte ab Nr. 9 in `st2` | Speichern; `st` einmal je gesendetem Bericht |
| `ms_mqtt` | MQTT-Einstellungen (Passwort write-only), Liste angemeldeter Zähler `ann` | mqtt_set; `ann` nur bei Änderung der Menge |
| `ms_disc` | Geräteliste dauerhaft (`mode` 2) oder nur per Suchlauf (0, Standard, D69); der Schlüssel `on` von vor D69 wird gelöscht | Umschalten „dauerhaft erfassen“, nur bei Änderung |
| `ms_mb` | Modbus TCP (D68): ein/aus, Port, Wortfolge, Verbindungen, Grenze „veraltet“, erlaubte Clients; `slots` = Kennung der Messstelle je Registerblock | modbus_set; `slots` nur, wenn eine Messstelle dazukommt oder wegfällt |
| `ms_point`, `ms_cost` | Messstelle (D67) und Tarif je Zähler-ID | nur auf Nutzeraktion |
| `ms_ext` | Merker, dass der zweite Einstellungsbereich angelegt ist (D72) | einmal, sobald er gebraucht wird |

Der NVS-Bereich hat 20 KB. Wird er knapp, kommen Datensätze je Zähler (`ms_keys`, `ms_point`, `ms_cost`) in einen
zweiten NVS-Bereich: die ersten 32 KB der sonst ungenutzten Partition `spiffs` (`src/core/id_store.h`).

Es gibt keine Schreibvorgänge pro Paket.

## Ersteinrichtung und Installationsseite (D51, D52)
* **Improv Serial** läuft auf derselben seriellen Schnittstelle wie das JSON-Protokoll. `LineReader` erkennt Pakete an
  `IMPROV` am Zeilenanfang und gibt sie an `src/api/improv_serial.cpp` weiter. Paketaufbau und Prüfung liegen in
  `lib/improv`. Ein neues WLAN durchläuft dieselbe Transaktion wie in der Weboberfläche, wird aber nach der Verbindung
  ohne Rückfrage übernommen. Scheitert es, bleibt die alte Einstellung.
* **Offenes Einrichtungs-WLAN** (nur `MS_BOARD_CUSTOM`): Zustand und Abschaltung in `net_manager.cpp`, Sperre aller
  übrigen Befehle in `http_api.cpp` (`allowedInSetup()`), eigener DNS-Responder in `captive_dns.cpp`. Der `DNSServer`
  aus Arduino prüft die Länge der Pakete nicht und kam deshalb in einem offenen WLAN nicht infrage.
* **BOOT-Taste** (`src/board/boot_button.cpp`): fragt GPIO 0 ab, solange ihn nichts anderes benutzt.
* **Installationsseite**: Teil der [Projektwebsite](WEBSITE.md), `website/installer.html` und `tools/make_installer.py`. Das Werkzeug braucht nur die Dateien
  eines Releases und zerlegt die Gesamtdatei in ihre Teile. NVS (0x9000 bis 0xDFFF) wird nie geschrieben, deshalb
  bleiben bei einem Update die Einstellungen erhalten. `.github/workflows/installer.yml` veröffentlicht sie auf GitHub
  Pages.

## Speicher (Stand 0.1.x, T3 V1.6, ohne PSRAM)
Statischer RAM laut Build 44,6 KB. Der freie Heap lag in der ersten Messung
bei etwa 294 KB minimal.
