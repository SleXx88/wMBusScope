# Installation und Update

[← Übersicht](README.md)

## Was du brauchst

* Ein Board aus der [Board-Liste](boards.md) oder einen [ESP32 mit Funkmodul](eigenbau.md), dazu eine 868 MHz Antenne
* Ein USB Kabel, das auch Daten überträgt (reine Ladekabel gibt es leider oft)
* Einen Rechner mit aktuellem Chrome oder Edge. Firefox ab Version 151 sollte auch gehen, getestet haben wir das noch nicht.

## Im Browser installieren

1. Board per USB anschließen und die [Installationsseite](https://slexx88.github.io/wMBusScope/installation/) öffnen.
2. Hardware auswählen und auf „Verbinden“ klicken.
3. „Install wMBusScope“ wählen. Das Schreiben dauert ein paar Minuten.
4. Danach fragt die Seite nach deinem WLAN. Ist das Gerät verbunden, führt „Visit Device“ zur Weboberfläche.

Weiter geht es mit der [Einrichtung](einrichtung.md).

Mit Safari sowie auf iPhone und iPad geht die Installation nicht. Auf Android soll sie mit aktuellem Chrome klappen, getestet ist das nicht. Die Weboberfläche des fertigen Geräts läuft dagegen in jedem Browser, auch auf dem Handy.

Findet der Rechner das Board nicht, hilft meist ein anderes Kabel oder der Treiber für den USB-Chip des Boards (CP210x oder CH340). Die Installationsseite erklärt das genauer.

## Update

Es gibt drei Wege. Einstellungen, Zähler und Aufzeichnung bleiben bei allen erhalten.

| Weg | Wann | Kabel nötig |
|---|---|:---:|
| Über die Weboberfläche mit einer Datei | jederzeit, ab 1.0.0 | ❌ |
| Online-Update | das Gerät findet neue Versionen selbst | ❌ |
| Über die Installationsseite | von einer Beta bis 1.0.0-beta.6, oder wenn sonst nichts geht | ✅ |

### Über die Weboberfläche

Unter **System → Firmware-Update** die Datei `…-firmware.bin` für dein Board aus den [Releases](https://github.com/SleXx88/wMBusScope/releases) wählen und installieren. Die Seite prüft vorher, ob die Datei zum Board passt. Der Funkempfang ruht etwa eine Minute, dann startet das Gerät neu. Startet die neue Version nicht sauber, kehrt es von selbst zur vorherigen zurück.

Mit dem Kommandozeilenwerkzeug:

```
python tools/wmbusscope.py update --host 192.168.x.y --file wmbusscope-<version>-heltec-v4-firmware.bin
```

Die Datei wird nicht auf eine Signatur geprüft. Nimm deshalb nur Dateien aus den Releases oder eigene Builds.

### Online-Update

Das Gerät fragt alle 12 Stunden die Datei `update.json` auf der Installationsseite ab. Eine neue Version erscheint unter Firmware-Update, auf der Systemseite des Displays und in Home Assistant als Update-Entität „Firmware“. Installiert wird mit einem Klick, in der Weboberfläche oder in Home Assistant. Auf Wunsch installiert das Gerät neue Versionen selbst, zu einer festen Stunde in der Nacht. Das passiert nur mit gültiger Uhrzeit und nie mit einer Version, die schon einmal zurückgenommen wurde.

* Der Download läuft über HTTPS mit Prüfung des Zertifikats. Größe und SHA-256 werden mit `update.json` verglichen, danach folgt dieselbe Prüfung wie beim Update aus einer Datei.
* Eine Signatur gibt es auch hier nicht. Wer das GitHub-Konto übernähme, könnte eigene Firmware verteilen.
* „Auch Beta-Versionen“ bietet zusätzlich Vorabversionen an. Standard ist aus.
* Die Suche lässt sich abschalten. Bei jeder Suche sieht GitHub die IP-Adresse deines Internetanschlusses.
* Boards ohne PSRAM haben für HTTPS meist zu wenig freien Speicher. Dann sucht und lädt dein Browser („Über diesen Browser suchen“). Das geht auch, wenn das Gerät selbst kein Internet hat. Automatik und Anzeige in Home Assistant gibt es auf diesem Weg nicht. Welches Board was kann, steht unter [Boards](boards.md#was-geht-auf-welchem-board).

```
python tools/wmbusscope.py update --host 192.168.x.y --check
python tools/wmbusscope.py update --host 192.168.x.y --online
python tools/wmbusscope.py update --host 192.168.x.y --set '{"auto_install":true,"auto_hour":3}'
```

## Von Hand flashen

Wer die Installationsseite nicht nutzen kann oder will, nimmt die Dateien aus den [Releases](https://github.com/SleXx88/wMBusScope/releases). Für jedes Board gibt es zwei, für selbst gebaute Geräte heißen sie `eigenbau-esp32` und `eigenbau-esp32s3`.

| Datei | Adresse | Wofür |
|---|---|---|
| `…-komplett.bin` | `0x0` | Erstinstallation, setzt alle Einstellungen zurück |
| `…-firmware.bin` | `0x10000` | Update, Einstellungen und Zähler bleiben |

Geflasht wird mit esptool (`python -m pip install esptool`). Die Befehle für jedes Board stehen in `FLASHEN.txt` im Release. Für den Heltec V4 sieht die Erstinstallation so aus:

```
python -m esptool --chip esp32s3 --baud 921600 write_flash 0x0 wmbusscope-<version>-heltec-v4-komplett.bin
```

Bei einem Update über USB vorher den Bereich `0xe000` löschen (`erase_region 0xe000 0x2000`). Sonst startet ein Gerät, das schon einmal über die Weboberfläche aktualisiert wurde, weiter die alte Firmware. `FLASHEN.txt` enthält beide Befehle.

Selbst bauen mit PlatformIO: siehe [Entwickeln](entwickeln.md).
