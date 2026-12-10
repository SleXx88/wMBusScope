<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/logo/wmbusscope-text.svg">
  <img src="docs/logo/wmbusscope-text-dark.svg" height="72" alt="wMBusScope">
</picture>

# wMBusScope

[![Release](https://img.shields.io/github/v/release/SleXx88/wMBusScope?sort=semver&logo=github&label=Release&color=green)](https://github.com/SleXx88/wMBusScope/releases)
[![Downloads](https://img.shields.io/github/downloads/SleXx88/wMBusScope/total?logo=github&label=Downloads)](https://github.com/SleXx88/wMBusScope/releases)
[![Sterne](https://img.shields.io/github/stars/SleXx88/wMBusScope?logo=github&label=Sterne)](https://github.com/SleXx88/wMBusScope/stargazers)
[![Issues](https://img.shields.io/github/issues/SleXx88/wMBusScope?logo=github&label=Issues)](https://github.com/SleXx88/wMBusScope/issues)
[![Letzter Commit](https://img.shields.io/github/last-commit/SleXx88/wMBusScope?logo=github&label=Letzter%20Commit)](https://github.com/SleXx88/wMBusScope/commits/main)
[![Lizenz](https://img.shields.io/github/license/SleXx88/wMBusScope?label=Lizenz)](LICENSE)
![Plattform](https://img.shields.io/badge/Plattform-ESP32%20868%20MHz-blue)

wMBusScope macht aus einem günstigen ESP32 LoRa Board mit 868 MHz Funkchip oder einem selbst verdrahteten ESP32 mit Funkmodul einen Empfänger für Wireless M-Bus. Das ist der Funkstandard, über den viele Wasserzähler, Wärmemengenzähler, Heizkostenverteiler und Rauchwarnmelder ihre Daten senden. Das Gerät hört passiv mit, erkennt deine eigenen Zähler, dekodiert die Zählerstände und zeigt sie auf dem Display, in einer Weboberfläche und auf Wunsch in Home Assistant an.

Alles läuft lokal auf dem kleinen Board. Es gibt keine Cloud, kein Konto und keine App. Das Board sendet nichts auf 868 MHz, es empfängt nur.

Aktuelle Version: **1.0.0**, die erste stabile Version. Welche Boards auf echter Hardware geprüft sind, steht in der Tabelle unten. Was sich wann geändert hat, steht im [Changelog](CHANGELOG.md).

**[Direkt im Browser installieren](https://slexx88.github.io/wMBusScope/)**, ohne Python und ohne eigenen Build.

![Dashboard der Weboberfläche](docs/screenshots/dashboard.png)

## Warum es dieses Projekt gibt

In vielen Wohnungen hängt ein Funkwasserzähler, den der Messdienst einmal im Jahr abliest. Die Werte funkt der Zähler aber ohnehin alle paar Minuten in die Gegend. Mit wMBusScope kannst du deinen eigenen Verbrauch täglich sehen, Lecks früher bemerken und die Werte in deine Hausautomation übernehmen, ohne am Zähler etwas zu verändern.

Daneben ist wMBusScope ein Diagnosewerkzeug: Wer wissen will, welche Geräte in Reichweite funken, in welchem Modus, wie stark das Signal ist und ob ein Zähler verschlüsselt sendet, bekommt das auf einen Blick angezeigt.

## Was das Gerät kann

Die Tabelle zeigt alle Kernfunktionen auf einen Blick. Die Spalte rechts sagt, ob es sie auf jedem Board gibt. Wo ein Board etwas nicht kann, steht es genauer unter [Was geht auf welchem Board](#was-geht-auf-welchem-board).

| Bereich | Funktion | Boards |
|---|---|---|
| **Empfang** | Wireless M-Bus C1 (Frame A und B) und T1 gleichzeitig auf 868,95 MHz, CRC-Prüfung, Kopfdaten (Hersteller, ID, Version, Gerätetyp), Erkennung der Verschlüsselung | alle |
| | Der Funkempfang hat Vorrang vor allem anderen. WLAN, Weboberfläche, MQTT oder ein langsamer Browser bremsen ihn nicht, Verluste werden gezählt statt verschwiegen | alle |
| **Eigene Zähler** | Bis zu 8 eigene Zähler, eingetragen über die Nummer vom Typenschild oder per Klick aus der Geräteliste. Zählerstand, Empfangsstatistik, Signalstärke, Sendeintervalle, letzte Telegramme mit allen Feldern | alle |
| | Dekodierung nach EN 13757-3 (OMS) und eigene Decoder für QUNDIS Q water, Q heat und Q caloric, Techem MK Radio 3 und 4, Techem FHKV data III, Ei Electronics Ei6500 und Diehl/Sappel IZAR (PRIOS) | alle |
| | AES-128 (OMS Security Mode 5, ELL z. B. von Kamstrup) mit dem Schlüssel vom Messdienst. Der Schlüssel wird nur geschrieben und nie wieder ausgegeben | alle |
| | **Zählerwechsel ohne Bruch:** Jeder eigene Zähler ist eine Messstelle. Nach dem Tausch läuft der Stand fortlaufend weiter (Endstand alt 128,450 m³ + neuer Zähler 2,350 m³ = 130,800 m³), ebenso Tageswerte, Tarif, Kosten und Home Assistant. Dazu Korrektur nach einem Rücksetzen und vom Display abgelesene Referenzstände *(neu, ab der nächsten Version)* | alle; Tageswerte nur mit Aufzeichnung |
| **Verbrauch und Kosten** | Aufzeichnung der eigenen Telegramme mit Tageswerten und Verlauf über Tage, Monate und Jahre, Export als CSV und JSONL | mit SD Karte oder großem Flash |
| | Verbrauch heute, gestern, diese Woche und diesen Monat, auch auf dem Display | mit Aufzeichnung |
| | Kosten je Zähler aus dem eigenen Tarif (Preis, Abwasser, Grundgebühr, Preisänderungen, Abschlag): je Tag und Monat, Vergleich mit Vormonat und Vorjahr, Prognose für das Abrechnungsjahr mit voraussichtlicher Erstattung oder Nachzahlung, auch per MQTT und E-Mail | alle; je Tag und Monat nur mit Aufzeichnung |
| **Geräte in Reichweite** | Liste aller empfangenen Geräte mit Hersteller, Geräteart, Modell, Verschlüsselung, Signalstärke und letzter Sichtung; Katalog mit 1644 Herstellerkennungen und 140 Gerätefamilien. Nur im Arbeitsspeicher, nirgends gespeichert oder weitergegeben | alle (160 oder 1000 Geräte) |
| **Anbindung** | Weboberfläche für PC, Tablet und Handy, komplett auf dem Gerät, ohne externe Dateien | alle |
| | MQTT mit Home Assistant Discovery, Zählerstand mit `total_increasing` für das Energie Dashboard | alle |
| | REST API unter `/api/v1` mit OpenAPI Beschreibung, WebSocket für Live Daten, Kommandozeilenwerkzeug `tools/wmbusscope.py` für USB und Netzwerk | alle |
| | E-Mail Berichte (täglich, wöchentlich, monatlich) mit Verbrauch und Kosten, Warnungen z. B. bei Dauerverbrauch oder ausbleibendem Empfang | alle; verschlüsselt (TLS) nicht auf jedem Board |
| **Am Gerät** | OLED Display mit wählbaren Seiten (Übersicht, Zählerstände, Verbrauch, 7 Tage Diagramm, Funk, Netzwerk, System); bei der Einrichtung WLAN Name, Passwort und QR Code | alle mit Display (T-Beam: gesteckt oder ohne) |
| | Status LED: blitzt bei jedem Telegramm eines eigenen Zählers, Blinkmuster bei Problemen; Taste zum Blättern | Boards mit LED bzw. Taste |
| | Akkuwerte (Spannung, beim T-Beam auch Ladestatus) | T3 V1.x, T3-S3, Heltec V4, T-Beam |
| **Netzwerk und Betrieb** | WLAN als Client, Access Point oder beides, DHCP oder feste IPv4. Neue Einstellungen werden getestet und müssen bestätigt werden, sonst kehrt das Gerät zur letzten funktionierenden zurück | alle |
| | Firmware-Update über die Weboberfläche mit Prüfung der Datei und Rückkehr zur alten Version, falls die neue nicht sauber startet | alle |
| | Online-Update: sucht neue Versionen, Installation per Klick, aus Home Assistant oder nachts automatisch | Boards mit PSRAM; sonst über den Browser |
| | Sicherung aller Einstellungen als Datei, auf Wunsch verschlüsselt mit Schlüsseln und Passwörtern und mit Verbrauchshistorie; Wiederherstellung auch auf einem anderen Board *(neu, ab der nächsten Version)* | alle; Historie nur mit Aufzeichnung |
| | Wiederherstellung über USB, abgesicherter Modus nach wiederholten Abstürzen, Watchdog bleibt aktiv | alle |

## Was es nicht kann

* Es sendet nicht. Zähler lassen sich damit weder auslesen noch umstellen, und das ist Absicht.
* Verschlüsselte Zähler bleiben ohne den passenden Schlüssel verschlüsselt. Es gibt keine Schlüsselsuche und keinen Umweg.
* Der Modus S1 (868,30 MHz) ist noch nicht eingebaut.
* Es ist kein geeichtes Messgerät. Für die Abrechnung zählt weiterhin der Zähler selbst.

## Unterstützte Hardware

Es gibt zwei Wege: ein fertiges Board aus den Tabellen oder ein [selbst gebautes Gerät](#selbst-gebaute-geräte) aus ESP32 und Funkmodul.

Alle fertigen Boards haben das gleiche 0,96 Zoll OLED (SSD1306, 128 × 64 Pixel) und einen Funkchip für 868 MHz. Für jedes Board gibt es eine eigene Firmware. Die Spalte Umgebung brauchst du nur, wenn du selbst baust. Welche Datei im Release zu welchem Board gehört, steht dort in `FLASHEN.txt`.

Getestet und im Alltag in Betrieb:

| Board | Funkchip | Umgebung | Stand |
|---|---|---|---|
| LILYGO T3 LoRa32 V1.6 / V1.6.1 | SX1276 | `t3_v1_6_sx1276` | im Dauerbetrieb, Empfang eigener Zähler nachgewiesen |
| Heltec WiFi LoRa 32 V4 (V4.3 mit KCT8103L) | SX1262 | `heltec_v4_sx1262` | im Dauerbetrieb, Empfang eigener Zähler nachgewiesen |
| Heltec WiFi LoRa 32 V4 (V4.2 mit GC1109) | SX1262 | `heltec_v4_sx1262` | auf Hardware getestet, empfängt eigene Zähler |

Sollten laufen, der Empfang ist aber mangels Hardware nicht getestet. Die Pinbelegungen stammen aus den Unterlagen der Hersteller und sind mit einer zweiten Quelle abgeglichen:

| Board | Funkchip | Umgebung | Hinweis |
|---|---|---|---|
| LILYGO T3 V1.6.1 mit TCXO | SX1276 | `t3_v1_6_tcxo_sx1276` | nur für die TCXO Ausführung, sonst das normale T3 V1.6 Profil |
| LILYGO T3 V1.3 | SX1276 | `t3_v1_3_sx1276` | kein SD Slot |
| LILYGO T3-S3 V1.x | SX1262 | `t3_s3_sx1262` | ESP32-S3 mit PSRAM und SD Slot |
| LILYGO T3-S3 V1.x | SX1276 | `t3_s3_sx1276` | ESP32-S3 mit PSRAM und SD Slot |
| TTGO LoRa32 V1.0 | SX1276 | `ttgo_lora32_v1_0_sx1276` | kein SD Slot |
| TTGO LoRa32 V2.0 | SX1276 | `ttgo_lora32_v2_0_sx1276` | mit SD Slot; startet auf echter Hardware (Funkchip, Display, WLAN, USB), Empfang und SD Karte noch nicht geprüft |
| Heltec WiFi LoRa 32 V3 / V3.1 / V3.2 | SX1262 | `heltec_v3_sx1262` | wie der V4, aber ohne Empfangsverstärker, Aufzeichnung im Flash |
| Heltec WiFi LoRa 32 V2 / V2.1 | SX1276 | `heltec_v2_sx1276` | Aufzeichnung im Flash |
| Heltec WiFi LoRa 32 V1 | SX1276 | `heltec_v1_sx1276` | 4 MB Flash, kein Verlauf |
| LILYGO T-Beam V1.0 / V1.1 / V1.2 | SX1276 | `tbeam_sx1276` | Akkuwerte über den Ladechip, GPS wird abgeschaltet, Display optional, kein SD Slot |
| LILYGO T-Beam V1.x | SX1262 | `tbeam_sx1262` | wie oben |

Wer eines davon ausprobiert, hilft dem Projekt sehr mit einer kurzen Rückmeldung als Issue: Startet es, zeigt das Display etwas, kommen Telegramme an?

Wichtig ist die 868 MHz Ausführung. Boards mit SX1278 (433 MHz) oder reine 2,4 GHz Varianten funktionieren nicht. Kein Profil haben Boards mit anderem oder ohne Display, etwa der Heltec Wireless Stick oder der T-Beam Supreme.

Ein paar Unterschiede aus der Praxis:

* **T3 V1.6** hat einen SD Kartenslot, aber keinen PSRAM. Der Arbeitsspeicher ist knapp, deshalb geht dort kein verschlüsselter Mailversand (TLS).
* **Heltec V4** hat mehr Speicher (PSRAM, 16 MB Flash) und einen besseren Empfänger, aber keinen SD Slot. Aufgezeichnet wird dort im internen Flash, der Platz reicht für einige Wochen. Mit der kleinen mitgelieferten Antenne empfängt er spürbar weniger als mit einer ordentlichen 868 MHz Antenne.
* **Heltec V2 und V3** zeichnen ebenfalls im internen Flash auf, mit 8 MB ist dort etwa halb so viel Platz wie beim V4.
* **T-Beam** hat einen Ladechip. Er liefert Akkuspannung, Ladestatus und USB-Spannung, je nach Version auch Strom oder Ladestand in Prozent. Das Display ist beim T-Beam nur gesteckt oder fehlt ganz. Die Pins hat ein Nutzer auf einem T22 V1.1 mit eigenem Build bestätigt, das fertige Profil ist noch nicht auf Hardware getestet.
* **Akku:** T3 V1.x, T3-S3 und Heltec V4 messen die Akkuspannung über einen Spannungsteiler, ohne Prozentangabe. Zu sehen ist sie auf dem Dashboard, unter System und auf der Displayseite „Akku“, per MQTT auch in Home Assistant.

### Was geht auf welchem Board

**Auf jedem Board:** Funkempfang C1 und T1, Dekodierung und AES-Entschlüsselung, eigene Zähler mit Zählerwechsel, Geräte in Reichweite, Weboberfläche, REST API, WebSocket und Kommandozeilenwerkzeug, MQTT mit Home Assistant, E-Mail an einen Server im eigenen Netz, Kosten aus dem Tarif, Netzwerk mit Test und Rückfall, Update per Datei und die Sicherung der Einstellungen.

**Je nach Board:** Unterschiede machen Arbeitsspeicher (PSRAM), Flash, SD Slot und die Bauteile auf der Platine. Reicht der Speicher eines Boards für eine Funktion nicht, fällt nur diese Funktion weg, nicht das Board.

| Board | Prozessor und Speicher | Aufzeichnung (Verbrauch und Kosten je Tag, Verlauf) | E-Mail verschlüsselt (TLS) | Online-Update durch das Gerät | Akkuwerte | Geräte / Telegramme im RAM |
|---|---|---|---|---|---|---|
| Heltec V4 | ESP32-S3, 2 MB PSRAM, 16 MB Flash | ✓ im internen Flash | ✓ | ✓ | ✓ Spannung | 1000 / 500 |
| LILYGO T3-S3 (SX1262, SX1276) | ESP32-S3, 2 MB PSRAM, 4 MB Flash, SD Slot | ✓ auf SD Karte | ✓ | ✓ | ✓ Spannung | 1000 / 500 |
| LILYGO T-Beam (SX1276, SX1262) | ESP32, 8 MB PSRAM, 4 MB Flash | – | ✓ | ✓ | ✓ über den Ladechip | 1000 / 500 |
| Heltec V3 | ESP32-S3, kein PSRAM, 8 MB Flash | ✓ im internen Flash | je nach freiem RAM¹ | je nach freiem RAM¹ | – | 160 / 24 |
| Heltec V2 | ESP32, kein PSRAM, 8 MB Flash | ✓ im internen Flash | –¹ | über den Browser² | – | 160 / 24 |
| LILYGO T3 V1.6 / V1.6.1 (auch TCXO) | ESP32, kein PSRAM, 4 MB Flash, SD Slot | ✓ auf SD Karte | –¹ | über den Browser² | ✓ Spannung | 160 / 24 |
| TTGO LoRa32 V2.0 | ESP32, kein PSRAM, 4 MB Flash, SD Slot | ✓ auf SD Karte | –¹ | über den Browser² | – | 160 / 24 |
| LILYGO T3 V1.3 | ESP32, kein PSRAM, 4 MB Flash | – | –¹ | über den Browser² | ✓ Spannung | 160 / 24 |
| TTGO LoRa32 V1.0, Heltec V1 | ESP32, kein PSRAM, 4 MB Flash | – | –¹ | über den Browser² | – | 160 / 24 |
| Selbst gebaut mit ESP32-S3 | je nach Modul | ✓ mit SD Karte oder 8 MB Flash | mit PSRAM ✓, sonst je nach freiem RAM¹ | mit PSRAM ✓, sonst je nach freiem RAM¹ | – | mit PSRAM 1000 / 500, sonst 160 / 24 |
| Selbst gebaut mit ESP32 | je nach Modul | ✓ mit SD Karte oder 8 MB Flash | –³ | über den Browser² | – | mit PSRAM 1000 / 500, sonst 160 / 24 |

✓ = vorhanden, – = nicht vorhanden

¹ Das Gerät prüft beim Start, ob genug Arbeitsspeicher frei ist (TLS braucht rund 60 KB). Auf Boards mit klassischem ESP32 ohne PSRAM reicht es nicht. Was das eigene Board kann, steht in der Weboberfläche unter System → Diagnose → „Funktionen dieser Firmware“, jeweils mit Grund.
² Das Gerät sucht keine neue Version selbst. Die Weboberfläche fragt die Installationsseite über deinen Browser und spielt die Datei dann auf.
³ Die Firmware für selbst gebaute Geräte mit klassischem ESP32 enthält kein TLS, weil ihr Programmbereich (1,81 MB) dafür nicht mehr reicht und sich per Update nicht vergrößern lässt. E-Mail geht dort nur unverschlüsselt an einen Mailserver oder Relay im eigenen Netz.

Ohne Aufzeichnung gibt es keinen Verbrauch je Tag und Monat, bei den Kosten nur Preis und Abrechnungsjahr aus dem Zählerstand zu Beginn, und eine Sicherung enthält keine Verbrauchshistorie. Zählerwechsel funktionieren auch ohne Aufzeichnung, nur gibt es dann keine Tageswerte, die weiterlaufen. Neue Funktionen, die für kleine Boards zu viel Speicher brauchen, werden dort abgeschaltet und in dieser Tabelle ergänzt.

### Selbst gebaute Geräte

Du kannst auch einen normalen ESP32 oder ESP32-S3 ab 4 MB Flash mit einem Funkmodul verdrahten. Funkchip und Pins stellst du nach dem Flashen in der Weboberfläche unter „Funkmodul“ ein, selbst bauen musst du nichts. Das Gerät prüft die Verdrahtung und sagt dir, welche Leitung nicht stimmt. Display, Taste, LED und SD Karte sind möglich, aber nicht nötig.

| Funkchip | Stand |
|---|---|
| SX1276 | Empfang eigener Zähler nachgewiesen (mit dem Funkchip eines T3 V1.6) |
| SX1262 | Empfang eigener Zähler nachgewiesen (mit dem Funkchip eines Heltec V4) |
| CC1101 | Empfang eigener Zähler nachgewiesen (Modul an einem ESP32, C1). Die Firmware gleicht eine Frequenzabweichung des Moduls selbst aus. T1 noch nicht nachgewiesen |

Worauf es ankommt:

* Das Funkmodul muss für **868 MHz** gebaut sein. Viele günstige CC1101 Module sind für 433 MHz. Die bestehen den Test des Geräts ebenfalls, empfangen aber fast nichts.
* Funkmodule vertragen nur 3,3 V. 5 V zerstören sie.
* ESP32-C3, ESP32-S2 und ESP8266 gehen nicht.

Vorschläge für die Verdrahtung stehen in der Weboberfläche und in [docs/HARDWARE.md](docs/HARDWARE.md#eigenbau). Wer einen CC1101 hat und Rückmeldung zu seinem Modul geben möchte, findet eine Anleitung in [docs/TEST_CC1101.md](docs/TEST_CC1101.md).

Pinbelegungen und Details zu allen Boards stehen in [docs/HARDWARE.md](docs/HARDWARE.md).

## Unterstützte Zähler

<!-- geraeteliste:start -->
wMBusScope erkennt 140 Gerätefamilien und liest bei 123 davon die Werte aus. Mit einem echten Gerät geprüft ist bisher nur der QUNDIS Q water 5.5. 72 weitere Familien liefern bei den öffentlichen Testtelegrammen von wmbusmeters dieselben Werte, der Rest ist im Funkbetrieb ungetestet.

| Geräteart | Familien | davon mit Werten | Beispiele |
|---|---|---|---|
| Wasserzähler | 51 | 43 | QUNDIS Q water 5.5, Techem MK Radio 3 und 4, Diehl Hydrus, Sensus iPERL, Kamstrup Multical 21 |
| Wärme und Kältezähler | 25 | 22 | QUNDIS Q heat 5.5, Kamstrup Multical, Diehl Sharky, Landis+Gyr Ultraheat, Zenner C5-ISF |
| Heizkostenverteiler | 20 | 15 | QUNDIS Q caloric, Techem FHKV data III und IV, Engelmann HCA e2, Sontex 868 |
| Rauchwarnmelder | 5 | 4 | Ei Electronics Ei6500, QUNDIS Q smoke, Hager, Lansen |
| Stromzähler | 19 | 19 | EMH eHZ-P, Apator Amiplus, Kamstrup Omnipower, ABB B23 |
| Gaszähler | 6 | 6 | Elster BK-G, Itron Cyble, Diehl Aerius, GWF |
| Sensoren und Sonstiges | 14 | 14 | Elvaco und Lansen Raumsensoren, Impulszähler, Tür und Fensterkontakte |

Die vollständige Liste mit dem Prüfstand jedes Geräts steht in [docs/GERAETE.md](docs/GERAETE.md).
<!-- geraeteliste:end -->

Auch Geräte, die nicht in der Liste stehen, zeigt wMBusScope mit Hersteller an. Senden sie Standardtelegramme nach OMS, kommen meist auch die Werte heraus.

## Bilder

| | |
|---|---|
| ![Eigene Zähler](docs/screenshots/eigene-zaehler.png) | ![Verbrauch](docs/screenshots/verlauf.png) |
| Eigene Zähler mit Stand, Monatswert und Zählerstatus | Verbrauch aus den aufgezeichneten Tageswerten |
| ![Kosten](docs/screenshots/kosten.png) | ![Firmware-Update](docs/screenshots/firmware-update.png) |
| Kosten je Zähler mit eigenem Tarif, Abrechnungsjahr und Prognose | Firmware-Update aus einer Datei oder online |
| ![Geräte in Reichweite](docs/screenshots/geraete-in-reichweite.png) | ![Live-Telegramme](docs/screenshots/live-telegramme.png) |
| Geräte in Reichweite mit Erkennung und Verschlüsselungsstatus | Empfangene Telegramme der eigenen Zähler |
| ![Empfangsanalyse](docs/screenshots/analyse.png) | ![Funk](docs/screenshots/funk.png) |
| Empfangsstatistik und Signalverlauf | Funkprofile und Empfängereinstellungen |
| ![Netzwerk](docs/screenshots/netzwerk.png) | ![MQTT und Home Assistant](docs/screenshots/mqtt.png) |
| Netzwerk mit DHCP oder fester Adresse, Mesh und Repeater | MQTT und Home Assistant |
| ![Display und LED](docs/screenshots/display.png) | ![System](docs/screenshots/system.png) |
| Einstellungen für Display und LED | System mit Übersicht, Diagnose und Protokoll |
| ![Kompatibilität](docs/screenshots/kompatibilitaet.png) | ![Funkmodul](docs/screenshots/funkmodul.png) |
| Erkannte Gerätefamilien und Stand der Decoder | Funkmodul anschließen beim selbst gebauten Gerät, hier mit CC1101 |
| ![Hilfe: Welches Profil?](docs/screenshots/hilfe-profil.png) | |
| Hilfe zur Wahl des Funkprofils je Funkchip | |

<p>
  <img src="docs/screenshots/handy-dashboard.png" width="260" alt="Dashboard auf dem Handy">
  <img src="docs/screenshots/handy-zaehler.png" width="260" alt="Eigene Zähler auf dem Handy">
  <img src="docs/screenshots/handy-kosten.png" width="260" alt="Kosten auf dem Handy">
</p>

Zählernummern, Adressen und Netzwerknamen sind in den Bildern unkenntlich gemacht.

## Loslegen

### Was du brauchst

* Eines der Boards aus der Tabelle oben oder einen ESP32 mit Funkmodul, dazu eine 868 MHz Antenne
* Ein USB Kabel, das auch Daten überträgt
* Einen Rechner mit aktuellem Chrome oder Edge. Firefox ab Version 151 sollte auch gehen, ist von uns aber noch nicht getestet.

### Im Browser installieren

1. Board per USB anschließen und die [Installationsseite](https://slexx88.github.io/wMBusScope/) öffnen.
2. Hardware auswählen und auf „Verbinden“ klicken.
3. „Install wMBusScope“ wählen. Das Schreiben dauert ein paar Minuten.
4. Danach fragt die Seite nach deinem WLAN. Ist das Gerät verbunden, führt „Visit Device“ zur Weboberfläche.

Updates gehen genauso, deine Einstellungen und Zähler bleiben dabei erhalten. Die Seite erklärt auch, was zu tun ist, wenn der Rechner das Board nicht findet.

Mit Safari sowie auf iPhone und iPad geht die Installation nicht. Auf Android soll sie mit aktuellem Chrome möglich sein, das haben wir nicht getestet. Für die Weboberfläche des fertigen Geräts gilt das alles nicht, die läuft auch auf dem Handy.

### Update über die Weboberfläche

Ab 1.0.0 geht ein Update auch ohne USB: Unter **Firmware-Update** (Menü System) die Datei `…-firmware.bin` für dein Board aus den [Releases](https://github.com/SleXx88/wMBusScope/releases) wählen und installieren. Die Seite prüft vorher, ob die Datei passt. Der Funkempfang ruht dabei etwa eine Minute, danach startet das Gerät neu. Startet die neue Version nicht sauber, kehrt das Gerät von selbst zur vorherigen zurück. Mit dem Kommandozeilenwerkzeug geht es auch:
```
python tools/wmbusscope.py update --host 192.168.x.y --file wmbusscope-<version>-heltec-v4-firmware.bin
```
Die Datei wird nicht auf eine Signatur geprüft. Nimm deshalb nur Dateien aus den Releases oder eigene Builds. Wer noch eine Beta bis 1.0.0-beta.6 hat, aktualisiert einmal über die [Installationsseite](https://slexx88.github.io/wMBusScope/), danach geht es ohne Kabel.

### Online-Update

Ab 1.0.0 sucht das Gerät alle 12 Stunden selbst nach einer neuen Version. Es fragt dazu die Datei `update.json` auf der [Installationsseite](https://slexx88.github.io/wMBusScope/) ab. Eine neue Version erscheint unter **Firmware-Update**, auf der Systemseite des Displays und in Home Assistant als Update-Entität „Firmware“. Installiert wird sie mit einem Klick, in der Weboberfläche oder in Home Assistant. Wer möchte, lässt das Gerät neue Versionen zu einer festen Stunde in der Nacht selbst installieren. Das passiert nur mit gültiger Uhrzeit und nie mit einer Version, die schon einmal zurückgenommen wurde.

* Der Download läuft über HTTPS mit Prüfung des Zertifikats. Das Gerät vergleicht Größe und SHA-256 mit `update.json` und prüft danach dasselbe wie beim Update aus einer Datei.
* Eine Signatur gibt es auch hier nicht. Wer das GitHub-Konto übernähme, könnte eine eigene Firmware verteilen.
* „Auch Beta-Versionen“ bietet zusätzlich Vorabversionen an. Ab 1.0.0 ist das ausgeschaltet; wer vorher eine Beta hatte und die Einstellung gespeichert hat, behält seine Wahl.
* Die Suche lässt sich ausschalten. Ohne Internetzugang läuft alles andere normal weiter. Bei jeder Suche sieht GitHub die IP-Adresse deines Internetanschlusses.
* Für HTTPS braucht das Gerät rund 64 KB freien Arbeitsspeicher. Boards mit klassischem ESP32 ohne PSRAM haben das oft nicht. Dann suchen und laden nicht das Gerät, sondern dein Browser („Über diesen Browser suchen“). Das geht auch, wenn das Gerät selbst keinen Internetzugang hat. Automatik und Anzeige in Home Assistant gibt es auf diesem Weg nicht.

```
python tools/wmbusscope.py update --host 192.168.x.y --check
python tools/wmbusscope.py update --host 192.168.x.y --online
python tools/wmbusscope.py update --host 192.168.x.y --set '{"auto_install":true,"auto_hour":3}'
```

### Von Hand flashen

Wer die Seite nicht nutzen kann oder will, nimmt die Dateien aus den [Releases](https://github.com/SleXx88/wMBusScope/releases). Für jedes Board gibt es zwei, für selbst gebaute Geräte heißen sie `eigenbau-esp32` und `eigenbau-esp32s3`. Die Weboberfläche steckt seit 1.0.0 in der Firmware:

| Datei | Adresse | Wofür |
|---|---|---|
| `…-komplett.bin` | `0x0` | Erstinstallation, setzt alle Einstellungen zurück |
| `…-firmware.bin` | `0x10000` | Update über USB oder die Weboberfläche, Einstellungen und Zähler bleiben erhalten |

Geflasht wird mit esptool (`python -m pip install esptool`). Die genauen Befehle je Board stehen in der Datei `FLASHEN.txt` im Release, für den Heltec V4 sieht die Erstinstallation zum Beispiel so aus:
```
python -m esptool --chip esp32s3 --baud 921600 write_flash 0x0 wmbusscope-<version>-heltec-v4-komplett.bin
```
Für ein Update über USB vorher den Bereich `0xe000` löschen (`erase_region 0xe000 0x2000`), sonst startet ein Gerät, das schon einmal über die Weboberfläche aktualisiert wurde, weiter die alte Firmware. `FLASHEN.txt` enthält beide Befehle.

### Selbst bauen

Dafür brauchst du [PlatformIO](https://platformio.org/) (als VS Code Erweiterung oder als Kommandozeile) und Python 3 mit `pyserial` und `pyyaml`:
```
python -m pip install pyserial pyyaml
```

Repository holen:
```
git clone https://github.com/SleXx88/wMBusScope.git
cd wMBusScope
```

Unter Linux heißt der Port `/dev/ttyUSB0`, `/dev/ttyUSB1` usw. statt `COMx`. Bricht der Build beim Erzeugen von `bootloader.bin` mit `No module named 'intelhex'` ab, fehlt dem Python von PlatformIO dieses Modul: `~/.platformio/penv/bin/python -m pip install intelhex`.

Den richtigen COM Port findest du mit:
```
python tools/wmbusscope.py ports
```

Dann Firmware bauen und flashen, hier für den Heltec V4 an COM8 (für den T3 V1.6 heißt die Umgebung `t3_v1_6_sx1276`):
```
pio run -e heltec_v4_sx1262 -t upload --upload-port COM8
```

Die Weboberfläche wird dabei automatisch aus `web/` gebaut und in die Firmware gelegt, ein eigener Schritt dafür entfällt.

Die Namen aller Umgebungen stehen in der Tabelle unter [Unterstützte Hardware](#unterstützte-hardware). Für selbst gebaute Geräte sind es `custom_esp32` und `custom_esp32s3`.

### Erste Einrichtung

Am einfachsten gibst du das WLAN gleich nach der Installation auf der Installationsseite ein. Es geht auch ohne Rechner über das WLAN des Geräts.

**Fertiges Board mit Display:**

1. Nach dem Start öffnet das Board ein eigenes WLAN namens `wMBusScope-XXXX`. Das Passwort wird beim ersten Start zufällig erzeugt.
2. Das Display zeigt abwechselnd das Logo, den WLAN Namen mit Passwort und einen QR Code. Den QR Code mit der Handykamera scannen, dann verbindet sich das Handy von selbst.
3. Im Browser `http://192.168.4.1/` öffnen.
4. Unter „Netzwerk“ dein Heim-WLAN auswählen, Passwort eingeben und „Testen und anwenden“ klicken.
5. Das Gerät verbindet sich und zeigt seine neue Adresse an. Unter dieser Adresse innerhalb von fünf Minuten auf „Übernehmen“ klicken. Ohne Bestätigung geht es automatisch zurück zur vorherigen Einstellung.

**Selbst gebautes Gerät:**

1. Beim ersten Start öffnet das Gerät ein offenes WLAN namens `wMBusScope-XXXX`. Mit dem Handy verbinden, die Einrichtungsseite erscheint meist von selbst. Sonst `http://192.168.4.1/` öffnen.
2. Heim-WLAN auswählen und Passwort eingeben. Das vorgeschlagene Passwort für das Geräte-WLAN notieren oder ändern, du brauchst es nur, wenn das Heim-WLAN einmal ausfällt.
3. In der Weboberfläche unter „Funkmodul“ den Funkchip wählen, wie angezeigt verdrahten und auf „Speichern und testen“ klicken.

Das offene WLAN schließt sich nach 15 Minuten und kommt wieder, wenn du das Gerät kurz vom Strom trennst. Wer in diesem Moment in Funkreichweite mithört, könnte das WLAN Passwort mitlesen. Über USB passiert das nicht.

Danach ist das Gerät im Heimnetz unter seiner IP Adresse oder unter `http://wmbusscope-xxxx.local/` erreichbar.

**WLAN gewechselt?** Auf der Installationsseite lässt sich über USB ein neues WLAN eintragen, ohne neu zu flashen. Bei selbst gebauten Geräten kannst du auch die BOOT Taste 10 bis 30 Sekunden halten. Das setzt nur das Netzwerk zurück.

**Mesh oder Repeater?** Gibt es mehrere Zugangspunkte mit demselben Namen, verbindet sich das Gerät mit dem stärksten. Die WLAN-Suche zeigt sie als eine Zeile, aufklappbar je Zugangspunkt. Während einer Verbindung wechselt das Gerät von sich aus nicht. Unter Netzwerk > „Mesh und Repeater“ lässt sich einschalten, dass es bei dauerhaft schwachem Signal zu einem deutlich stärkeren Zugangspunkt wechselt. Das ist standardmäßig aus, weil manche Mesh-Systeme Geräte selbst verschieben.

### Eigenen Zähler eintragen

Unter „Eigene Zähler“ die Zählernummer vom Typenschild eintragen. Alternativ unter „Geräte in Reichweite“ den eigenen Zähler suchen und mit „+ Eigener Zähler“ übernehmen. Viele Wasserzähler senden nur alle paar Minuten, ein QUNDIS Q water 5.5 zum Beispiel etwa alle 7,5 Minuten. Ein paar Minuten ohne Empfang sind also kein Grund zur Sorge.

Wird der Zähler später getauscht, unter „Eigene Zähler“ → „Wechsel“ die Nummer des neuen Zählers, das Datum, den Endstand des alten und den Anfangsstand des neuen Zählers eintragen. Der Eintrag bleibt dieselbe Messstelle: Der Stand läuft fortlaufend weiter (Endstand alt minus Anfangsstand neu kommt auf jeden neuen Wert), Tageswerte, Tarif, Kosten, MQTT-Themen und Home-Assistant-Entitäten bleiben. Dort lassen sich auch vom Display abgelesene Referenzstände festhalten, etwa für die Abrechnung.

Die Antenne sollte möglichst frei stehen und nicht direkt an Metall liegen. Je näher am Zähler, desto besser.

Als Funkprofil passt fast immer der Standard `C1T1`. „C1T1 breit“ hilft nur beim SX1276 und nur, wenn der eigene Zähler sehr stark ankommt. Bei schwachem Signal wird der Empfang damit schlechter. Wann sich ein Wechsel lohnt und wie man vergleicht, steht in der Hilfe unter „Welches Profil?“.

Mehr zur Einrichtung und zur Wiederherstellung, falls etwas schiefgeht: [docs/NETWORK_RECOVERY.md](docs/NETWORK_RECOVERY.md).

### Einstellungen sichern und auf ein anderes Board umziehen

Unter System → Sicherung lädt „Sicherung herunterladen“ alle Einstellungen als Datei: eigene Zähler mit Bezeichnungen, Zählerwechseln und Referenzablesungen, Tarife und Abrechnungszeiträume, WLAN und IP-Adresse, MQTT, E-Mail, Display und LED, Funkprofil, Aufzeichnung und die Pins des Boards. Die Verbrauchshistorie kann dazukommen.

* **Ohne Passphrase** enthält die Datei keine AES-Schlüssel und keine Passwörter.
* **Mit Passphrase** (mindestens 8 Zeichen) ist die Datei verschlüsselt (AES-256) und enthält auch Schlüssel und Passwörter. Die Passphrase wird nirgends gespeichert. Ohne sie ist die Datei nicht mehr zu öffnen.

Zum Wiederherstellen die Datei auf dem neuen Gerät unter System → Sicherung auswählen. Das Gerät prüft sie zuerst vollständig und zeigt, was drinsteht; danach wählst du die Bereiche aus. Auf einem anderen Board (zum Beispiel T3 → Heltec V4) werden alle allgemeinen Einstellungen übernommen, die Pins bleiben wie auf dem neuen Board. Netzwerkänderungen werden zuletzt angewendet und wie gewohnt getestet und bestätigt.

```
python tools/wmbusscope.py backup export --host 192.168.x.y --encrypt --history
python tools/wmbusscope.py backup inspect wmbusscope-backup-….jsonl.enc --host 192.168.x.y
python tools/wmbusscope.py backup restore wmbusscope-backup-….jsonl.enc --sections meters,costs,mqtt,mail,display,radio,system,network --host 192.168.x.y
```

Die Passphrase fragt das Werkzeug verdeckt ab oder liest sie aus der Umgebungsvariable `WMBUSSCOPE_BACKUP_PASSPHRASE`, nie aus der Kommandozeile. `backup decrypt DATEI --output klar.jsonl` entschlüsselt eine Sicherung am PC (braucht `pip install cryptography`).

## Home Assistant

1. In der Weboberfläche unter „MQTT / Home Assistant“ Broker, Port, Benutzer und Passwort eintragen, „Verbindung testen“ und dann „Speichern und verbinden“.
2. In Home Assistant muss die MQTT Integration mit demselben Broker verbunden sein. Das Gerät wMBusScope und je eigenem Zähler ein weiteres Gerät erscheinen dann von selbst, sobald der Zähler nach dem Start sein erstes Telegramm geschickt hat.
3. Der Zählerstand kommt in m³ als `total_increasing` und lässt sich im Energie Dashboard als Wasserzähler eintragen. Tages und Monatsverbrauch bekommst du über den Helfer „Verbrauchszähler“ (Utility Meter).

4. Ist unter „Kosten“ ein Tarif eingetragen, kommen je Zähler Preis, Kosten heute, Monat, Vormonat, Ø pro Tag, Kosten im Abrechnungsjahr, Prognose und voraussichtliche Erstattung (+) oder Nachzahlung (−) dazu. Die Entität „Preis“ (zum Beispiel EUR/m³) lässt sich im Energie Dashboard als Preis eintragen. Die Werte rechnet das Gerät höchstens alle 5 Minuten neu, es sind dieselben wie auf der Seite „Kosten“ und in den E-Mail-Berichten.

Neben dem Zählerstand gibt es Signalstärke, letzten Empfang, Empfangszähler und den Onlinezustand. Beim Gerät selbst zeigt die Entität „Firmware“ an, ob es eine neue Version gibt, und installiert sie auf Knopfdruck (siehe Online-Update). Bei einem Decoderfehler meldet das Gerät den Fehler, statt eine Null zu schicken. Über MQTT gehen nur eigene Zähler, nie Geräte aus der Nachbarschaft. MQTT läuft ohne TLS und ist deshalb für das lokale Netz gedacht.

## Verschlüsselte Zähler

Viele Zähler senden verschlüsselt (OMS Security Mode 5). In der Weboberfläche steht das dann als „verschlüsselt, Schlüssel fehlt“ da. Den Schlüssel für deinen eigenen Zähler bekommst du beim Messdienst oder beim Vermieter. Eingetragen wird er unter „Eigene Zähler“ bei „Bearbeiten“ oder über USB:
```
python tools/wmbusscope.py --port COM8 meters key-set <Zählernummer>
```
Das Werkzeug fragt den Schlüssel verdeckt ab, er landet also nicht in der Kommandozeile oder im Verlauf. Abgelegt wird er im NVS Speicher des ESP32. Der ist nicht verschlüsselt, wer das Board in die Hand bekommt, kann ihn auslesen.

**Diehl/Sappel IZAR** verschleiert seine Werte nach einem eigenen Verfahren (PRIOS), einen Schlüssel braucht es dafür nicht. wMBusScope liest diese Werte nur für Zähler, die du selbst unter „Eigene Zähler“ eingetragen hast. Fremde IZAR-Zähler stehen in der Geräteliste als „herstellereigen verschlüsselt“ und ohne Werte.

## Schnittstellen

**REST API.** Alle Funktionen der Weboberfläche gibt es auch als API unter `/api/v1`. Die Beschreibung liegt als [docs/openapi.yaml](docs/openapi.yaml) im Repository und auf dem Gerät unter `/api/v1/openapi.json`. Live Daten kommen über den WebSocket `/ws/live`.

**Kommandozeile.** `tools/wmbusscope.py` spricht das Gerät über USB oder über das Netzwerk an. Ein paar Beispiele:
```
python tools/wmbusscope.py --host 192.168.1.50 status
python tools/wmbusscope.py --host 192.168.1.50 meters list
python tools/wmbusscope.py --host 192.168.1.50 devices --medium water
python tools/wmbusscope.py --host 192.168.1.50 telegrams --limit 10
python tools/wmbusscope.py --port COM8 capture --duration 1800 --output captures/messung.jsonl
python tools/wmbusscope.py analyze captures/messung.jsonl
```
`python tools/wmbusscope.py --help` zeigt alle Befehle.

**Zugriffsschutz.** Weboberfläche und API haben keine Anmeldung. Wer in deinem Heimnetz ist, kann das Gerät bedienen, auch das WLAN ändern oder es neu starten. Gespeicherte Passwörter und Schlüssel gibt das Gerät über das Netzwerk nicht heraus. Es spricht nur HTTP ohne Verschlüsselung. Es gehört deshalb ins vertrauenswürdige lokale Netz und nicht per Portfreigabe ins Internet.

## Datenschutz

Funkzähler in Mehrfamilienhäusern sind auch aus den Nachbarwohnungen zu empfangen. wMBusScope geht damit so um:

* Telegramme mit Rohdaten, Statistik und Verlauf gibt es nur für Zähler, die du selbst eingetragen hast.
* Die Liste der Geräte in Reichweite liegt nur im Arbeitsspeicher und ist nach einem Neustart leer. Sie wird weder gespeichert noch über MQTT, E-Mail oder Logs weitergegeben und lässt sich ganz abschalten.
* Fremde Zähler werden nicht entschlüsselt.

In Deutschland verbietet § 5 TDDDG, Funkübertragungen abzuhören, die nicht für dich bestimmt sind, und ihren Inhalt weiterzugeben. Trag deshalb nur Zähler ein, deren Daten dir zustehen, also in der Regel die Zähler deiner eigenen Wohnung. In anderen Ländern gelten andere Regeln, die du selbst prüfen musst.

## Projektaufbau

```
src/            Firmware (Funk, Parser, Netzwerk, API, Display, MQTT, Speicher)
lib/wmbus/      wM-Bus Bibliothek: Frames, CRC, Kopfdaten, Datensätze, AES, Gerätekatalog
lib/            dazu CC1101, Prüfung der Pins, WLAN Einrichtung über USB, Netzwerkprüfung
web/            Weboberfläche (HTML, CSS, JavaScript ohne Framework)
installer/      Vorlage der Installationsseite
tools/          Kommandozeile, Build der Weboberfläche und der Installationsseite, Lasttests, Generatoren
test/           Tests, die auf dem Board laufen
docs/           Dokumentation, OpenAPI, Logo, Bilder
partitions/     Partitionstabellen für 8 und 16 MB Flash und für selbst gebaute Geräte
```

Weiterführende Dokumente:

| Dokument | Inhalt |
|---|---|
| [HARDWARE.md](docs/HARDWARE.md) | Boards, selbst gebaute Geräte, Pinbelegung, Quellen, Funk Frontend des Heltec V4 |
| [TEST_CC1101.md](docs/TEST_CC1101.md) | Anleitung zum Testen des CC1101 |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | Aufbau der Firmware, Empfangspfad, Tasks, Zeitbudget |
| [WMBUS.md](docs/WMBUS.md) | Funkprofile, Frameformate und Quellen der Umsetzung |
| [GERAETE.md](docs/GERAETE.md) | Unterstützte Zähler und Sensoren nach Geräteart, mit Prüfstand |
| [COMPATIBILITY.md](docs/COMPATIBILITY.md) | Alle erkannten Gerätefamilien mit Kennungen und Ergebnissen des Referenztests |
| [NETWORK_RECOVERY.md](docs/NETWORK_RECOVERY.md) | Ersteinrichtung und Wiederherstellung |
| [openapi.yaml](docs/openapi.yaml) | Beschreibung der REST API |
| [DECISIONS.md](docs/DECISIONS.md) | Getroffene Entscheidungen mit Begründung |
| [TEST_REPORT.md](docs/TEST_REPORT.md) | Was auf welcher Hardware wie getestet wurde |

## Entwickeln

Die Firmware basiert auf PlatformIO mit dem Arduino Framework (Arduino-ESP32 2.0.17, ESP-IDF 4.4). Alle Bibliotheken sind in [platformio.ini](platformio.ini) auf feste Versionen gepinnt.

Tests laufen auf dem Board selbst:
```
pio test -e t3_v1_6_sx1276 --upload-port COM7 --test-port COM7
```

`tools/build_all.py` baut mehrere Boards gleichzeitig und zeigt danach eine Übersicht mit RAM- und Flash-Belegung. Release-Dateien für alle Boards baut `tools/make_release.py` nach `dist/`, die Versionsnummer steht in `include/fw_version.h`. `platformio.ini` möglichst selten ändern: Jede Änderung dort löscht die Zwischenstände aller Boards, und jedes muss danach das Arduino-Framework komplett neu übersetzen. Daraus erzeugt `tools/make_installer.py` die Installationsseite, bei einem Release macht das GitHub von selbst. `tools/build_web.py` komprimiert die Weboberfläche für die Firmware und prüft dabei, ob jede Route der Firmware in `docs/openapi.yaml` beschrieben ist. Für Netzlasttests gegen den laufenden Empfang gibt es `tools/load_test.py`, für Abstürze `tools/crash_capture.py`, das den Backtrace gleich dekodiert. Die Bilder in diesem README entstehen mit `tools/doc_screenshots.py`, das persönliche Daten vor der Aufnahme ausblendet.

Fehler und Ideen gerne als [Issue](https://github.com/SleXx88/wMBusScope/issues). Wer einen Zähler hat, der noch nicht richtig erkannt wird, hilft am meisten mit Hersteller, Modell und einem Telegramm aus der Detailansicht. Bitte vorher prüfen, dass es wirklich der eigene Zähler ist.

## Lizenz

wMBusScope steht unter der GNU General Public License, Version 3 oder später ([GPL-3.0-or-later](LICENSE)). Du darfst die Software nutzen, verändern und weitergeben. Wer sie weitergibt, auch verändert oder als Teil eines Geräts, muss den Quellcode unter derselben Lizenz mitliefern.

Verwendete Komponenten und ihre Lizenzen:

| Komponente | Lizenz |
|---|---|
| Arduino-ESP32 2.0.17 | LGPL-2.1-or-later |
| ESP-IDF 4.4.7 (mit FreeRTOS, lwIP, mbedTLS) | Apache-2.0, FreeRTOS MIT, lwIP BSD-3-Clause |
| ESPAsyncWebServer 3.12.1, AsyncTCP 3.6.1 | LGPL-3.0 |
| ArduinoJson 7.4.3 | MIT |
| ThingPulse ESP8266 and ESP32 OLED driver 4.6.2 | MIT |
| PubSubClient 2.8 | MIT |
| QR Code generator von Nayuki (ESP-IDF Komponente) | MIT |
| Mozilla Stammzertifikate (über certifi) | MPL-2.0 |
| Herstellerliste aus wmbusmeters | CC0-1.0 |
| ESP Web Tools 10.5.2 (nur auf der Installationsseite) | Apache-2.0 |

Die Kennungen für die Gerätefamilien stammen aus dem Projekt [wmbusmeters](https://github.com/wmbusmeters/wmbusmeters), das viel Vorarbeit zum Thema geleistet hat. Von dort kommen auch die öffentlichen Testtelegramme, mit denen die Decoder geprüft werden.

Für den Funkempfang haben andere Projekte den Weg gezeigt. Übernommen sind daraus nur Einstellungen und Erkenntnisse, kein Code:

* [SzczepanLeon/esphome-components](https://github.com/SzczepanLeon/esphome-components): Funkparameter für C1 und T1, Zeitverhalten des SX1262 nach dem Sync-Wort, Vergleichswerte für den CC1101
* [Kustonium/esphome-wmbus-bridge-rawonly](https://github.com/Kustonium/esphome-wmbus-bridge-rawonly): Funkparameter, Präambel und Pulsform für den SX1262, Bandbreite und Verdrahtungsbeispiel für den CC1101
* [RadioLib](https://github.com/jgromes/RadioLib): Befehle und Register des SX1262 zum Gegenprüfen mit dem Datenblatt von Semtech

Die Einstellungen des CC1101 stammen aus den Unterlagen von Texas Instruments (AN067).

Die Einzelheiten mit dem jeweils geprüften Stand stehen in [docs/WMBUS.md](docs/WMBUS.md).

Herstellernamen dienen nur der Zuordnung der Geräte. wMBusScope steht in keiner Verbindung zu den genannten Herstellern oder Messdiensten.

Die Software kommt ohne jede Gewährleistung. Einzelheiten stehen in der Lizenz.
