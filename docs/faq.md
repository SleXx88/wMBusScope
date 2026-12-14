# Häufige Fragen

[← Übersicht](README.md)

## Zähler auslesen

### Kann ich meinen Funkwasserzähler selbst auslesen?

Ja, wenn er Wireless M-Bus im C- oder T-Modus auf 868,95 MHz sendet und entweder unverschlüsselt funkt oder du den Schlüssel hast. Das trifft auf viele Wasserzähler zu, die der Messdienst per Funk abliest. wMBusScope empfängt dann dieselben Telegramme und zeigt den Stand an. Am Zähler selbst ändert sich nichts.

Ob dein Modell bekannt ist, steht in der [Geräteliste](GERAETE.md). Sicher weißt du es nach einem [Suchlauf](zaehler.md#suchlauf-nach-zählern-neu-in-110) neben dem Zähler.

### Woran erkenne ich, ob mein Zähler funkt?

Oft steht es auf dem Typenschild, zum Beispiel „868 MHz“, „wM-Bus“, „OMS“ oder ein Antennensymbol. Kommt zum Ablesen niemand mehr in die Wohnung, ist das ebenfalls ein gutes Zeichen. Ein Beweis ist beides nicht. Manche Systeme nutzen eigene Funkverfahren oder eine andere Frequenz.

### Wie lange dauert es, bis der erste Wert kommt?

Viele Zähler im C-Modus senden alle 2 bis 8 Minuten. Der QUNDIS Q water 5.5 des Entwicklers meldet sich etwa alle 7,5 Minuten. Nach einer halben Stunde neben dem Zähler solltest du ihn gesehen haben. Zähler im S-Modus senden teils nur alle vier Stunden, und diesen Modus kann wMBusScope noch nicht empfangen.

### Warum finde ich abends oder am Wochenende kaum Geräte?

Viele Zähler funken nicht rund um die Uhr, weil das Batterie spart. Manche senden nur tagsüber, wenn der Ablesedienst unterwegs ist, manche offenbar nur an Werktagen. Ein Nutzer fand an einem Wochenende 7 Geräte und am Montag darauf 64. Starte den [Suchlauf](zaehler.md#suchlauf-nach-zählern-neu-in-110) deshalb an einem Werktag tagsüber noch einmal, bevor du an der Antenne oder am Board zweifelst.

### Wie viele eigene Zähler gehen?

16 auf Boards mit PSRAM *(neu in 1.2.0)*, also Heltec V4, LILYGO T3-S3, T-Beam und Eigenbauten mit PSRAM. Auf den anderen bleibt es bei 8, siehe [Boards](boards.md#was-geht-auf-welchem-board).

### Mein Zähler sendet verschlüsselt. Was nun?

Dann brauchst du den AES-Schlüssel für genau diesen Zähler. Den hat der Messdienst oder der Vermieter. Du trägst ihn einmal beim Zähler ein, danach kommen die Werte. Ohne Schlüssel siehst du nur, dass der Zähler da ist. wMBusScope sucht keine Schlüssel und umgeht keine Verschlüsselung. Welche Verfahren gehen, steht unter [Verschlüsselte Zähler](zaehler.md#verschlüsselte-zähler).

### Gehen auch Wärmemengenzähler und Heizkostenverteiler?

Ja, beide Gerätearten sind dabei. Wärmemengenzähler senden Energie in kWh, je nach Gerät auch Leistung, Durchfluss, Vorlauf- und Rücklauftemperatur. Heizkostenverteiler senden Einheiten ohne physikalisches Maß. Was eine Einheit kostet, ergibt sich erst aus deiner Abrechnung, siehe [Verbrauch und Kosten](verbrauch-und-kosten.md#kosten).

### Kann ich damit meinen Stromzähler oder ein Smart Meter auslesen?

Nur, wenn der Zähler Wireless M-Bus auf 868,95 MHz sendet. Die üblichen digitalen Stromzähler in deutschen Zählerschränken geben ihre Werte über eine Infrarotschnittstelle aus. Dafür brauchst du einen optischen Lesekopf, nicht wMBusScope. In der Geräteliste stehen Stromzähler mit Funk, geprüft sind sie nur mit Testtelegrammen.

### Mein Zähler fehlt in der Liste. Lohnt sich ein Versuch?

Ja. Geräte, die nicht in der Liste stehen, zeigt wMBusScope trotzdem mit Hersteller an, sofern die Kennung bekannt ist. Senden sie Standardtelegramme nach OMS, kommen meist auch die Werte heraus. Über eine Rückmeldung als [Issue](https://github.com/SleXx88/wMBusScope/issues) freue ich mich in beiden Fällen.

## Hardware

### Welches Board soll ich kaufen?

Das Heltec WiFi LoRa 32 V4 in der Ausführung für 868 MHz. Es ist im Dauerbetrieb getestet, hat genug Speicher für alle Funktionen und es gibt ein [Gehäuse](gehaeuse/README.md) dafür. Ebenfalls getestet ist das LILYGO T3 LoRa32 V1.6 / V1.6.1, das auf eine SD-Karte aufzeichnet, aber weniger Arbeitsspeicher hat. Die anderen Boards stehen mit ihrem Stand unter [Boards](boards.md).

### Geht auch ein Board für 433 MHz?

Nein. Die Zähler senden auf 868,95 MHz. Boards mit SX1278 und viele günstige CC1101-Module sind für 433 MHz gebaut und empfangen davon fast nichts.

### Kann ich einen ESP32 mit CC1101 verwenden?

Ja. Für einen ESP32 oder ESP32-S3 mit CC1101, SX1276 oder SX1262 gibt es eine eigene Firmware, die Pins stellst du in der Weboberfläche ein. Mit dem CC1101 ist der Empfang im C-Modus nachgewiesen, im T-Modus noch nicht. Die Verdrahtung steht unter [Eigenbau](eigenbau.md).

### Wie weit reicht der Empfang?

Das hängt von Wänden, Antenne und Zähler ab, eine Zahl in Metern wäre geraten. Wasserzähler sitzen oft in Schächten oder hinter Metall. Stell das Gerät so nah wie möglich an den Zähler und nimm eine ordentliche 868-MHz-Antenne. Wie stark der Empfang ist, zeigt die Weboberfläche für jeden eigenen Zähler.

## Betrieb

### Brauche ich eine Cloud, ein Konto oder eine App?

Nein. Das Gerät läuft allein in deinem Netz und zeigt die Werte im Browser. Internet braucht es nur für die Uhrzeit und das Online-Update. Die Suche nach Updates lässt sich abschalten.

### Geht es auch ohne Home Assistant?

Ja. Weboberfläche, Verbrauch, Kosten und [E-Mail-Berichte](email.md) laufen auf dem Gerät selbst. Wer möchte, bindet es über [MQTT](home-assistant.md), [Modbus TCP](modbus.md) oder die [REST API](schnittstellen.md) an.

### Brauche ich wmbusmeters oder einen SDR-Stick?

Nein. Empfang und Dekodierung passieren auf dem ESP32. wMBusScope kann die Rohtelegramme deiner eigenen Zähler aber zusätzlich per MQTT ausgeben, falls du sie mit einem anderen Programm auswerten willst.

### Stört wMBusScope den Zähler oder die Ablesung?

Nein. Es sendet auf 868 MHz nichts und hört nur mit. Der Messdienst bekommt seine Daten wie bisher.

### Kann ich die Werte für die Abrechnung verwenden?

Sie helfen dir, die Abrechnung zu prüfen. Maßgeblich ist aber immer der geeichte Zähler. wMBusScope ist kein geeichtes Messgerät.

## Recht und Kosten

### Darf ich fremde Zähler mitlesen?

In Deutschland verbietet § 5 TDDDG, Funkübertragungen abzuhören, die nicht für dich bestimmt sind, und ihren Inhalt weiterzugeben. Trag deshalb nur Zähler ein, deren Daten dir zustehen, in der Regel die deiner eigenen Wohnung. Das Gerät speichert Telegramme und Verlauf auch nur für eingetragene Zähler. Das ist keine Rechtsberatung.

### Was kostet wMBusScope?

Nichts. Die Software ist quelloffen unter der [GPL-3.0-or-later](../LICENSE), alle Funktionen sind frei. Bezahlen musst du nur das Board, die Antenne und ein USB-Netzteil.
