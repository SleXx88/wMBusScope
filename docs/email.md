# E-Mail-Berichte

[← Übersicht](README.md)

Das Gerät schickt auf Wunsch Berichte mit Zählerständen, Verbrauch und Kosten, täglich, wöchentlich oder monatlich. Dazu kommen Warnungen, wenn etwas nicht stimmt. Eingestellt wird alles unter „E-Mail“.

## Server

| Verbindung | Port | Boards |
|---|:---:|---|
| SSL/TLS | 465 | Boards mit genug freiem Speicher, siehe [Boards](boards.md#was-geht-auf-welchem-board) |
| STARTTLS | 587 | wie oben |
| unverschlüsselt an einen Mailserver im eigenen Netz | 25 | alle |

Das Zertifikat des Servers wird gegen die eingebauten Mozilla-Stammzertifikate geprüft. Reicht der Speicher für TLS gerade nicht, lehnt das Gerät den Versand ab (`low_memory`), statt den Funkempfang zu gefährden.

## Inhalt der Berichte

* Zählerstände, Stichtagswerte und Gerätestatus
* Verbrauch seit dem vorigen Bericht
* Tabelle der Tageswerte (Wochen- und Monatsbericht, nur mit [Aufzeichnung](verbrauch-und-kosten.md#aufzeichnung))
* Empfang: letztes Telegramm, Signal, Anzahl
* Systemzustand: Laufzeit, WLAN, MQTT, Speicher
* Kosten für den Zeitraum, das Abrechnungsjahr und die Prognose, nur mit Tarif

Jeder Punkt lässt sich abwählen. Ist das Gerät zur Sendezeit aus oder offline, holt es den Bericht bis zu 3 Stunden später nach. Eine Vorschau lässt sich jederzeit schicken, ohne die regulären Berichte durcheinanderzubringen.

## Warnungen

| Warnung | Auslöser |
|---|---|
| Kein Empfang | ein eigener Zähler war 1 bis 168 Stunden nicht zu hören |
| Batterie oder Fehler | der Zähler meldet es selbst |
| Tagesverbrauch | über einem Grenzwert, den du festlegst |
| Mögliches Leck | 24 Stunden lang keine Stunde ohne Verbrauch |
| Speicher | Problem mit der SD Karte |
| Neustart | Absturz, Watchdog oder Unterspannung |

Dieselbe Warnung kommt frühestens nach einer einstellbaren Zahl von Stunden wieder.

Das Passwort für den Mailserver gibt das Gerät nicht mehr heraus. Fremde Zähler tauchen in keiner E-Mail auf.
