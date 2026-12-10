# Plan: Eigenbau-Hardware mit frei wählbaren Pins und CC1101

Stand: 09.12.2026. Status: **Phase 1 umgesetzt** (D48), **Phase 2 auf eigener Hardware getestet** (D49, D55,
1.0.0-beta.6: Starthänger behoben, Frequenzausgleich), **Phase 3 umgesetzt** (D50 bis D53). Veröffentlicht mit 1.0.0-beta.5. Installation
im Browser und WLAN-Verbindung hat der Nutzer danach erfolgreich getestet, der Rest des Gesamttests steht noch aus.
Ergebnisse in `docs/dev/TEST_REPORT.md`.
Führt Phase 5 aus `docs/dev/PLAN_HARDWARE.md`
(„Generisches Profil“) aus und ergänzt den CC1101.

## Ziel

Wer einen ESP32 selbst mit einem Funkmodul verdrahtet, soll eine fertige Datei flashen und Funkchip und Pins danach
in der Weboberfläche oder über USB eintragen. Kein Quellcode, kein eigener Build. Das gilt für CC1101, SX1276 und
SX1262 gleichermaßen. Die elf vorhandenen Boardprofile bleiben, wie sie sind.

## Grundentscheidung

| Weg | Bewertung |
|---|---|
| Ein Profil je Verdrahtung im Quellcode | Skaliert nicht, jede Verdrahtung wäre ein eigenes Release |
| Pins als Build-Flags, jeder baut selbst | Wenig Aufwand für uns, schließt aber alle ohne PlatformIO aus |
| **Eine Eigenbau-Firmware je ESP-Typ, Pins und Funkchip zur Laufzeit** | **Empfohlen.** Wenige Dateien, alle drei Treiber enthalten, Einstellungen im NVS |

Platz ist da: Die Firmware für den klassischen ESP32 ist 1,56 MB groß, der App-Bereich auf 4-MB-Boards fasst 1,97 MB.

## Firmware-Dateien

| Env (Vorschlag) | Für | Bemerkung |
|---|---|---|
| `custom_esp32` | ESP32 DevKit, WROOM, WROVER, D1 Mini 32 | eine Datei für 4, 8 und 16 MB Flash |
| `custom_esp32s3` | alle üblichen ESP32-S3 | eine Datei für 4, 8 und 16 MB Flash |
| `custom_esp32c3` | ESP32-C3 (z. B. Super Mini) | erst nach Messung, siehe Phase 4 |

**Die Flashgröße muss niemand kennen.** Alle Eigenbau-Dateien nutzen die Aufteilung für 4 MB und laufen damit auch auf
8 und 16 MB. Der restliche Flash bleibt frei. Das kostet auf großen Boards nur die Telegrammaufzeichnung im internen
Flash. Wer sie möchte, nimmt eine SD-Karte (Phase 3) oder später eine eigene Datei für 8 oder 16 MB. Boards mit 2 MB
Flash werden nicht unterstützt.

**Auch die PSRAM-Art muss niemand kennen.** Auf S3-Modulen mit Octal-PSRAM (z. B. N16R8) findet die Standarddatei den
PSRAM nicht und arbeitet ohne ihn weiter, also mit kleineren Listen wie der T3. Das ist aus Berichten anderer bekannt
und vor der Freigabe auf einem solchen Modul zu prüfen. GPIO 33 bis 37 müssen dort zur Laufzeit gesperrt werden. Eine
Datei mit Octal-Unterstützung kann später als Option dazukommen.

Nicht geplant: ESP32-S2 (ein Kern, kein Vorteil gegenüber dem C3). ESP32-C6 und H2 fehlen in Arduino-ESP32 2.0.17
und brauchen zuerst den Umstieg auf 3.x.

## Installation und Ersteinrichtung

Ziel: Board anstecken, Installationsseite öffnen, auf „Installieren“ klicken, WLAN eingeben, Funkmodul auswählen.

### Flashen im Browser

Eine Installationsseite auf GitHub Pages mit ESP Web Tools. Empfohlen sind Chrome und Edge am PC. Firefox
ab Version 151 und Chrome auf Android sollten auch gehen, sind aber nicht getestet. Mit Safari sowie auf iPhone und iPad
geht es nicht.

* Die Seite erkennt ESP32, S3 oder C3 selbst und nimmt die passende Datei. Beim S3 unterscheidet sie auch zwischen
  nativem USB und USB-Seriell-Wandler.
* Firmware und Weboberfläche werden zusammen geschrieben, keine Adressen von Hand.
* Die Teile werden einzeln geschrieben statt als eine Gesamtdatei. So bleibt der Einstellungsbereich bei einem Update
  unberührt, wenn der Nutzer nicht ausdrücklich löscht.
* Fertige Boards (T3, Heltec und andere) wählt man weiter aus einer Liste, weil sich das Board nicht erkennen lässt.
* Der Weg über esptool und `FLASHEN.txt` bleibt bestehen.

### WLAN einrichten ohne Display

**Weg 1, empfohlen: direkt über USB auf der Installationsseite.** Das Board hängt beim Flashen ohnehin am Rechner. Die
Firmware spricht dafür zusätzlich das offene Protokoll Improv Serial. Nach dem Flashen fragt die Seite nach dem
Heim-WLAN, das Gerät verbindet sich, und die Seite zeigt den Link zur Weboberfläche. Das Einrichtungs-WLAN wird nicht
gebraucht, und das WLAN-Passwort geht nur über das USB-Kabel. Davon haben auch die festen Boards etwas.

**Weg 2: offenes Einrichtungs-WLAN.** Für alle, die mit esptool flashen oder lieber das Handy nehmen. Das Gerät öffnet
beim ersten Start `wMBusScope-XXXX` ohne Passwort, die Einrichtungsseite öffnet sich am Handy möglichst von selbst
(sonst `http://192.168.4.1/`). Es gelten feste Grenzen:

| Regel | Grund |
|---|---|
| nur in der Eigenbau-Firmware und nur, solange die Einrichtung nie abgeschlossen wurde | feste Boards zeigen ihr Passwort auf dem Display, dort bleibt alles wie heute |
| höchstens ein verbundenes Gerät | kein Mitlesen über eine zweite Anmeldung |
| nach 15 Minuten aus, nach Aus- und Einschalten wieder da | kein vergessenes offenes WLAN |
| nur Einrichtungsseite und deren API-Befehle, kein Token, keine Telegramme, kein Export | ein Fremder findet nichts |
| Abschluss nur mit Heim-WLAN **oder** eigenem AP-Passwort (mindestens 8 Zeichen) | danach gibt es kein offenes WLAN mehr |

Nach dem Abschluss hat auch das spätere Notfall-WLAN immer ein Passwort. Es wird zufällig erzeugt und am Ende der
Einrichtung zum Notieren angezeigt, oder der Nutzer vergibt ein eigenes.

**Restrisiko von Weg 2:** In einem offenen WLAN ohne HTTPS kann jemand in Funkreichweite das eingegebene
WLAN-Passwort in genau diesem Moment mitlesen. Die Einrichtungsseite sagt das und verweist auf Weg 1. Ein festes
Standardpasswort wäre nicht besser, weil es jeder kennt, und ein aus der MAC berechnetes ebenfalls nicht, weil das
Gerät die MAC selbst aussendet.

Die Spezifikation verlangt einen immer geschützten Einrichtungs-AP. Weg 2 ist eine bewusste Ausnahme (D51).

### Ablauf des Assistenten

1. Heim-WLAN auswählen (entfällt nach Weg 1) oder Betrieb ohne Heim-WLAN mit eigenem AP-Passwort.
2. Funkchip und Vorlage wählen, Pins anpassen.
3. Verdrahtung testen: Chip gefunden, Interrupt-Pin in Ordnung.
4. Optional Display einrichten, dann den eigenen Zähler eintragen.

Das WLAN kommt zuerst. Wer noch nichts verdrahtet hat, kann die Schritte 2 bis 4 später nachholen.

### Passwort vergessen oder WLAN gewechselt

* Über USB auf der Installationsseite ein neues WLAN setzen, ohne neu zu flashen.
* BOOT-Taste im laufenden Betrieb 10 Sekunden halten: setzt nur das Netzwerk zurück und startet Weg 2 neu. Zähler und
  Pins bleiben. Die Taste ist abgeschaltet, wenn ihr GPIO anders belegt ist.

## Was der Nutzer einstellt

| Feld | CC1101 | SX1276 | SX1262 |
|---|---|---|---|
| SCK, MISO, MOSI, CS | Pflicht | Pflicht | Pflicht |
| Interrupt | GDO0 oder GDO2, einer reicht, Pflicht | DIO1 (empfohlen) | DIO1, Pflicht |
| RESET | gibt es nicht (Reset per SPI-Befehl) | empfohlen | Pflicht |
| BUSY | – | – | Pflicht |
| TCXO | – | Schaltpin, optional | Spannung an DIO3 oder „Quarz“ |
| Antennenschalter | – | – | DIO2 ja/nein, RXEN und TXEN optional |

Der SX1261 wird wie der SX1262 behandelt, aber erst nach einem Test als unterstützt geführt. SX1268 und SX1278 sind
nicht für 868 MHz gedacht.

Display, Taste und Status-LED sind heute schon frei einstellbar. SD-Karte kommt als Option in Phase 3 dazu.

**Vorlagen:** Fertige Belegungen zum Auswählen und Anpassen, damit niemand bei null anfängt. Aufgenommen wird nur, was
belegt ist. Beispiel aus einem bestätigt funktionierenden Aufbau (ESP32 DevKit + CC1101, Kustonium #22):
SCK 18, MISO 19, MOSI 23, CS 5, GDO0 4, GDO2 27.

## Schutz vor falschen Pins

1. **Prüfung vor dem Speichern** mit dem vorhandenen `core/gpio_check`: Flash-, USB- und reine Eingangspins werden
   abgelehnt, Strapping-Pins gewarnt. Neu ist eine gemeinsame Belegungsliste, damit Funk, Display, Taste, LED und SD
   nie denselben Pin bekommen. Beim WROVER (GPIO 16/17) und bei S3-Modulen mit Octal-PSRAM (GPIO 33 bis 37) erkennt
   die Firmware die belegten Pins selbst.
2. **Ohne Einstellung kein Funk:** Nach dem ersten Flashen wird kein Funkpin geschaltet. Das Gerät startet mit
   WLAN-Einrichtung und USB und meldet „Funkmodul nicht eingerichtet“ statt eines Fehlers.
3. **Übernahme beim Neustart mit Rückfall:** Die neue Belegung gilt erst als Kandidat. Antwortet der Chip, besteht der
   Verdrahtungstest und läuft das Gerät danach 60 Sekunden stabil, wird sie übernommen. Sonst gilt wieder die
   vorherige, und die Ursache wird genannt.
4. **Chip wird geprüft, nicht geglaubt:** SX1276 über RegVersion, SX1262 über die Kennung, CC1101 über PARTNUM/VERSION
   und Zurücklesen der Register. Antwortet ein anderer Chip als eingestellt, nennt die Oberfläche ihn.
5. **Interrupt wird mitgeprüft:** Der Selbsttest lässt den Chip den Interrupt-Pin umschalten. So fällt eine falsche
   Leitung sofort auf und nicht erst nach einer Stunde ohne Empfang. Beim CC1101 führen GDO0 und GDO2 dasselbe Signal,
   Vertauschen ist dort unmöglich.
6. **USB geht immer:** `hardware show`, `hardware set`, `hardware test`, `hardware reset` auch im CLI. Beim S3 hört das
   Gerät auf beiden USB-Buchsen (nativ und Wandler).

Nicht per Software erkennbar ist die Antennenanpassung. Ein CC1101-Modul für 433 MHz meldet sich korrekt und
empfängt bei 868 MHz trotzdem kaum etwas. Das gehört deutlich sichtbar in Einrichtung und README.

## CC1101-Treiber

Der Chip passt in die Schnittstelle `radio::Driver`. Der Ablauf gleicht dem SX1276: 64-Byte-FIFO, das während des
Empfangs geleert wird, gleiche Sync-Folge `54 3D`, danach entscheidet `LengthFn` über C1 oder T1. Beide Modi werden
also gleichzeitig empfangen. Längere Telegramme gehen über den Modus mit unbegrenzter Paketlänge.

Referenzen: `Kustonium/esphome-wmbus-bridge-rawonly` (GPL-3.0-or-later, mit unserer Lizenz vereinbar),
`SzczepanLeon/esphome-components` (nur zum Vergleich, Lizenz vor einer Übernahme klären), TI-Datenblatt SWRS061I und
Errata SWRZ020.

Bekannte Fallen, die von Anfang an berücksichtigt werden:

| Falle | Folge | Maßnahme |
|---|---|---|
| Chip nach dem Reset noch nicht bereit (CHIP_RDYn) | Register gehen still verloren (Kustonium #22) | Bereitschaft abwarten, jedes Register zurücklesen |
| Feste statt unbegrenzter Paketlänge | Abbruch bei 255 Byte (SzczepanLeon #406) | `PKTCTRL0 = 0x02` |
| FIFO vor dem Paketende ganz geleert | doppelte oder verlorene Bytes (Errata) | immer ein Byte im FIFO lassen |
| Statusregister ändern sich beim Lesen | falsche Byteanzahl | lesen, bis zwei Werte gleich sind |
| Empfang bleibt nach Stunden stehen (SzczepanLeon #461, Ursache dort nicht eindeutig) | Gerät wirkt gesund, empfängt aber nichts | Zustand prüfen, regelmäßig neu scharfschalten, Dauertest vor der Freigabe |
| Nur 64 Byte FIFO, voll nach rund 5 ms | Verluste bei Last | Latenz und Overruns unter Weblast messen |

S1 bleibt wie bei den anderen Chips außen vor.

## Umbau im Code

| Stelle | Heute | Künftig |
|---|---|---|
| `include/board_profile.h` | `constexpr kProfile` | Zugriff über `board::profile()`; feste Boards liefern weiter ihre Konstante, Eigenbau den Stand aus dem NVS |
| `src/main.cpp` | Treiber entsteht vor `setup()` | erst nach dem Laden der Hardwareeinstellung |
| `src/radio/driver.cpp` | ein Treiber je Build | Eigenbau: Auswahl aus drei Treibern, feste Boards unverändert |
| `src/radio/radio_profiles.*` | Bandbreiten für SX1276 und SX126x | zusätzlich CC1101 |
| `src/radio/sx1262.cpp` | TCXO und DIO2 aus dem Profil | zusätzlich RXEN/TXEN |
| `src/core/gpio_check.cpp` | Regeln für ESP32 und S3 | gemeinsame Belegungsliste, WROVER und Octal-PSRAM zur Laufzeit, später C3 |
| `src/network/net_manager.cpp` | Einrichtungs-AP immer mit Passwort | Eigenbau: offen bis zum Abschluss, mit den Grenzen oben |
| `src/api/serial_api.cpp` | JSON-Zeilen | zusätzlich Improv Serial auf derselben Schnittstelle |
| `src/api/http_api.cpp` | – | Sperre aller übrigen Befehle im offenen Einrichtungs-WLAN |
| API, CLI, OpenAPI | – | `GET/PUT /hardware`, `POST /hardware/test`, `PUT /hardware/sd` |
| `web/app.js` | – | Seite „Hardware“ nur bei der Eigenbau-Firmware, dazu Hilfe und Info |
| `tools/make_release.py` | 11 Boards | Eigenbau-Dateien und Manifest für die Installationsseite |

## Reihenfolge

| Phase | Inhalt | Abnahme |
|---|---|---|
| 1 | Laufzeitprofil, `custom_esp32` und `custom_esp32s3` mit **SX1276 und SX1262**, Pinprüfung, Rückfall, CLI | Eigenbau-Firmware auf T3 und Heltec-V4-Testgerät mit von Hand eingetragenen Pins; Empfang wie mit der Board-Firmware. Feste Boards unverändert |
| 2 | CC1101-Treiber (beta.5 ungetestet, seit beta.6 mit eigenem Modul getestet: C1 über 6 h, eigener Zähler empfangen; offen: T1, Lasttest, Dauertest über Tage) | eigener Zähler empfangen, Vergleich mit dem T3 am selben Ort, Lasttest, Dauertest über mehrere Tage |
| 3 | Seite „Funkmodul“ mit Vorlagen und Verdrahtungstest (D50), Improv und offenes Einrichtungs-WLAN (D51), Installationsseite (D52), SD-Pins (D53), Doku-Abschluss (siehe unten), Release; offen: Gesamttest | Beide Wege mit gelöschtem Board ohne Display und ohne Kommandozeile durchgespielt; Sperren und Abschaltung des offenen WLANs geprüft; Update erhält die Einstellungen |
| 4 | ESP32-C3 | nur wenn 0 Overruns unter normaler Weblast gemessen sind |

Phase 1 kommt zuerst, weil sie sich ohne neue Hardware prüfen lässt. Fehler im Umbau und Fehler im neuen Treiber
bleiben so getrennt. Der Heltec V4 hat einen Verstärker vor der Antenne, den die Eigenbau-Firmware nicht kennt. Er
taugt deshalb für den Test von Pins und Ablauf, nicht für einen Vergleich der Reichweite.

Die Eigenbau-Firmware hat eine eigene Flash-Aufteilung mit 256 KB für die Weboberfläche (D50), weil der 128-KB-Bereich
der festen 4-MB-Boards fast voll ist. Nach der ersten Veröffentlichung darf sie sich nicht mehr ändern, sonst müssen
alle komplett neu flashen.

Zum ESP32-C3: Funk und WLAN teilen sich einen Kern. Andere Projekte betreiben ihn mit CC1101, tragen aber keine so
umfangreiche Weboberfläche. Bei uns sind außerdem zwei Tasks (Funk und Auswertung) fest auf den zweiten Kern gelegt,
den es dort nicht gibt.

## Doku-Abschluss

Jede Phase hält ihre Entscheidungen und Messungen sofort fest (`DECISIONS`, `TEST_REPORT`, `openapi.yaml`, Changelog).
Letzter Schritt vor der Veröffentlichung ist die Durchsicht der gesamten Doku. Ohne sie gibt es kein Release.

| Stelle | Was zu prüfen ist |
|---|---|
| `README.md` | Eigenbau bei den unterstützten Boards, Flashen über die Installationsseite, Einrichtung ohne Display, Warnung vor 433-MHz-Modulen |
| `docs/HARDWARE.md` | Verdrahtung je Funkchip, geprüfte Vorlagen, gesperrte Pins je ESP, Teststatus |
| `docs/NETWORK_RECOVERY.md` | beide Einrichtungswege, BOOT-Taste, neues WLAN über USB |
| `docs/dev/ARCHITECTURE.md` | Laufzeitprofil, Treiberwahl, CC1101 im Zeitbudget |
| `docs/dev/WMBUS.md` | CC1101-Einstellungen und Quellen |
| `docs/openapi.yaml`, Hilfe des CLI | stimmen mit der Firmware überein |
| Hilfe und Info in `web/app.js` | Eigenbau erklärt, neue Bibliotheken und Lizenzen genannt |
| `FLASHEN.txt` (aus `tools/make_release.py`) | Eigenbau-Dateien |
| `CHANGELOG.md`, `docs/dev/PLAN_HARDWARE.md`, dieser Plan | Stand aktuell, Erledigtes als erledigt markiert |

Vorgehen: Eine Ersteinrichtung nur nach der fertigen Anleitung durchspielen und jede Lücke nachtragen.

## Benötigte Hardware

* ESP32 DevKit (WROOM-32, klassischer ESP32)
* CC1101-Modul in **868-MHz-Ausführung** mit 26-MHz-Quarz, am besten mit SMA-Buchse, dazu 868-MHz-Antenne
* ESP32-S3 mit Octal-PSRAM (z. B. DevKitC-1 N16R8), um die gemeinsame S3-Datei zu prüfen
* später ESP32-C3 Super Mini

Ein eigenes CC1101-Modul gab es zunächst nicht. Der CC1101 wurde deshalb mit dem Vermerk „nicht auf Hardware getestet“
veröffentlicht (Entscheidung vom 07.12.2026). Seit dem 08.12.2026 läuft ein eigener Aufbau, mit 1.0.0-beta.6 entfällt der
Vermerk (TEST_REPORT 09.12.2026).

## Veröffentlichung

Am 07.12.2026 hat der Nutzer entschieden, 1.0.0-beta.5 vor seinem Gesamttest zu veröffentlichen und den Test danach mit
der öffentlichen Installationsseite nachzuholen. Schritte:

1. Datum in `CHANGELOG.md` eintragen, Branch nach `main` bringen.
2. In den Einstellungen des Repositorys unter Pages als Quelle „GitHub Actions“ wählen. In der Umgebung `github-pages`
   muss das Ausrollen für Tags (`v*`) erlaubt sein, sonst lehnt GitHub den Lauf zum Release ab.
3. Release `v1.0.0-beta.5` mit den Dateien aus `dist/1.0.0-beta.5` anlegen. Alle Dateien müssen vor dem Veröffentlichen
   hochgeladen sein, der Workflow `installer.yml` baut daraus die Seite.
4. Installationsseite öffnen und ein Update auf einem Testgerät durchführen.
