# CC1101 testen

Der CC1101 ist ab Version 1.0.0-beta.5 in der Firmware für selbst gebaute Geräte enthalten. Seit 1.0.0-beta.6 ist er mit
einem Modul an einem ESP32 getestet (C1 über mehrere Stunden, siehe `docs/dev/TEST_REPORT.md`). Module gibt es viele, und
nicht alle verhalten sich gleich. Wer eines hat, kann mit dieser Anleitung prüfen, ob der Empfang funktioniert, und das
Ergebnis melden. Bitte vorher auf 1.0.0-beta.6 oder neuer aktualisieren, beta.5 bleibt mit GDO0 beim Start hängen. Das
Gerät empfängt nur, es sendet nie auf 868 MHz.

## Was du brauchst

* ESP32 (WROOM oder WROVER) oder ESP32-S3 mit mindestens 4 MB Flash
* CC1101-Modul in der **868-MHz-Ausführung** mit 26-MHz-Quarz und passender Antenne. Ein 433-MHz-Modul besteht alle
  Tests der Firmware, empfängt aber fast nichts. Auf dem Modul oder im Angebot muss 868 (oder 868/915) MHz stehen.
* PC mit aktuellem Chrome oder Edge (Firefox ab Version 151 sollte auch gehen, ist aber noch nicht getestet)
* kurze Kabel, möglichst unter 10 cm
* für die Messwerte Python 3 mit `python -m pip install pyserial` und dieses Repository (auf GitHub unter „Code“ als ZIP
  oder mit `git clone`). Die Befehle unten werden in dessen Hauptordner ausgeführt.

## Verdrahten

Der CC1101 verträgt **nur 3,3 V**. 5 V zerstören ihn. Vor dem Umstecken das Board vom USB trennen.

| CC1101 | ESP32 (Beispiel) | ESP32-S3 (Beispiel) |
|---|---|---|
| VCC | 3V3 | 3V3 |
| GND | GND | GND |
| SCK | 18 | 12 |
| MISO (SO, GDO1) | 19 | 13 |
| MOSI (SI) | 23 | 11 |
| CSN (CS) | 5 | 10 |
| GDO0 **oder** GDO2 | 4 | 9 |

Andere Pins gehen auch, dann unten die eigenen Nummern eintragen. Es reicht eine der beiden GDO-Leitungen, welche ist
egal. Die Anschlüsse sind je nach Modul anders angeordnet, maßgeblich ist der Aufdruck oder das Datenblatt des Moduls.

## Installieren

1. Board per USB anschließen und die [Installationsseite](https://slexx88.github.io/wMBusScope/installation/) öffnen.
2. „Selbstgebautes Gerät“ auswählen, auf „Verbinden“ klicken und installieren. Lief auf dem Board vorher etwas anderes, bei
   „Erase device“ das Häkchen setzen. **Das löscht alles, was vorher auf dem Board war.**
3. Das Heim-WLAN eintragen, wenn die Seite danach fragt. „Visit Device“ öffnet die Weboberfläche.

Ohne die Installationsseite geht es mit den Dateien `eigenbau-esp32` oder `eigenbau-esp32s3` aus dem
[Release](https://github.com/SleXx88/wMBusScope/releases), die Befehle stehen dort in `FLASHEN.txt`. Wie das WLAN ohne USB
eingerichtet wird, steht in der [Einrichtung](einrichtung.md#selbst-gebautes-gerät).

## Funkmodul im Browser einrichten

1. In der Weboberfläche unter „Funkmodul“ den CC1101 wählen. Die vorgeschlagenen Pins sind die aus der Tabelle oben.
2. „Speichern und testen“ klicken. Das Gerät startet neu. Die Seite zeigt das Ergebnis und bei einem Fehler, welche Leitung zu prüfen ist.

## Oder über USB einrichten

`COM5` durch den eigenen Port ersetzen. Die Installationsseite muss dafür geschlossen sein, sonst ist der Port belegt.

ESP32 mit den Pins aus der Tabelle:

```powershell
python tools/wmbusscope.py hardware set --port COM5 --chip CC1101 --sck 18 --miso 19 --mosi 23 --cs 5 --irq 4
```

ESP32-S3 mit den Pins aus der Tabelle:

```powershell
python tools/wmbusscope.py hardware set --port COM5 --chip CC1101 --sck 12 --miso 13 --mosi 11 --cs 10 --irq 9
```

Das Board startet neu und prüft die Verdrahtung. Nach gut einer Minute:

```powershell
python tools/wmbusscope.py hardware show --port COM5 --json
```

Steht dort `"state": "none"` und bei `active` der CC1101, ist die Belegung übernommen. Bei `"state": "failed"` nennt
`message` die Ursache. Nach einer Korrektur an den Kabeln reicht `hardware test --port COM5`.

## Empfang prüfen

Das Board mindestens 30 Minuten laufen lassen, dann:

```powershell
python tools/wmbusscope.py stats --port COM5 --json
```

| Wert | Bedeutung |
|---|---|
| `crc_ok` | fehlerfrei empfangene Telegramme. Größer als 0 heißt: Der CC1101 empfängt |
| `fifo_overruns`, `rx_timeouts`, `reinits`, `radio_errors`, `arm_retries` | sollten 0 sein |
| `header_invalid`, `crc_fail` | einige sind normal (schwache Signale, Störungen) |
| `freq_offset` | wie weit die Telegramme von der Sollfrequenz abweichen, in Stufen von 10 kHz. Liegen die meisten weit von 0, weicht der Quarz des Moduls ab |

Günstige Module weichen oft deutlich von der Sollfrequenz ab, das getestete um 76 kHz. Die Firmware lernt diese Abweichung
aus den ersten gültigen Telegrammen nach dem Start und gleicht sie aus. Am Anfang kommen deshalb weniger Telegramme an als
später. Unter `freq_offset` stehen die Abweichungen aller Telegramme, die mit gültiger CRC unter `crc_ok`.

Bleibt `crc_ok` bei 0, muss das nicht am Treiber liegen: Nicht jeder Zähler funkt in C1 oder T1, und manche nur
tagsüber. Am meisten sagt ein zweiter Empfänger am selben Platz aus.

## Was wir als Rückmeldung brauchen

Bitte als [Issue](https://github.com/SleXx88/wMBusScope/issues), einmal nach 30 Minuten und, wenn möglich, noch einmal nach ein paar Tagen ohne Neustart:

1. Ausgabe von `hardware show`, `stats` und `radio regs` (jeweils mit `--port COM5 --json`)
2. ESP-Typ, genaue Bezeichnung oder Link zum CC1101-Modul, ungefähre Kabellänge
3. ob ein anderer Empfänger am selben Platz mehr oder weniger empfängt

Die drei Ausgaben enthalten keine Zählernummern, Verbrauchswerte, Passwörter oder Netzwerkdaten. Andere Ausgaben
(`devices`, `telegrams`, `diagnostics`, `network`) bitte nicht öffentlich posten.
