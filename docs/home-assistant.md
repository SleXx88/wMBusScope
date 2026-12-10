# Home Assistant und MQTT

[← Übersicht](README.md)

## Einrichten

1. In der Weboberfläche unter „MQTT / Home Assistant“ Broker, Port, Benutzer und Passwort eintragen, „Verbindung testen“ und dann „Speichern und verbinden“.
2. In Home Assistant muss die MQTT-Integration mit demselben Broker verbunden sein. Das Gerät wMBusScope und für jeden eigenen Zähler ein weiteres Gerät erscheinen von selbst, sobald der Zähler nach dem Start sein erstes Telegramm geschickt hat.
3. Den Zählerstand im Energie-Dashboard als Wasserzähler eintragen. Er kommt in m³ als `total_increasing`. Tages- und Monatsverbrauch bekommst du über den Helfer „Verbrauchszähler“ (Utility Meter).

## Was ankommt

| Entität | Wann |
|---|---|
| Zählerstand | immer, bei Messstellen mit [Zählerwechsel](zaehler.md#zählerwechsel) fortlaufend |
| Signalstärke, letzter Empfang, Empfangszähler, online | immer |
| Batterie schwach, Batterie in Prozent, Restlaufzeit, Spannung | wenn der Zähler das sendet |
| Preis, Kosten heute, Monat, Vormonat, Ø je Tag | mit Tarif unter „Kosten“ |
| Kosten im Abrechnungsjahr, Prognose, Erstattung (+) oder Nachzahlung (−) | mit Tarif und Abrechnungsjahr |
| Firmware (Update-Entität) | beim Gerät selbst, mit Online-Update |

Die Entität „Preis“ (zum Beispiel EUR/m³) lässt sich im Energie-Dashboard als Preis eintragen. Kosten rechnet das Gerät höchstens alle 5 Minuten neu. Wird der Tarif entfernt, verschwinden die Kosten-Entitäten wieder.

Die Update-Entität „Firmware“ zeigt eine neue Version an, sobald das [Online-Update](installation.md#online-update) eine gefunden hat. „Installieren“ in Home Assistant spielt sie auf.

Bei einem Decoderfehler meldet das Gerät den Fehler, statt eine Null zu schicken.

## Topics

Alle Topics beginnen mit `wmbusscope/<MAC>/`:

| Topic | Inhalt |
|---|---|
| `status` | `online` oder `offline` (Last Will) |
| `state` | Diagnose des Geräts |
| `update` | Zustand der Update-Entität |
| `meter/<ID>/value` | Stand mit Einheit, nach einem Zählerwechsel auch `meter_id` und `device_value` |
| `meter/<ID>/state` | letzter Empfang, Signalstärke, Anzahl, CRC-Fehler, Modus, Verschlüsselung, Status des Werts |
| `meter/<ID>/extra` | Zusatzwerte wie `battery_low` |
| `meter/<ID>/costs` | Kosten, nur mit Tarif |
| `meter/<ID>/telegram` | Rohtelegramm für einen eigenen Decoder, nur wenn eingeschaltet |

`<ID>` ist die Kennung der Messstelle. Sie bleibt bei einem Zählerwechsel gleich, deshalb laufen auch die Entitäten in Home Assistant weiter.

## Was nicht über MQTT geht

* Geräte aus der Nachbarschaft, nur eigene Zähler
* Schlüssel und Passwörter
* MQTT läuft ohne TLS und ist für das lokale Netz gedacht
