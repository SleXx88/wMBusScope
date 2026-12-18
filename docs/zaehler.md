# Zähler

[← Übersicht](README.md)

## Eigene Zähler

Bis zu 16 Zähler kannst du als eigene eintragen *(neu in 1.2.0, vorher 8)*. Das gilt für Boards mit PSRAM: Heltec V4, LILYGO T3-S3, T-Beam und Eigenbauten mit PSRAM. Auf allen anderen bleibt es bei 8, dort reicht der Arbeitsspeicher nicht. Beim Update bleiben Zähler, Schlüssel, Tarife und Statistik erhalten. Nur für sie speichert wMBusScope Telegramme, Statistik und Verlauf. Eintragen geht über die achtstellige Nummer vom Typenschild oder per Klick in der Liste „Geräte in Reichweite“.

## Suchlauf nach Zählern *(neu in 1.1.0)*

Im Normalbetrieb wertet wMBusScope nur die eigenen Zähler aus. Telegramme anderer Geräte werden gezählt und verworfen. Um einen Zähler zu finden, startest du unter „Geräte in Reichweite“ einen Suchlauf:

| Einstellung | Bedeutung |
|---|---|
| Dauer | 10 Minuten bis 4 Stunden, Standard 30 Minuten. C-Mode-Zähler senden meist alle 2 bis 8 Minuten, S-Mode-Zähler teils nur alle 4 Stunden. |
| Liste | Beginnt leer, stärkster Empfang steht oben. Filter nach Geräteart (auch „nur Zähler“), Hersteller, Mindestempfang, Verschlüsselung und Unterstützung. |
| Nach dem Ende | Das Ergebnis bleibt bis zum Neustart oder „Liste leeren“ sichtbar. „Liste leeren“ gibt auch den Speicher wieder frei. |
| dauerhaft erfassen | Expertenschalter: Die Liste wird ständig gefüllt, auch nach einem Neustart (so wie vor dieser Version). |

> [!TIP]
> Viele Zähler senden nicht rund um die Uhr, weil das Batterie spart. Manche funken nur tagsüber, manche offenbar nur an Werktagen. Ein Nutzer fand an einem Wochenende 7 Geräte und am Montag darauf 64. Bleibt die Liste abends oder am Wochenende fast leer, starte den Suchlauf noch einmal an einem Werktag tagsüber.

Die Liste liegt nur im Arbeitsspeicher. Sie geht nie an MQTT, E-Mail, Modbus oder Logs. Kommandozeile: `wmbusscope.py devices --scan 30`, danach `wmbusscope.py devices`.

Für jeden eigenen Zähler zeigt die Weboberfläche:

* Zählerstand, Stichtags- und Monatswerte, sofern der Zähler sie sendet
* Empfangsstatistik: Anzahl, letzter Empfang, Sendeintervalle, Signalstärke
* Status des Zählers (Störung, Batterie), wenn er ihn mitschickt
* die letzten Telegramme mit allen Feldern, als HEX und aufgeschlüsselt

## Welche Zähler gehen

wMBusScope erkennt 140 Gerätefamilien von Wasser- und Wärmezählern über Heizkostenverteiler bis zu Rauchwarnmeldern. Eine Übersicht nach Geräteart steht in der [README](../README.md#unterstützte-zähler), die vollständige Liste mit dem Prüfstand jedes Geräts in [GERAETE.md](GERAETE.md). Die technischen Kennungen und Ergebnisse der Referenztests stehen in [COMPATIBILITY.md](COMPATIBILITY.md).

Dekodiert wird nach EN 13757-3 (OMS). Dazu kommen eigene Decoder für QUNDIS Q water, Q heat und Q caloric, Techem MK Radio 3 und 4, Techem FHKV data III, Ei Electronics Ei6500 und Diehl/Sappel IZAR (PRIOS).

Geräte, die nicht in der Liste stehen, zeigt wMBusScope trotzdem mit Hersteller an. Senden sie Standardtelegramme nach OMS, kommen meist auch die Werte heraus.

## Verschlüsselte Zähler

Viele Zähler senden verschlüsselt. In der Weboberfläche steht dann „verschlüsselt, Schlüssel fehlt“.

| Verfahren | Was wMBusScope damit macht |
|---|---|
| Unverschlüsselt (Security Mode 0) | ✅ liest die Werte direkt |
| OMS Security Mode 5 (AES-128) | ✅ mit dem Schlüssel für deinen Zähler |
| ELL-Verschlüsselung (AES-CTR, z. B. Kamstrup) | ✅ mit dem Schlüssel für deinen Zähler |
| Diehl/Sappel IZAR (PRIOS) | ✅ ohne Schlüssel, aber nur für eingetragene eigene Zähler |
| OMS Security Mode 7 (AES-128, abgeleiteter Schlüssel) | 🧪 Beta seit 1.3.0: mit dem Schlüssel für deinen Zähler, bisher nur mit Testtelegrammen geprüft |
| Kompakte Telegramme (CI 79, 7B, 73) | ❌ noch nicht, Werte kommen aus den vollständigen Telegrammen |

Den Schlüssel bekommst du beim Messdienst oder beim Vermieter. Eingetragen wird er unter „Eigene Zähler“ bei „Bearbeiten“ (32 Hexadezimalzeichen) oder über USB:

```
python tools/wmbusscope.py --port COM8 meters key-set <Zählernummer>
```

Das Werkzeug fragt den Schlüssel verdeckt ab, er landet also nicht in der Kommandozeile oder im Verlauf. Einmal gespeichert lässt er sich nur ersetzen oder löschen, nicht mehr anzeigen. Er erscheint in keinem Log, Export oder MQTT-Topic. Ausnahme ist die verschlüsselte [Sicherung](sicherung.md), wenn du sie mit Passphrase erstellst.

> [!NOTE]
> Der Schlüssel liegt im internen Speicher (NVS) des ESP32, der nicht verschlüsselt ist. Wer das Board in die Hand bekommt, kann ihn auslesen.

Es gibt keine Schlüsselsuche und keinen Umweg. Fremde Zähler bleiben verschlüsselt.

## Zählerwechsel

*Neu in 1.1.0.*

Wird ein Zähler getauscht, fängt der neue oft bei null an. Damit die Historie nicht abreißt, ist jeder eingetragene Zähler eine **Messstelle**, zum Beispiel „Kaltwasser Wohnung“. Die Messstelle behält ihren Namen, ihre Tageswerte, den Tarif, die Kosten, die MQTT-Themen und die Entitäten in Home Assistant. Nur der physische Zähler dahinter wechselt.

Unter „Eigene Zähler“ → „Wechsel“ trägst du ein:

* die Nummer des neuen Zählers
* das Datum des Wechsels
* den Endstand des alten Zählers
* den Anfangsstand des neuen Zählers (meist 0)

Ein Beispiel:

| | Zähler | Stand am Zähler | Stand der Messstelle |
|---|---|---:|---:|
| Vor dem Wechsel | alter Zähler | 128,450 m³ | 128,450 m³ |
| Wechsel am 10.12.2026 | neuer Zähler | 0,000 m³ | 128,450 m³ |
| Heute | neuer Zähler | 2,350 m³ | **130,800 m³** |

Das Gerät rechnet den Unterschied (Endstand alt minus Anfangsstand neu, hier 128,450) als Versatz auf jeden Wert des neuen Zählers. Gerechnet wird exakt, ohne Rundungsfehler. Die Weboberfläche zeigt beides: den Stand der Messstelle und die Anzeige am Zähler. Home Assistant bekommt den fortlaufenden Stand und sieht keinen Rücksprung, die Anzeige am Zähler steht als `device_value` im MQTT-Wert.

Statistik, Zusatzwerte und der AES-Schlüssel gehören zum alten Zähler und werden beim Wechsel verworfen. Braucht der neue Zähler einen Schlüssel, trägst du ihn neu ein.

**Korrektur:** Fängt derselbe Zähler wieder bei null an, etwa nach einem Rücksetzen, wählst du „Gleicher Zähler, Stand korrigieren“. Schon aufgezeichnete Tageswerte ab dem Datum der Korrektur werden mit verschoben.

**Vertippt?** Den letzten Wechsel kannst du bearbeiten oder rückgängig machen. Die aufgezeichneten Tageswerte werden dabei passend verschoben. Ältere Wechsel bleiben fest.

## Referenzablesungen

Wer den Stand am Display abliest, etwa für die Abrechnung, kann ihn mit Datum festhalten. Bis zu 8 Ablesungen je Messstelle sind möglich, eine neue ersetzt dann die älteste. Neben jeder Ablesung zeigt die Seite den Stand der Messstelle und, mit Aufzeichnung, den letzten aufgezeichneten Wert dieses Tages samt Abweichung. Zählerwechsel und Ablesungen sind Teil der [Sicherung](sicherung.md).

Per Kommandozeile:

```
python tools/wmbusscope.py --host 192.168.x.y meters point 12345678
python tools/wmbusscope.py --host 192.168.x.y meters change 12345678 --new-id 12345679 --date 2026-12-10 --old-end 128.450 --new-start 0
python tools/wmbusscope.py --host 192.168.x.y meters ref-add 12345679 --date 2026-12-10 --value 2.350
```
