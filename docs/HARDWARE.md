# Hardware und Boardprofile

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

## Boardprofile

Quellen:

* Xinyuan-LilyGO/LilyGo-LoRa-Series, `examples/Factory/utilities.h` (MIT, Stand 2025-07-07)
* PlatformIO-Varianten `ttgo-lora32-v1`, `ttgo-lora32-v2`, `ttgo-lora32-v21new` (Arduino-ESP32 2.0.17)

| Env | Board | Radio SCK/MISO/MOSI/CS/RST | DIO0/1/2 | OLED SDA/SCL/RST | SD SCK/MISO/MOSI/CS | LED | Bat-ADC | Status |
|---|---|---|---|---|---|---|---|---|
| `t3_v1_6_sx1276` | T3 V1.6/V1.6.1 | 5/19/27/18/23 | 26/33/32 | 21/22/– | 14/2/15/13 (eigener Bus) | 25 | 35 (1:2) | **verified reception** C1/T1 (eigene QDS-Zähler mit gültiger CRC, SD-Aufzeichnung); zuletzt 0.9.10 geprüft (TEST_REPORT 04.12.2026) |
| `t3_v1_3_sx1276` | T3 V1.3 | 5/19/27/18/14 | 26/33/32 | 21/22/– | – | – | 35 | build passed |
| `ttgo_lora32_v1_0_sx1276` | LoRa32 V1.0 | 5/19/27/18/14 | 26/–/– | 4/15/16 | – | 2 | – | build passed |
| `ttgo_lora32_v2_0_sx1276` | LoRa32 V2.0 | 5/19/27/18/12 | 26/–/– | 21/22/16 | 14/2/15/13 | – (LED 22 = SCL) | – | build passed |
| `heltec_v4_sx1262` | Heltec WiFi LoRa 32 V4 (ESP32-S3R2) | 9/11/10/8/12, BUSY 13 | –/14/– | 17/18/21 (Vext 36, LOW = an) | – (kein Slot; Aufzeichnung im internen Flash, D25) | – | – | **verified reception** C1 (eigener Zähler, Bestückung KCT8103L); empfängt ~77 % der Frames des T3 (mit der kleineren mitgelieferten Antenne), siehe TEST_REPORT 0.9.5; mit montierter WLAN-Antenne ~82 % (TEST_REPORT 0.9.7). GC1109-Bestückung (V4.2) **hardware tested** (eigene Zähler mit gültiger CRC, 03.12.2026), auf dem geprüften Board ~36 dB weniger RSSI als V4.3, Frontend ohne Einfluss – vermutlich Hardware, siehe TEST_REPORT 04.12.2026 |
| T3-S3 SX1276/SX1262 | – | – | – | – | – | – | – | not tested, noch kein Env |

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
