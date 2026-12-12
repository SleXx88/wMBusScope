# Hardware und Boardprofile

Hier stehen Pinbelegungen und Hardwaredetails. Welche Funktionen auf welchem Board gehen (Aufzeichnung, verschlüsselte E-Mail, Online-Update, Akkuwerte, Größe der Geräteliste), steht unter [Boards](boards.md#was-geht-auf-welchem-board).

## Tatsächlich vorhandenes Gerät (Stand 2026-12-01)

Ausgelesen per `esptool flash_id` und wMBusScope-Diagnose über USB:

| Merkmal | Wert | Quelle |
|---|---|---|
| USB-UART | Silicon Labs CP210x (VID 0x10C4, PID 0xEA60), COM7 | Windows/pyserial |
| MCU | ESP32-PICO-D4, Revision v1.0, 2 Kerne, 240 MHz | esptool, `diagnostics` |
| Flash | 4 MB eingebettet (Hersteller 0xC8, Device 0x4016) | esptool |
| PSRAM | keiner | `diagnostics` |
| Funkchip | SX127x-Familie, RegVersion 0x12, SPI-Schreib/Rücklesetest OK | `diagnostics` |
| OLED | SSD1306-kompatibel an I²C 0x3C (SDA 21, SCL 22) | I²C-Probe |
| Vorher installierte Firmware | Meshtastic, Region EU_868 | Boot-Log |

**Bewertung:** ESP32-PICO-D4 + OLED an 21/22 + Radio-RESET an GPIO23 passen zum
LILYGO T3 V1.6/V1.6.1. Das 868-MHz-Matching ist durch die frühere
Meshtastic-EU_868-Konfiguration plausibel, aber elektrisch nicht automatisch
feststellbar: RegVersion 0x12 gilt für SX1276/77/78/79 gleichermaßen.
Aufdruck auf Platine/Antenne bitte zusätzlich prüfen.

Die alte Flash-Sicherung liegt in `backups/` (gitignored, enthält
Meshtastic-Konfiguration). Sie wurde zweimal hintereinander im Bootloader
gelesen und war beide Male identisch. Wiederherstellen:

```powershell
~/.platformio/penv/Scripts/python.exe ~/.platformio/packages/tool-esptoolpy/esptool.py --port COM7 --chip esp32 write_flash 0 backups/meshtastic_t3v16_full_4MB_2026-12-01.bin
```

## Eigenbau

Die Envs `custom_esp32` und `custom_esp32s3` haben kein festes Boardprofil. Funkchip und Pins werden zur Laufzeit
eingetragen (D48 bis D53, `docs/dev/PLAN_EIGENBAU.md`), in der Weboberfläche unter „Funkmodul“ oder mit dem CLI. Ohne
Eintrag wird kein Funkpin geschaltet. Beide laufen auf jedem ESP32 oder ESP32-S3 ab 4 MB Flash.

**Verdrahtung, wie sie die Weboberfläche vorschlägt.** Andere Pins sind möglich. Funkmodule vertragen nur 3,3 V.

| Anschluss | ESP32 DevKit | ESP32-S3 DevKit |
|---|---|---|
| SCK, MISO, MOSI, CS | 18, 19, 23, 5 | 12, 13, 11, 10 |
| CC1101: GDO0 oder GDO2 | 4 | 9 |
| SX1276: RESET, DIO1 | 25, 26 | 14, 9 |
| SX1262: RESET, DIO1, BUSY | 25, 26, 27 | 14, 9, 21 |
| SD-Karte (optional): SCK, MISO, MOSI, CS | 14, 33, 13, 32 | 5, 6, 4, 7 |

Geprüft ist davon keine Belegung mit frei verdrahteten Modulen, nur die des T3 V1.6, die ebenfalls zur Auswahl steht.

**Gesperrte Pins:**

| ESP | Gesperrt |
|---|---|
| ESP32 | 6 bis 11 (Flash), 1 und 3 (USB-Seriell), 12 (Flash-Spannung beim Start), 16 und 17 beim ESP32-PICO und mit PSRAM; 34 bis 39 nur als Eingang |
| ESP32-S3 | 26 bis 32 (Flash, PSRAM), 19 und 20 (USB), 43 und 44 (UART0), 33 bis 37 bei Octal-PSRAM |

**Funkmodul über das CLI:**

```powershell
python tools/wmbusscope.py hardware set --port COM7 --chip SX1276 --sck 5 --miso 19 --mosi 27 --cs 18 --rst 23 --irq 33
```

| Angabe | SX1276 | SX1262 | CC1101 |
|---|---|---|---|
| `sck`, `miso`, `mosi`, `cs` | Pflicht | Pflicht | Pflicht |
| `rst` | empfohlen | Pflicht | gibt es nicht |
| `irq` | DIO1, empfohlen | DIO1, Pflicht | GDO0 oder GDO2, Pflicht |
| `busy` | – | Pflicht | – |
| TCXO | `tcxo_en`: GPIO für die Versorgung | `tcxo_v`: Spannung an DIO3, 0 = Quarz | – (Quarz mit 26 MHz nötig) |
| Antennenschalter | `rxen` (dauerhaft HIGH), `txen` (dauerhaft LOW) | zusätzlich `dio2_rf_switch` | wie SX1276, meist nicht vorhanden |

Das Gerät startet neu und prüft die Belegung. `hardware show` nennt das Ergebnis und bei einem Fehler die Leitung, die
nicht funktioniert. Die Antennenanpassung (868 statt 433 MHz) lässt sich nicht prüfen.

**SD-Karte über das CLI** (eigener SPI-Bus, alle vier Pins oder keiner, danach Neustart). `hardware sd-off` entfernt sie.

```powershell
python tools/wmbusscope.py hardware sd-set --port COM7 --sck 14 --miso 2 --mosi 15 --cs 13
```

| Env | Geprüft auf | Status |
|---|---|---|
| `custom_esp32` | T3 V1.6 (ESP32-PICO-D4, SX1276), Pins von Hand eingetragen | **verified reception** (eigener Zähler, 06.12.2026) |
| `custom_esp32s3` | Heltec V4.2 (ESP32-S3R2, SX1262), Pins von Hand eingetragen, `rxen` 2 | **verified reception** (eigener Zähler, 06.12.2026) |
| `custom_esp32` mit CC1101 | ESP32-D0WDQ6 mit CC1101-Modul (Version 0x04), Drahtantenne, GDO0 an GPIO4 | **verified reception** (eigener Zähler, C1 über 6 h, 09.12.2026; T1 nicht nachgewiesen, Sender am Testort zu schwach) |
| `custom_esp32s3` mit CC1101 | kein Aufbau, Anleitung für Tester: `docs/TEST_CC1101.md` | build passed |

Nicht geprüft: WROOM- und WROVER-Module, S3 mit Octal-PSRAM, S3 über USB-Seriell-Wandler (UART0), frei verdrahtete
Funkmodule.

## Boardprofile

Quellen:

* Xinyuan-LilyGO/LilyGo-LoRa-Series, `examples/Factory/utilities.h` (MIT, Stand 2025-07-07)
* PlatformIO-Varianten `ttgo-lora32-v1`, `ttgo-lora32-v2`, `ttgo-lora32-v21new` (Arduino-ESP32 2.0.17)
* Heltec V1/V2/V3: Arduino-ESP32-2.0.17-Varianten `heltec_wifi_lora_32`, `heltec_wifi_lora_32_V2`,
  `heltec_wifi_lora_32_V3` und Meshtastic `variants/esp32/heltec_v1`, `heltec_v2.1`, `variants/esp32s3/heltec_v3`
* T3-S3 V1.x und T3 V1.6.1 TCXO: LILYGO `utilities.h` (s. o.) und Meshtastic `variants/esp32s3/tlora_t3s3_v1`

Die Profile ab Heltec V1 in der Tabelle wurden am 05.12.2026 ohne Hardware angelegt (D42). Jede Pinbelegung ist
aus zwei Quellen abgeglichen, geprüft ist nur, dass die Firmware baut.

| Env | Board | Radio SCK/MISO/MOSI/CS/RST | DIO0/1/2 | OLED SDA/SCL/RST | SD SCK/MISO/MOSI/CS | LED | Bat-ADC | Status |
|---|---|---|---|---|---|---|---|---|
| `t3_v1_6_sx1276` | T3 V1.6/V1.6.1 | 5/19/27/18/23 | 26/33/32 | 21/22/– | 14/2/15/13 (eigener Bus) | 25 | 35 (1:2) | **verified reception** C1/T1 (eigene QDS-Zähler mit gültiger CRC, SD-Aufzeichnung); zuletzt 0.9.10 geprüft (TEST_REPORT 04.12.2026) |
| `t3_v1_3_sx1276` | T3 V1.3 | 5/19/27/18/14 | 26/33/32 | 21/22/– | – | – | 35 | build passed |
| `ttgo_lora32_v1_0_sx1276` | LoRa32 V1.0 | 5/19/27/18/14 | 26/–/– | 4/15/16 | – | 2 | – | build passed |
| `ttgo_lora32_v2_0_sx1276` | LoRa32 V2.0 | 5/19/27/18/12 | 26/–/– | 21/22/16 | 14/2/15/13 | – (LED 22 = SCL) | – | hardware tested (Start, SX1276 per SPI, OLED, WLAN-AP, USB-API; 2026-12-06, CP2104) |
| `heltec_v4_sx1262` | Heltec WiFi LoRa 32 V4 (ESP32-S3R2) | 9/11/10/8/12, BUSY 13 | –/14/– | 17/18/21 (Vext 36, LOW = an) | – (kein Slot; Aufzeichnung im internen Flash, D25) | – | 1 (×5,12, ADC_CTRL 37) | **verified reception** C1 (eigener Zähler, Bestückung KCT8103L); empfängt ~77 % der Frames des T3 (mit der kleineren mitgelieferten Antenne), siehe TEST_REPORT 0.9.5; mit montierter WLAN-Antenne ~82 % (TEST_REPORT 0.9.7) – ob dabei der 0-Ω-Widerstand für die externe WLAN-Antenne umgesetzt war, ist nicht festgehalten; ab Werk ist die eingebaute aktiv. GC1109-Bestückung (V4.2) **hardware tested** (eigene Zähler mit gültiger CRC, 03.12.2026), auf dem geprüften Board ~36 dB weniger RSSI als V4.3, Frontend ohne Einfluss – vermutlich Hardware, siehe TEST_REPORT 04.12.2026 |
| `t3_v1_6_tcxo_sx1276` | T3 V1.6.1 TCXO | 5/19/27/18/23, TCXO-EN 33 | 26/–/32 | 21/22/– | 14/2/15/13 (eigener Bus) | 25 | 35 (1:2) | build passed |
| `heltec_v1_sx1276` | Heltec WiFi LoRa 32 V1 (4 MB) | 5/19/27/18/14 | 26/–/32 | 4/15/16 | – | 25 | – | build passed |
| `heltec_v2_sx1276` | Heltec WiFi LoRa 32 V2/V2.1 (8 MB) | 5/19/27/18/14 | 26/35/34 | 4/15/16 (Vext 21, LOW = an) | – (Aufzeichnung im Flash) | 25 | – | build passed |
| `heltec_v3_sx1262` | Heltec WiFi LoRa 32 V3/V3.1/V3.2 (ESP32-S3FN8) | 9/11/10/8/12, BUSY 13 | –/14/– | 17/18/21 (Vext 36, LOW = an) | – (Aufzeichnung im Flash) | 35 | – | build passed |
| `t3_s3_sx1262` | T3-S3 V1.x SX1262 (ESP32-S3, 2 MB PSRAM) | 5/3/6/7/8, BUSY 34 | –/33/– | 18/17/– | 14/2/11/13 (eigener Bus) | 37 | 1 (1:2) | build passed |
| `t3_s3_sx1276` | T3-S3 V1.x SX1276 (ESP32-S3, 2 MB PSRAM) | 5/3/6/7/8 | 9/33/34 | 18/17/– | 14/2/11/13 (eigener Bus) | 37 | 1 (1:2) | build passed |
| `tbeam_sx1276` | T-Beam V1.0/V1.1/V1.2 SX1276 (ESP32, 8 MB PSRAM) | 5/19/27/18/23 | 26/33/32 | 21/22/– (OLED optional) | – | 4 (LOW = an) | – (PMU) | build passed; Pins von einem Nutzer mit eigenem Build auf einem T22 V1.1 bestätigt (Issue 6, beta.4) |
| `tbeam_sx1262` | T-Beam V1.x SX1262 (ESP32, 8 MB PSRAM) | 5/19/27/18/23, BUSY 32 | –/33/– | 21/22/– (OLED optional) | – | 4 (LOW = an) | – (PMU) | build passed |

Quellen Heltec V4: Heltec-Wiki (Pinbelegung, „FEM Control Pins“, Hardware-Änderungsprotokoll V4.3.1),
Meshtastic `variants/esp32s3/heltec_v4/variant.h`, MeshCore `variants/heltec_v4/LoRaFEMControl.cpp`
(geprüft 03.12.2026).

**Heltec V4 – Funk-Frontend.** Zwischen SX1262 und Antenne sitzt ein Frontend-Baustein mit LNA. Es gibt
zwei Bestückungen; die Firmware erkennt sie beim Start und schaltet nur den Empfangsweg:

| | V4.2: GC1109 | V4.3: KCT8103L |
|---|---|---|
| Versorgung VFEM (GPIO7) | HIGH | HIGH |
| CSD (GPIO2) | Ruhepegel LOW (interner Pull-down) → dann HIGH | Ruhepegel HIGH (interner Pull-up) → HIGH |
| RX/TX-Umschaltung | CTX ← SX1262 DIO2 (LOW im RX) | CPS ← SX1262 DIO2 |
| weiterer Pin | CPS = GPIO46 → LOW (nie voller PA-Pfad) | CTX = GPIO5 → LOW (RX über LNA) |

Erkennung: CSD nach Einschalten der Versorgung kurz als Eingang lesen. Getestet nur die KCT8103L-Bestückung
(eigenes Board, V4.3); der GC1109-Zweig ist seit 03.12.2026 auf einem zweiten Board (V4.2) geprüft: Erkennung und Empfang funktionieren.
SX1262: TCXO 1,8 V über DIO3, DIO2 als RF-Schalter. Die Versionskennung aus Register 0x0320 lautet bei SX1261
und SX1262 gleich („SX1261 V2D 2D02“); die Unterscheidung kommt aus dem Boardprofil.

**Natives USB (ESP32-S3).** Der Heltec V4 hat keinen USB-UART-Wandler; die serielle Schnittstelle läuft über
den USB-Serial/JTAG-Block des S3 (Windows: eigener COM-Port, Reset über RTS möglich). Arduino-ESP32 2.0.17
verliert dort Bytes, wenn man es lässt (Interrupt ignoriert die vom FIFO angenommene Länge, `flush()` verwirft
den Ring). `serial_api.cpp` schreibt deshalb in 64-Byte-Blöcken und wartet vor jedem Block, bis Ring und FIFO
frei sind.

Hinweise:

* **ESP32-PICO-D4:** GPIO16/17 sind intern mit dem Flash verbunden. Die
  Firmware schaltet sie auf PICO-Chips grundsätzlich nicht, auch wenn eine
  Board-Variante dort OLED-RST angibt.
* **GPIO2** (SD MISO) und **GPIO12** (LoRa32 V2.0 Radio-RST) sind
  Strapping-Pins. Sie werden nicht als Ausgang beim Boot getrieben.
* Beim T3 V1.6 haben SD und Radio getrennte SPI-Busse (SD auf HSPI, Radio auf VSPI).
* Ein Reset per RTS (EN-Pin) meldet das ESP32 als `power_on`. Das ist normales Chipverhalten.
* Die SX1278-Varianten (433 MHz) und 2,4-GHz-Varianten (SX1280) sind für
  wM-Bus 868 MHz **nicht geeignet** und haben keine Profile.
* **T3 V1.6.1 TCXO:** GPIO33 versorgt den TCXO und muss vor dem Reset des Funkchips HIGH sein; DIO1 ist dort
  nicht verdrahtet. Der Treiber setzt zusätzlich `RegTcxo` (0x4B) auf 0x19 (TcxoInputOn), solange der Chip schläft.
  Das Profil nur für die TCXO-Ausführung verwenden: Auf dem normalen T3 V1.6 ist GPIO33 der Ausgang DIO1 des
  Funkchips, dort würden zwei Ausgänge gegeneinander arbeiten. Umgekehrt (normales Profil auf TCXO-Board) bleibt
  der TCXO aus und das Board empfängt nichts.
* **Heltec V2/V3:** Das Display hängt an der geschalteten Versorgung Vext (V2 GPIO21, V3 GPIO36, LOW = an).
  Der V3 hat anders als der V4 einen USB-UART-Wandler (CP2102), die serielle Schnittstelle läuft also über UART0.
  Funk und Display sind wie beim V4 verdrahtet, es fehlt nur das Frontend mit LNA.
* **Heltec V1:** DIO1 ist laut Meshtastic nicht auf allen Platinen verbunden, deshalb liest die Firmware den FIFO
  per Abfrage wie beim LoRa32 V1.0. Mit 4 MB Flash und ohne SD gibt es keinen Verlauf.
* **T3-S3:** Natives USB wie beim Heltec V4. GPIO3 (Radio MISO) ist ein Strapping-Pin des S3 und wird nur
  gelesen. Die SX1262-Ausführung nutzt TCXO 1,8 V über DIO3 und DIO2 als RF-Schalter.
* **LILYGO T-Beam V1.x (seit 1.0.0, D57):** Der Funkchip hängt an einem Ladechip (PMU) und ist erst
  versorgt, wenn dieser den Ausgang einschaltet. V1.0 und V1.1 (auch „T22 V1.1“) haben einen AXP192, V1.2 einen
  AXP2101. Die Firmware erkennt ihn beim Start an der Kennung in Register 0x03 (0x03 bzw. 0x4A) und schaltet:

  | | AXP192 (V1.0/V1.1) | AXP2101 (V1.2) |
  |---|---|---|
  | Funkchip | LDO2 → 3,3 V, an | ALDO2 → 3,3 V, an |
  | GPS | LDO3 → aus | ALDO3 → aus |
  | OLED-Anschluss | DCDC1 → 3,3 V, an | (an der ESP32-Versorgung) |
  | ESP32 | DCDC3, wird nie angefasst | DCDC1, wird nie angefasst |

  Ladestrom und Ladeschlussspannung bleiben, wie sie sind. PMU und OLED teilen sich I²C auf GPIO21/22 (0x34, 0x3C).
  Taste GPIO38 (lässt sich unter Display als Taste eintragen), LED GPIO4 (ab V1.1, LOW = an), PMU-Interrupt GPIO35
  und GPS-UART GPIO34/12 bleiben ungenutzt und gesperrt. Das OLED ist beim T-Beam nur gesteckt oder fehlt; ein
  1,3"-Display mit SH1106 lässt sich unter Display als eigene Hardware auf denselben Pins einstellen. Antwortet kein
  Ladechip (etwa T-Beam V0.7 ohne PMU), läuft die Firmware ohne Akkuwerte weiter.
  Quellen: LilyGo-LoRa-Series `utilities.h` und `LoRaBoards.cpp` (Stand 08/2026), Meshtastic
  `variants/esp32/tbeam/variant.h`, Register nach den X-Powers-Datenblättern wie in lewisxhe/XPowersLib (MIT).
* **Ohne Profil:** Heltec Wireless Stick (kleineres 64 × 32-OLED), Wireless Stick Lite und Wireless Tracker
  (kein passendes Display), T-Beam Supreme (SH1106 1,3", ESP32-S3, anderer Ladechip-Aufbau), LILYGO T3 V3.0
  (Funkdetails des SX1262 nicht belegt). Siehe D42.

### Akku und Stromversorgung (seit 1.0.0)

| Board | Quelle | Werte |
|---|---|---|
| T-Beam V1.0/V1.1 | AXP192 | Akkuspannung, Lade- und Entladestrom, Ladestatus, USB-Spannung und -Strom, Systemspannung, Chiptemperatur |
| T-Beam V1.2 | AXP2101 | Akkuspannung, Ladestand in % (Schätzung des Chips), Ladestatus, USB-Spannung, Systemspannung, Chiptemperatur |
| T3 V1.3, V1.6, V1.6.1 TCXO | ADC GPIO35, Teiler 1:2 | nur Akkuspannung |
| T3-S3 | ADC GPIO1, Teiler 1:2 | nur Akkuspannung |
| Heltec V4 | ADC GPIO1, Teiler ×5,12, eingeschaltet über GPIO37 (HIGH) | nur Akkuspannung |

Über den ADC misst die Firmware 16 Werte alle 3 s mit der eFuse-Kalibrierung des ESP32 und glättet sie. Zusammen mit
den Widerständen ist das auf etwa ±3 % genau. Ob ein Akku steckt, kann der ADC nicht erkennen: Ohne Akku liegt am
Anschluss die Ladespannung des Laders. Eine Prozentangabe aus der Spannung gibt es bewusst nicht (CLAUDE.md:
keine vorgetäuschte Prozentanzeige). Heltec V2/V2.1 und V3 bleiben ohne Akkumessung, weil die Verdrahtung je nach
Revision anders ist (V3: Pegel von ADC_CTRL). Die Werte stehen in `/api/v1/power`, kurz in `/status`, auf dem Dashboard,
unter System, auf der Displayseite „Akku“ und per MQTT als Diagnosewerte des Geräts.
