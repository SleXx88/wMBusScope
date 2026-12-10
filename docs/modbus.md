# Modbus TCP

[← Übersicht](README.md)

*(neu, ab der nächsten Version)*

wMBusScope kann die Werte der eigenen Zähler als Modbus-TCP-Server bereitstellen. Gedacht ist das für Gebäudeleittechnik, DDC-Regler, SPS und SCADA, also alles, was Modbus TCP als Client spricht und keine MQTT-Anbindung hat. Der Server ist nur lesend und ab Werk aus.

## Einschalten

Im Menü **Modbus TCP** den Haken bei „Modbus-TCP-Server einschalten“ setzen und speichern. Mehr braucht es nicht, die übrigen Einstellungen passen für die meisten Anlagen:

| Einstellung | Standard | Wofür |
|---|---|---|
| Port | 502 | Modbus-Standardport |
| Wortfolge bei 32-Bit-Werten | höherwertiges Register zuerst | wenn die Leittechnik verdrehte Werte zeigt, auf „niederwertiges zuerst“ stellen |
| Verbindungen gleichzeitig | 2 | 1 bis 4 |
| Veraltet nach | 60 Minuten | ab wann das Status-Bit „veraltet“ gesetzt wird |
| Erlaubte Clients | leer (jedes Gerät im Netz) | bis zu vier Adressen oder Netze, z. B. `192.168.1.20, 192.168.1.0/24` |

Die Seite zeigt darunter jede Messstelle mit ihrem Registerblock und den Werten, die gerade ausgeliefert werden. So lässt sich die Leittechnik direkt gegenprüfen.

## Was die Leittechnik einstellen muss

| | |
|---|---|
| IP-Adresse | die des wMBusScope, am besten fest vergeben (siehe [Einrichtung](einrichtung.md)) |
| Port | 502 |
| Unit-ID | beliebig, das Gerät antwortet auf jede |
| Funktion | 04 (Input Register, 3xxxx) oder 03 (Holding Register, 4xxxx). Beide liefern dieselben Werte |
| Datentypen | Float32, Int32, UInt32, Int16, UInt16, Big Endian |
| Abfrageintervall | 10 bis 60 Sekunden reichen. Die Werte ändern sich nur, wenn ein Telegramm kommt (bei Wasserzählern typisch alle 2 bis 8 Minuten) |

Manche Programme zählen Register ab 0 statt ab 30001. Dann ist Register 30001 die Adresse 0, 30101 die Adresse 100 und so weiter.

## Registerplan

Jede Messstelle hat einen festen Block von 100 Registern. Messstelle 1 beginnt bei 30001, Messstelle 2 bei 30101, Messstelle n bei 30001 + (n − 1) × 100. Bis zu 16 Blöcke sind möglich.

Neue Messstellen bekommen automatisch den ersten freien Block. Der Block bleibt, wenn andere Zähler gelöscht werden oder der Zähler der Messstelle getauscht wird ([Zählerwechsel](zaehler.md)). Auf der Modbus-Seite lassen sich die Blöcke von Hand umsortieren.

### Block einer Messstelle

Die Register gelten für Messstelle 1. Für Messstelle n kommen (n − 1) × 100 dazu.

| Register | Typ | Wert | Einheit |
|---|---|---|---|
| 30001–30002 | Float32 | Zählerstand | m³, kWh oder Einheiten, siehe 30016 |
| 30003–30004 | Float32 | Verbrauch heute | wie Zählerstand |
| 30005–30006 | Float32 | Momentanleistung | kW |
| 30007–30008 | Float32 | Vorlauftemperatur | °C |
| 30009–30010 | Float32 | Rücklauftemperatur | °C |
| 30011 | Int16 | Signalstärke (RSSI) | dBm |
| 30012 | UInt16 | Status, Bitfeld (siehe unten) | |
| 30013–30014 | UInt32 | Alter des Messwertes | s |
| 30015 | UInt16 | Gerätetyp nach wM-Bus (7 Wasser, 22 Kaltwasser, 6 Warmwasser, 4 Wärme, 2 Strom, 8 Heizkostenverteiler) | |
| 30016 | UInt16 | Einheit des Zählerstands: 0 unbekannt, 1 m³, 2 kWh, 3 Einheiten, 4 kg | |
| 30017–30018 | UInt32 | Zählernummer | |
| 30019–30020 | UInt32 | Telegramme seit dem Neustart | |
| 30021–30022 | Int32 | Zählerstand ganzzahlig | × 10 hoch 30023 |
| 30023 | Int16 | Zehnerexponent zu 30021 | |
| 30024 | UInt16 | Herstellercode (M-Feld, z. B. 0x4493 für QDS) | |
| 30025–30026 | Float32 | Durchfluss | m³/h |
| 30027–30028 | Float32 | Verbrauch gestern | wie Zählerstand |
| 30029–30030 | Float32 | Volumen bei Wärmezählern | m³ |
| 30031–30032 | Float32 | Temperaturdifferenz | K |
| 30033–30034 | Float32 | Stichtagswert | wie Zählerstand |
| 30035–30036 | Float32 | Monatswert | wie Zählerstand |

Register 30037 bis 30100 sind frei und lesen sich als 0. So kann die Leittechnik einen ganzen Block in einer Anfrage holen.

**Einheiten:** Energie kommt immer in kWh, auch wenn der Zähler MJ oder GJ sendet. Leistung in kW, Durchfluss in m³/h. Damit muss in der Leittechnik nichts umgerechnet werden.

**Warum zwei Zählerstände?** Float32 hat nur etwa sieben gültige Stellen. Für 1.234,567 m³ reicht das, für einen Wärmezähler mit 123.456,789 kWh nicht mehr. Der ganzzahlige Wert in 30021–30022 ist exakt: 130800 mit Exponent −3 ergibt 130,800 m³.

**Verbrauch heute und gestern** kommen aus den aufgezeichneten Tageswerten. Das braucht eine eingeschaltete [Aufzeichnung](verbrauch-und-kosten.md) und eine gestellte Uhr. Gerechnet wird vom letzten Stand des Vortags bis zum neuesten Stand, so wie auf der Seite „Verbrauch“. Ohne Aufzeichnung steht dort NaN.

**Leistung, Temperaturen und Durchfluss** gibt es nur, wenn der Zähler sie sendet. Ein Wasserzähler hat keine Vorlauftemperatur, dort steht NaN.

### Status-Bits (30012)

| Bit | Bedeutung |
|---|---|
| 0 | Block ist einer Messstelle zugeordnet |
| 1 | Zählerstand vorhanden |
| 2 | Zählerstand seit dem letzten Neustart empfangen. Fehlt das Bit bei gesetztem Bit 1, stammt der Stand aus dem Speicher |
| 3 | Messwert veraltet: länger als eingestellt kein Telegramm, oder noch nie eins |
| 4 | verschlüsselt, Schlüssel fehlt oder passt nicht |
| 5 | Telegramm nicht dekodierbar |
| 6 | Batteriewarnung des Zählers |
| 7 | Zähler meldet einen Fehler |
| 8 | Tagesverbrauch unvollständig (Aufzeichnung begann heute oder dazwischen lagen Tage ohne Empfang) |
| 9 | Zählerwechsel erfasst, der Stand ist der der Messstelle |

Für einen Alarm in der Leittechnik reicht meist Bit 3. Wer es genauer will, wertet 30013–30014 (Alter in Sekunden) selbst aus.

### Fehlende Werte

Ein fehlender Wert ist nie 0, damit kein falscher Verbrauch entsteht:

| Typ | Kein Wert |
|---|---|
| Float32 | NaN (0x7FC00000) |
| Int16 | −32768 |
| UInt32 | 4294967295 |
| Int32 (Zählerstand ganzzahlig) | −2147483648 |

Ein unbelegter Block liefert Status 0.

### Systemwerte

| Register | Typ | Wert |
|---|---|---|
| 39001 | UInt16 | Version des Registerplans (1) |
| 39002 | UInt16 | belegte Messstellen |
| 39003 | UInt16 | Messstellen höchstens (16) |
| 39004 | UInt16 | Abstand der Blöcke (100) |
| 39005–39006 | UInt32 | Betriebszeit in s |
| 39007–39008 | UInt32 | Uhrzeit als Unix-Zeit (UTC), 0 solange die Uhr nicht gestellt ist |
| 39009 | UInt16 | Systemstatus: Bit 0 Funk empfängt, Bit 1 Uhr gestellt, Bit 2 Tageswerte werden aufgezeichnet, Bit 3 WLAN verbunden, Bit 4 Wortfolge niederwertig zuerst |
| 39010–39011 | UInt32 | eigene Telegramme seit dem Neustart |
| 39012–39014 | UInt16 | Firmwareversion (Haupt-, Neben-, Patchnummer) |
| 39015 | UInt16 | Funk: 0 aus, 1 Empfang, 2 Fehler |
| 39017–39018 | Float32 | Testwert 1234,5 |

Mit dem Testwert lässt sich die Wortfolge prüfen: Zeigt die Leittechnik 1234,5, stimmt sie. Bei einer riesigen oder winzigen Zahl die Wortfolge umstellen.

Zusätzlich beantwortet das Gerät „Read Device Identification“ (Funktion 43/14) mit Hersteller `wMBusScope`, Board und Firmwareversion.

## Sicherheit

Modbus kennt weder Passwort noch Verschlüsselung. Wer das Gerät im Netz erreicht, kann die Werte der eigenen Zähler lesen. Deshalb:

* Unter „Erlaubte Clients“ nur die Adresse der Leittechnik eintragen. Andere Verbindungen werden sofort getrennt.
* Über das offene Einrichtungs-WLAN nimmt der Server keine Verbindungen an.
* Schreiben geht nicht. Schreibbefehle beantwortet das Gerät mit „illegal function“. Am Funk und an den Zählern ändert Modbus nichts.
* Es gibt nur Werte der eigenen Zähler, nie Geräte in Reichweite.
* Port 502 nicht ins Internet weiterleiten.

## Ohne Leittechnik prüfen

Das Kommandozeilenwerkzeug bringt einen kleinen Modbus-Client mit, ganz ohne Zusatzpakete:

```
python tools/wmbusscope.py --host 192.168.1.50 modbus status
python tools/wmbusscope.py --host 192.168.1.50 modbus read --slot 1
python tools/wmbusscope.py --host 192.168.1.50 modbus read --system
python tools/wmbusscope.py --host 192.168.1.50 modbus read --start 30001 --count 14
python tools/wmbusscope.py --host 192.168.1.50 modbus set "{\"enabled\": true, \"allow\": \"192.168.1.20\"}"
```

`--slot` und `--system` holen den Registerplan vom Gerät und zeigen die Werte mit Namen, `--start` die rohen Register. Jedes andere Modbus-Werkzeug geht natürlich auch.

## Über die API

`GET /api/v1/modbus` liefert Einstellungen, Zustand, den Registerplan und die Messstellen mit ihren Blöcken und Werten. `PUT /api/v1/modbus` ändert die Einstellungen, zum Beispiel `{"slots": {"12345678": 3}}` für Block 3. Mehr in der [openapi.yaml](openapi.yaml).

## Grenzen

* Nur lesend und nur Modbus TCP. Modbus RTU über RS-485 gibt es nicht, dafür fehlt die Hardware auf den Boards.
* Ein Zähler sendet nur alle paar Minuten. Schneller abfragen bringt keine neueren Werte.
* BACnet/IP ist nicht eingebaut. Die Werte sind intern so vorbereitet, dass es später dazukommen kann.
