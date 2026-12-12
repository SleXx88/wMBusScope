# Einrichtung

[← Übersicht](README.md)

Am einfachsten gibst du das WLAN gleich nach der [Installation](installation.md) auf der Installationsseite ein. Es geht aber auch ohne Rechner über das WLAN des Geräts.

## Ins WLAN bringen

### Fertiges Board mit Display

1. Nach dem Start öffnet das Board ein eigenes WLAN namens `wMBusScope-XXXX`. Das Passwort wird beim ersten Start zufällig erzeugt.
2. Das Display zeigt abwechselnd Logo, WLAN-Namen mit Passwort und einen QR Code. Scannst du den QR Code mit der Handykamera, verbindet sich das Handy von selbst.
3. Im Browser `http://192.168.4.1/` öffnen.
4. Unter „Netzwerk“ dein Heim-WLAN wählen, Passwort eingeben, „Testen und anwenden“.
5. Das Gerät verbindet sich und zeigt seine neue Adresse. Dort innerhalb von fünf Minuten auf „Übernehmen“ klicken. Ohne Bestätigung geht es von selbst zurück zur vorherigen Einstellung.

### Selbst gebautes Gerät

1. Beim ersten Start öffnet das Gerät ein offenes WLAN `wMBusScope-XXXX`. Mit dem Handy verbinden, die Einrichtungsseite erscheint meist von selbst, sonst `http://192.168.4.1/` öffnen.
2. Heim-WLAN wählen und Passwort eingeben. Das vorgeschlagene Passwort für das Geräte-WLAN notieren oder ändern. Du brauchst es nur, wenn das Heim-WLAN einmal ausfällt.
3. Unter „Funkmodul“ den Funkchip wählen, wie angezeigt verdrahten, „Speichern und testen“. Mehr dazu unter [Eigenbau](eigenbau.md).

Das offene WLAN schließt sich nach 15 Minuten und kommt wieder, wenn du das Gerät kurz vom Strom trennst. Wer in diesem Moment in Funkreichweite mithört, könnte das WLAN-Passwort mitlesen. Über USB kann das nicht passieren.

Danach ist das Gerät im Heimnetz unter seiner IP-Adresse oder unter `http://wmbusscope-xxxx.local/` erreichbar.

### Feste IP-Adresse

Unter „Netzwerk“ bei „Adresse beziehen“ „fest eingestellt (statisch)“ wählen und Adresse, Maske, Gateway und DNS eintragen. Auch hier gilt: Erst testen, dann unter der neuen Adresse bestätigen. Wer sich vertippt, landet nach Ablauf der Frist wieder bei der alten Einstellung.

### WLAN gewechselt?

Auf der Installationsseite lässt sich über USB ein neues WLAN eintragen, ohne neu zu flashen. Bei selbst gebauten Geräten kannst du auch die BOOT-Taste 10 bis 30 Sekunden halten. Das setzt nur das Netzwerk zurück, Zähler und Einstellungen bleiben.

### Mesh oder Repeater

Gibt es mehrere Zugangspunkte mit demselben Namen, verbindet sich das Gerät mit dem stärksten. Die WLAN-Suche zeigt sie als eine Zeile, aufklappbar je Zugangspunkt. Während einer Verbindung wechselt das Gerät von sich aus nicht. Unter Netzwerk → „Mesh und Repeater“ lässt sich einschalten, dass es bei dauerhaft schwachem Signal zu einem deutlich stärkeren Zugangspunkt wechselt. Standard ist aus, weil manche Mesh-Systeme Geräte selbst verschieben.

Wenn gar nichts mehr geht: [Netzwerk, Sicherheit und Wiederherstellung](NETWORK_RECOVERY.md).

## Eigenen Zähler eintragen

Unter „Eigene Zähler“ die achtstellige Nummer vom Typenschild eintragen. Oder unter „Geräte in Reichweite“ einen Suchlauf starten (30 Minuten reichen meist), den eigenen Zähler suchen und mit „+ Eigener Zähler“ übernehmen. Der stärkste Empfang steht oben, das ist oft der Zähler, der am nächsten am Gerät hängt.

Viele Wasserzähler senden nur alle paar Minuten, ein QUNDIS Q water 5.5 zum Beispiel etwa alle 7,5 Minuten. Ein paar Minuten ohne Empfang sind also normal.

Sendet der Zähler verschlüsselt, steht das in der Liste. Den Schlüssel trägst du beim Zähler ein, siehe [Zähler](zaehler.md#verschlüsselte-zähler).

## Antenne und Funkprofil

Die Antenne sollte frei stehen und nicht direkt an Metall liegen. Je näher am Zähler, desto besser. Eine ordentliche 868 MHz Antenne bringt oft mehr als jede Einstellung.

Ist das WLAN schwach, hilft ein anderer Aufstellort oder ein Repeater. Beim Heltec V4 ist ab Werk die eingebaute WLAN-Antenne aktiv. Eine externe WLAN-Antenne am U.FL-Anschluss wirkt erst, wenn auf der Platine ein 0-Ω-Widerstand umgelötet ist, siehe [Gehäuse](gehaeuse/README.md#wlan-antenne-nur-mit-umbau).

Als Funkprofil passt fast immer der Standard `C1T1`. „C1T1 breit“ hilft nur beim SX1276 und nur, wenn der eigene Zähler sehr stark ankommt. Bei schwachem Signal wird der Empfang damit schlechter. Wann sich ein Wechsel lohnt und wie man vergleicht, steht in der Hilfe der Weboberfläche unter „Welches Profil?“.

## Als Nächstes

* [Verbrauch und Kosten](verbrauch-und-kosten.md) einrichten
* [Home Assistant](home-assistant.md) anbinden
* [E-Mail-Berichte](email.md) einschalten
* Einstellungen [sichern](sicherung.md)
