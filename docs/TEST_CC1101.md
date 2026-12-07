# CC1101 testen

Der CC1101-Treiber ist geschrieben und gegen einen simulierten Chip geprüft, aber noch nie mit einem echten Modul
gelaufen. Diese Anleitung ist für Tester mit passender Hardware. Eingerichtet wird im Browser oder über USB. Das Gerät
empfängt nur, es sendet nie auf 868 MHz.

## Was du brauchst

* ESP32 (WROOM oder WROVER) oder ESP32-S3 mit mindestens 4 MB Flash
* CC1101-Modul in der **868-MHz-Ausführung** mit 26-MHz-Quarz und passender Antenne. Ein 433-MHz-Modul besteht alle
  Tests der Firmware, empfängt aber fast nichts. Auf dem Modul oder im Angebot muss 868 (oder 868/915) MHz stehen.
* Python 3 am PC, dazu `python -m pip install esptool pyserial`
* kurze Kabel, möglichst unter 10 cm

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

## Flashen

`COM5` durch den eigenen Port ersetzen. **Das löscht alles, was vorher auf dem Board war.**

ESP32:

```powershell
python -m esptool --chip esp32 --port COM5 write_flash 0x0 wmbusscope-test-esp32.bin
```

ESP32-S3:

```powershell
python -m esptool --chip esp32s3 --port COM5 write_flash 0x0 wmbusscope-test-esp32s3.bin
```

## Funkmodul im Browser einrichten

1. Handy oder PC mit dem offenen WLAN `wMBusScope-XXXX` verbinden. Die Einrichtungsseite erscheint meist von selbst, sonst
   `http://192.168.4.1/` öffnen. Das WLAN schließt sich nach 15 Minuten und ist nach kurzem Trennen vom Strom wieder da.
2. Heim-WLAN auswählen, Passwort eingeben und das angezeigte Passwort für das Geräte-WLAN notieren. Wer in diesem Moment
   in Funkreichweite mithört, könnte das WLAN-Passwort mitlesen.
3. Die angezeigte neue Adresse im Heimnetz öffnen.
4. Unter „Funkmodul“ den CC1101 wählen. Die vorgeschlagenen Pins sind die aus der Tabelle oben.
5. „Speichern und testen“ klicken. Das Gerät startet neu. Die Seite zeigt das Ergebnis und bei einem Fehler, welche Leitung zu prüfen ist.

## Oder über USB einrichten

ESP32 mit den Pins aus der Tabelle:

```powershell
python wmbusscope.py hardware set --port COM5 --chip CC1101 --sck 18 --miso 19 --mosi 23 --cs 5 --irq 4
```

ESP32-S3 mit den Pins aus der Tabelle:

```powershell
python wmbusscope.py hardware set --port COM5 --chip CC1101 --sck 12 --miso 13 --mosi 11 --cs 10 --irq 9
```

Das Board startet neu und prüft die Verdrahtung. Nach gut einer Minute:

```powershell
python wmbusscope.py hardware show --port COM5 --json
```

Steht dort `"state": "none"` und bei `active` der CC1101, ist die Belegung übernommen. Bei `"state": "failed"` nennt
`message` die Ursache. Nach einer Korrektur an den Kabeln reicht `hardware test --port COM5`.

## Empfang prüfen

Das Board mindestens 30 Minuten laufen lassen, dann:

```powershell
python wmbusscope.py stats --port COM5 --json
```

| Wert | Bedeutung |
|---|---|
| `crc_ok` | fehlerfrei empfangene Telegramme. Größer als 0 heißt: Der CC1101 empfängt |
| `fifo_overruns`, `rx_timeouts`, `reinits`, `radio_errors`, `arm_retries` | sollten 0 sein |
| `header_invalid`, `crc_fail` | einige sind normal (schwache Signale, Störungen) |

Bleibt `crc_ok` bei 0, muss das nicht am Treiber liegen: Nicht jeder Zähler funkt in C1 oder T1, und manche nur
tagsüber. Am meisten sagt ein zweiter Empfänger am selben Platz aus.

## Was wir als Rückmeldung brauchen

Bitte einmal nach 30 Minuten und, wenn möglich, noch einmal nach ein paar Tagen ohne Neustart:

1. Ausgabe von `hardware show`, `stats` und `radio regs` (jeweils mit `--port COM5 --json`)
2. ESP-Typ, genaue Bezeichnung oder Link zum CC1101-Modul, ungefähre Kabellänge
3. ob ein anderer Empfänger am selben Platz mehr oder weniger empfängt

Die drei Ausgaben enthalten keine Zählernummern, Verbrauchswerte, Passwörter oder Netzwerkdaten. Andere Ausgaben
(`devices`, `telegrams`, `diagnostics`, `network`) bitte nicht öffentlich posten.

Die Testfirmware ist keine Veröffentlichung. Für die spätere fertige Version muss das Board einmal komplett neu
geflasht werden, dabei gehen die Einstellungen verloren.
