# Entwickeln

[← Übersicht](README.md)

## Selbst bauen

Du brauchst [PlatformIO](https://platformio.org/) (als Erweiterung für VS Code oder als Kommandozeile) und Python 3 mit `pyserial` und `pyyaml`:

```
python -m pip install pyserial pyyaml
git clone https://github.com/SleXx88/wMBusScope.git
cd wMBusScope
```

Den COM Port findest du mit `python tools/wmbusscope.py ports`. Unter Linux heißt er `/dev/ttyUSB0` usw. Dann bauen und flashen, hier für den Heltec V4 an COM8:

```
pio run -e heltec_v4_sx1262 -t upload --upload-port COM8
```

Die Weboberfläche wird dabei aus `web/` gebaut und in die Firmware gelegt. Die Namen aller Umgebungen stehen unter [Boards](boards.md), für selbst gebaute Geräte heißen sie `custom_esp32` und `custom_esp32s3`.

Bricht der Build beim Erzeugen von `bootloader.bin` mit `No module named 'intelhex'` ab, fehlt dem Python von PlatformIO dieses Modul: `~/.platformio/penv/bin/python -m pip install intelhex`.

## Werkzeuge

| Werkzeug | Wofür |
|---|---|
| `tools/build_all.py` | baut mehrere Boards gleichzeitig, danach Übersicht mit RAM und Flash |
| `tools/make_release.py` | Release-Dateien für alle Boards nach `dist/`, Version in `include/fw_version.h` |
| `tools/make_site.py`, `tools/check_site.py` | Projektwebsite mit Installationsseite bauen und prüfen, bei einem Release und bei geänderter Doku macht das GitHub selbst |
| `tools/make_installer.py` | Teil davon: zerlegt die Release-Dateien für den Installer und schreibt `update.json` |
| `tools/build_web.py` | komprimiert die Weboberfläche und prüft, ob jede Route in `docs/openapi.yaml` steht |
| `tools/load_test.py` | Netzlast gegen den laufenden Empfang |
| `tools/crash_capture.py` | fängt Abstürze und dekodiert den Backtrace |
| `tools/doc_screenshots.py` | Bilder für die Doku, blendet persönliche Daten vorher aus |
| `tools/gen_catalog.py`, `tools/gen_device_list.py` | Gerätekatalog, [GERAETE.md](GERAETE.md) und die Übersicht in der README |

`platformio.ini` möglichst selten ändern. Jede Änderung dort löscht die Zwischenstände aller Boards, und jedes muss danach das Arduino-Framework komplett neu übersetzen.

## Tests

Die Tests laufen auf dem Board selbst:

```
pio test -e t3_v1_6_sx1276 --upload-port COM7 --test-port COM7
```

Einzelne Gruppen mit `-f`, z. B. `-f test_modbus` für Registerplan und Protokoll des Modbus-Servers.

## Projektaufbau

```
src/            Firmware: Funk, Parser, Netzwerk, API, Display, MQTT, Modbus, Speicher
lib/wmbus/      wM-Bus Bibliothek: Frames, CRC, Kopfdaten, Datensätze, AES, Gerätekatalog
lib/            CC1101, Prüfung der Pins, WLAN-Einrichtung über USB, Netzwerkprüfung
web/            Weboberfläche (HTML, CSS, JavaScript ohne Framework)
website/        Vorlage, Gestaltung und Seitenliste der Projektwebsite
tools/          Kommandozeile, Build, Lasttests, Generatoren
test/           Tests, die auf dem Board laufen
docs/           Doku für Nutzer, OpenAPI, Logo, Bilder
docs/dev/       Doku für Entwickler
partitions/     Partitionstabellen für 8 und 16 MB Flash und für Eigenbauten
```

## Doku für Entwickler

| Dokument | Inhalt |
|---|---|
| [ARCHITECTURE.md](dev/ARCHITECTURE.md) | Aufbau der Firmware, Empfangspfad, Tasks, Zeitbudget |
| [WMBUS.md](dev/WMBUS.md) | Funkprofile, Frameformate und Quellen der Umsetzung |
| [HARDWARE.md](HARDWARE.md) | Pinbelegung aller Boards, Quellen, Funk-Frontend des Heltec V4 |
| [COMPATIBILITY.md](COMPATIBILITY.md) | erkannte Gerätefamilien mit Kennungen und Referenztests |
| [DECISIONS.md](dev/DECISIONS.md) | Entscheidungen mit Begründung |
| [TEST_REPORT.md](dev/TEST_REPORT.md) | was auf welcher Hardware wie getestet wurde |
| [WEBSITE.md](dev/WEBSITE.md) | Projektwebsite: Aufbau, Veröffentlichung, Search Console |
| [ANALYSIS.md](dev/ANALYSIS.md) | Messungen am eigenen Zähler |
| [PLAN_HARDWARE.md](dev/PLAN_HARDWARE.md), [PLAN_EIGENBAU.md](dev/PLAN_EIGENBAU.md) | Pläne für weitere Boards und Eigenbauten |
| [ISSUE_HELTEC_EMPFANG.md](dev/ISSUE_HELTEC_EMPFANG.md) | Untersuchung zum Empfang des Heltec V4 |

## Mitmachen

Fehler und Ideen gerne als [Issue](https://github.com/SleXx88/wMBusScope/issues). Wer einen Zähler hat, der noch nicht richtig erkannt wird, hilft am meisten mit Hersteller, Modell und einem Telegramm aus der Detailansicht. Bitte vorher prüfen, dass es wirklich der eigene Zähler ist.

## Lizenzen der Komponenten

wMBusScope selbst steht unter [GPL-3.0-or-later](../LICENSE). Druckdateien und Bilder des Gehäuses stehen unter [CC BY-SA 4.0](gehaeuse/LICENSE), Einzelheiten unter [Gehäuse](gehaeuse/README.md#lizenz).

| Komponente | Lizenz |
|---|---|
| Arduino-ESP32 2.0.17 | LGPL-2.1-or-later |
| ESP-IDF 4.4.7 (mit FreeRTOS, lwIP, mbedTLS) | Apache-2.0, FreeRTOS MIT, lwIP BSD-3-Clause |
| ESPAsyncWebServer 3.12.1, AsyncTCP 3.6.1 | LGPL-3.0 |
| ArduinoJson 7.4.3 | MIT |
| ThingPulse ESP8266 and ESP32 OLED driver 4.6.2 | MIT |
| PubSubClient 2.8 | MIT |
| QR Code generator von Nayuki (ESP-IDF Komponente) | MIT |
| Mozilla Stammzertifikate (über certifi) | MPL-2.0 |
| Herstellerliste aus wmbusmeters | CC0-1.0 |
| ESP Web Tools 10.5.2 (nur auf der Installationsseite) | Apache-2.0 |

## Dank

Die Kennungen der Gerätefamilien stammen aus [wmbusmeters](https://github.com/wmbusmeters/wmbusmeters), das viel Vorarbeit zum Thema geleistet hat. Von dort kommen auch die öffentlichen Testtelegramme, mit denen die Decoder geprüft werden.

Für den Funkempfang haben andere Projekte den Weg gezeigt. Übernommen sind daraus nur Einstellungen und Erkenntnisse, kein Code:

* [SzczepanLeon/esphome-components](https://github.com/SzczepanLeon/esphome-components): Funkparameter für C1 und T1, Zeitverhalten des SX1262 nach dem Sync-Wort, Vergleichswerte für den CC1101
* [Kustonium/esphome-wmbus-bridge-rawonly](https://github.com/Kustonium/esphome-wmbus-bridge-rawonly): Funkparameter, Präambel und Pulsform für den SX1262, Bandbreite und Verdrahtung für den CC1101
* [RadioLib](https://github.com/jgromes/RadioLib): Befehle und Register des SX1262 zum Gegenprüfen mit dem Datenblatt von Semtech

Die Einstellungen des CC1101 stammen aus den Unterlagen von Texas Instruments (AN067). Einzelheiten mit dem jeweils geprüften Stand stehen in [WMBUS.md](dev/WMBUS.md).
