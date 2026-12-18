<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/logo/wmbusscope-text.svg">
  <img src="docs/logo/wmbusscope-text-dark.svg" height="72" alt="wMBusScope">
</picture>

# wMBusScope: Funkzähler auslesen mit ESP32 und Wireless M-Bus

[![Release](https://img.shields.io/github/v/release/SleXx88/wMBusScope?sort=semver&logo=github&label=Release&color=green)](https://github.com/SleXx88/wMBusScope/releases)
[![Downloads](https://img.shields.io/github/downloads/SleXx88/wMBusScope/total?logo=github&label=Downloads)](https://github.com/SleXx88/wMBusScope/releases)
[![Sterne](https://img.shields.io/github/stars/SleXx88/wMBusScope?logo=github&label=Sterne)](https://github.com/SleXx88/wMBusScope/stargazers)
[![Issues](https://img.shields.io/github/issues/SleXx88/wMBusScope?logo=github&label=Issues)](https://github.com/SleXx88/wMBusScope/issues)
[![Letzter Commit](https://img.shields.io/github/last-commit/SleXx88/wMBusScope?logo=github&label=Letzter%20Commit)](https://github.com/SleXx88/wMBusScope/commits/main)
[![Lizenz](https://img.shields.io/github/license/SleXx88/wMBusScope?label=Lizenz)](LICENSE)
![Plattform](https://img.shields.io/badge/Plattform-ESP32%20868%20MHz-blue)
[![Buy me a coffee](https://img.shields.io/badge/Buy%20me%20a%20coffee-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/martinteske)

wMBusScope macht aus einem günstigen ESP32 LoRa Board mit 868 MHz Funkchip (SX1276 oder SX1262) oder einem ESP32 mit CC1101 einen Empfänger für Wireless M-Bus. Über diesen Funkstandard senden viele Wasserzähler, Wärmemengenzähler, Heizkostenverteiler und Rauchwarnmelder ihre Daten. Das Gerät hört passiv mit, erkennt deine eigenen Zähler, dekodiert die Stände und zeigt sie auf dem Display und im Browser. Auf Wunsch gehen die Werte an Home Assistant, per MQTT an andere Systeme oder per Modbus TCP an die Gebäudeleittechnik.

Alles läuft lokal auf dem Board. Keine Cloud, kein Konto, keine App. Gesendet wird auf 868 MHz nichts.

**[Im Browser installieren](https://slexx88.github.io/wMBusScope/installation/)** · [Projektseite](https://slexx88.github.io/wMBusScope/) · [Ist mein Zähler dabei?](https://slexx88.github.io/wMBusScope/zaehler/) · [Dokumentation](docs/README.md) · [Häufige Fragen](docs/faq.md) · [Changelog](CHANGELOG.md) · Version **1.3.0**

![Dashboard von wMBusScope mit Zählerständen, Tagesverbrauch und Funkempfang](docs/screenshots/dashboard.png)

## Warum den Wasserzähler selbst auslesen?

In vielen Wohnungen hängt ein Funkwasserzähler, den der Messdienst einmal im Jahr abliest. Seine Werte funkt er aber ohnehin alle paar Minuten durchs Haus. Mit wMBusScope siehst du deinen Verbrauch jeden Tag, merkst ein Leck früher und hast die Werte in deiner Hausautomation, ohne am Zähler etwas zu verändern.

Nebenbei ist es ein Diagnosewerkzeug: Welche Geräte funken in Reichweite, in welchem Modus, wie stark, verschlüsselt oder nicht.

## Funktionen

| Funktion | Boards |
|---|---|
| **Empfang** von Wireless M-Bus C1 und T1 auf 868,95 MHz, mit CRC-Prüfung und Erkennung der Verschlüsselung. Der Funk hat Vorrang vor allem anderen, Verluste werden gezählt statt verschwiegen | alle |
| **Eigene Zähler** (bis zu 8, auf Boards mit PSRAM bis zu 16): Stand, Stichtagswerte, Empfangsstatistik, Telegramme mit allen Feldern *(16 neu in 1.2.0)*. Dekodierung nach OMS und eigene Decoder für QUNDIS, Techem, Ei Electronics und Diehl IZAR | alle |
| [**Verschlüsselte Zähler**](docs/zaehler.md) (AES-128, Mode 5 und ELL, Mode 7 als Beta *(neu in 1.3.0)*) mit dem Schlüssel vom Messdienst. Keine Schlüsselsuche | alle |
| **Zählerwechsel ohne Bruch:** Der Stand läuft nach dem Tausch fortlaufend weiter, dazu Korrekturen und Referenzablesungen *(neu in 1.1.0)* | alle |
| [**Verbrauch**](docs/verbrauch-und-kosten.md) je Tag, Monat und Jahr mit Diagrammen und Export | mit Aufzeichnung |
| **Kosten** aus deinem Tarif, mit Prognose für das Abrechnungsjahr und Erstattung oder Nachzahlung | alle, je Tag nur mit Aufzeichnung |
| **Geräte in Reichweite** mit Hersteller, Modell und Signal, 140 bekannte Gerätefamilien. Suchlauf auf Anforderung, stärkster Empfang oben, nur im Arbeitsspeicher *(Suchlauf neu in 1.1.0)* | alle |
| [**Home Assistant**](docs/home-assistant.md) über MQTT Discovery, passend für das Energie-Dashboard | alle |
| [**Modbus TCP**](docs/modbus.md) für Gebäudeleittechnik und SPS: fester Registerblock je Messstelle mit Stand, Tagesverbrauch, Leistung, Temperaturen und Status, nur lesend *(neu in 1.1.0)* | alle, Tagesverbrauch nur mit Aufzeichnung |
| [**E-Mail-Berichte**](docs/email.md) mit Verbrauch und Kosten, Warnungen bei Leck oder Funkstille | alle, TLS nicht überall |
| **Weboberfläche** für PC und Handy, REST API, WebSocket und Kommandozeile | alle |
| **Display** mit wählbaren Seiten, Status-LED, Akkuwerte | je nach Board |
| **Update** per Datei mit Rückfall auf die alte Version, Online-Update auch aus Home Assistant | alle, online je nach Board |
| [**Sicherung**](docs/sicherung.md) aller Einstellungen, verschlüsselt auf Wunsch, Umzug auf ein anderes Board *(neu in 1.1.0)* | alle |
| **Netzwerk** mit DHCP oder fester IP, jede Änderung wird getestet und sonst zurückgenommen. Wiederherstellung über USB | alle |

**Was es nicht kann:** Es sendet nicht, liest also keine Zähler aus und stellt nichts um. Fremde verschlüsselte Zähler bleiben verschlüsselt. S1 (868,30 MHz) ist noch nicht eingebaut. Ein geeichtes Messgerät ist es auch nicht, für die Abrechnung zählt der Zähler.

## Unterstützte ESP32-Boards

| Board | Getestet | Aufzeichnung | E-Mail mit TLS | Online-Update | Akku |
|---|:---:|:---:|:---:|:---:|:---:|
| **Heltec WiFi LoRa 32 V4** | ✅ | ✅ Flash | ✅ | ✅ | ✅ |
| **LILYGO T3 LoRa32 V1.6 / V1.6.1** | ✅ | ✅ SD | ❌ | 🌐 | ✅ |
| LILYGO T3-S3 (SX1262 oder SX1276) | – | ✅ SD | ✅ | ✅ | ✅ |
| LILYGO T-Beam (SX1276 oder SX1262) | – | ❌ | ✅ | ✅ | ✅ |
| Heltec WiFi LoRa 32 V3 | – | ✅ Flash | ⚠️ | ⚠️ | ❌ |
| Heltec WiFi LoRa 32 V2 | – | ✅ Flash | ❌ | 🌐 | ❌ |
| TTGO LoRa32 V2.0 | – | ✅ SD | ❌ | 🌐 | ❌ |
| LILYGO T3 V1.3 | – | ❌ | ❌ | 🌐 | ✅ |
| TTGO LoRa32 V1.0, Heltec V1 | – | ❌ | ❌ | 🌐 | ❌ |
| [Eigenbau](docs/eigenbau.md) ESP32 / ESP32-S3 mit SX1276, SX1262 oder CC1101 | ✅ | ✅ SD oder Flash | nur S3 | S3 ✅, sonst 🌐 | ❌ |

✅ ja · ❌ nein · ⚠️ je nach freiem Speicher · 🌐 über den Browser · – noch nicht auf Hardware getestet

Alles andere geht auf jedem Board. Das Board muss die 868 MHz Ausführung sein. Speicher, Pins und die Unterschiede im Detail: **[Boards](docs/boards.md)**.

## Unterstützte Zähler

<!-- geraeteliste:start -->
wMBusScope erkennt 140 Gerätefamilien und hat für 123 davon einen Decoder. Mit einem echten Gerät geprüft ist bisher nur der QUNDIS Q water 5.5. 72 weitere Familien liefern bei den öffentlichen Testtelegrammen von wmbusmeters dieselben Werte, der Rest ist im Funkbetrieb ungetestet.

| Geräteart | Familien | davon mit Decoder | Beispiele |
|---|---|---|---|
| Wasserzähler | 51 | 43 | QUNDIS Q water 5.5, Techem MK Radio 3 und 4, Diehl Hydrus, Sensus iPERL, Axioma Q400 |
| Wärme und Kältezähler | 25 | 22 | QUNDIS Q heat 5.5, Kamstrup Multical, Diehl Sharky, Landis+Gyr Ultraheat, Zenner C5-ISF |
| Heizkostenverteiler | 20 | 15 | QUNDIS Q caloric, Techem FHKV data III und IV, Engelmann HCA e2, Sontex 868 |
| Rauchwarnmelder | 5 | 4 | Ei Electronics Ei6500, QUNDIS Q smoke, Hager, Lansen |
| Stromzähler | 19 | 19 | EMH eHZ-P, Apator Amiplus, Kamstrup Omnipower, ABB B23 |
| Gaszähler | 6 | 6 | Elster BK-G, Itron Cyble, Diehl Aerius, GWF |
| Sensoren und Sonstiges | 14 | 14 | Elvaco und Lansen Raumsensoren, Impulszähler, Tür und Fensterkontakte |

Die vollständige Liste mit dem Prüfstand jedes Geräts steht in [docs/GERAETE.md](docs/GERAETE.md).
<!-- geraeteliste:end -->

Auch Geräte, die nicht in der Liste stehen, zeigt wMBusScope mit Hersteller an. Senden sie Standardtelegramme nach OMS, kommen meist auch die Werte heraus. Auf der Projektseite lässt sich die [Geräteliste durchsuchen](https://slexx88.github.io/wMBusScope/zaehler/).

## Installation

1. **Installieren:** Board per USB anschließen, die [Installationsseite](https://slexx88.github.io/wMBusScope/installation/) in Chrome oder Edge öffnen, Board wählen, „Install wMBusScope“.
2. **WLAN eintragen:** gleich auf der Installationsseite, oder später über das WLAN `wMBusScope-XXXX` des Geräts. Passwort und QR Code stehen auf dem Display.
3. **Zähler eintragen:** in der Weboberfläche unter „Eigene Zähler“ die Nummer vom Typenschild, oder unter „Geräte in Reichweite“ einen Suchlauf starten und den Zähler per Klick übernehmen.

Viele Wasserzähler senden nur alle paar Minuten. Ein paar Minuten ohne Empfang sind normal.

Ausführlich: [Installation und Update](docs/installation.md) · [Einrichtung](docs/einrichtung.md) · [Home Assistant](docs/home-assistant.md)

## Gehäuse zum Selberdrucken

Für das Heltec V4 gibt es ein eigenes Gehäuse zum Selberdrucken, in drei Varianten: für den Tisch mit der Antenne hinten oder oben und für die Wand. Jede gibt es mit einer Antennenbuchse für 868 MHz oder mit einer zweiten für eine externe WLAN-Antenne. Für die zweite Buchse muss auf der Platine ein 0-Ω-Widerstand umgelötet werden. Die Platine rastet ohne Schrauben ein, der Deckel lässt sich zweifarbig drucken.

[![Gehäusevarianten für das Heltec V4](docs/gehaeuse/bilder/uebersicht.jpg)](docs/gehaeuse/README.md)

<a href="docs/gehaeuse/README.md"><img src="docs/gehaeuse/bilder/V2-nah.jpg" width="49%" alt="Tischgehäuse mit Antennen oben"></a> <a href="docs/gehaeuse/README.md"><img src="docs/gehaeuse/bilder/V3-nah.jpg" width="49%" alt="Wandgehäuse"></a>

Empfohlenes Material ist PETG oder ASA, PLA geht auch. Druckdateien für Bambu Studio und als STL, Teile- und Bauanleitung: **[Gehäuse](docs/gehaeuse/README.md)**. Die Bilder sind gerenderte CAD-Modelle. Gedruckt sind bisher zwei frühere Fassungen, die aktuelle mit stärkeren Deckelclips noch nicht.

## Dokumentation

| | |
|---|---|
| [Installation und Update](docs/installation.md) | im Browser, per Datei, online, von Hand mit esptool |
| [Einrichtung](docs/einrichtung.md) | WLAN, feste IP, Mesh, eigener Zähler, Antenne |
| [Boards](docs/boards.md) und [Eigenbau](docs/eigenbau.md) | was welches Board kann, ESP32 mit Funkmodul selbst verdrahten |
| [Gehäuse](docs/gehaeuse/README.md) | Gehäuse für das Heltec V4 zum Selberdrucken, Downloads |
| [Zähler](docs/zaehler.md) | Verschlüsselung, Zählerwechsel, Referenzablesungen |
| [Wireless M-Bus erklärt](docs/wireless-mbus.md) | der Weg vom Zähler ins Netz als animierte Grafik, Telegramm, C1, T1 und S1 |
| [Verbrauch und Kosten](docs/verbrauch-und-kosten.md) | Aufzeichnung, Tarife, Abrechnungsjahr |
| [Home Assistant und MQTT](docs/home-assistant.md) | Einrichtung, Entitäten, Topics |
| [Modbus TCP](docs/modbus.md) | Registerplan für Leittechnik und SPS |
| [E-Mail-Berichte](docs/email.md) | Berichte und Warnungen |
| [Sicherung und Umzug](docs/sicherung.md) | Einstellungen sichern, Wiederherstellung |
| [Schnittstellen](docs/schnittstellen.md) | REST API, WebSocket, USB, Kommandozeile |
| [Häufige Fragen](docs/faq.md) | Verschlüsselung, Reichweite, Smart Meter, Rechtslage |
| [Bilder](docs/bilder.md) | alle Seiten der Weboberfläche |
| [Entwickeln](docs/entwickeln.md) | selbst bauen, Werkzeuge, Tests, Projektaufbau |

## Datenschutz

Funkzähler sind auch aus den Nachbarwohnungen zu empfangen. Deshalb:

* Telegramme, Statistik und Verlauf gibt es nur für Zähler, die du selbst eingetragen hast.
* Andere Geräte in Reichweite wertet wMBusScope nur während eines Suchlaufs aus, den du selbst startest. Die Liste liegt nur im Arbeitsspeicher, ist nach einem Neustart leer und geht nicht an MQTT, E-Mail, Modbus oder Logs.
* Fremde Zähler werden nicht entschlüsselt.

In Deutschland verbietet § 5 TDDDG, Funkübertragungen abzuhören, die nicht für dich bestimmt sind, und ihren Inhalt weiterzugeben. Trag deshalb nur Zähler ein, deren Daten dir zustehen, in der Regel die deiner eigenen Wohnung.

Weboberfläche und API haben keine Anmeldung und sprechen nur HTTP. Das Gerät gehört ins eigene Netz, nicht per Portfreigabe ins Internet.

## Mitmachen

Fehler und Ideen gerne als [Issue](https://github.com/SleXx88/wMBusScope/issues). Besonders willkommen sind Rückmeldungen zu Boards, die noch nicht getestet sind, und zu Zählern, die noch nicht richtig erkannt werden.

## Unterstützen

wMBusScope ist kostenlos und bleibt es auch. Wenn es dir hilft und du etwas zurückgeben möchtest, kannst du mir über [Buy Me a Coffee](https://buymeacoffee.com/martinteske) einen Kaffee ausgeben. Das ist freiwillig, alle Funktionen gibt es auch ohne.

## Lizenz

[GPL-3.0-or-later](LICENSE). Du darfst die Software nutzen, verändern und weitergeben. Wer sie weitergibt, auch verändert oder in einem Gerät, muss den Quellcode unter derselben Lizenz mitliefern. Die Lizenzen der verwendeten Komponenten und der Dank an [wmbusmeters](https://github.com/wmbusmeters/wmbusmeters) und andere Projekte stehen unter [Entwickeln](docs/entwickeln.md#lizenzen-der-komponenten).

Für Druckdateien und Bilder des [Gehäuses](docs/gehaeuse/README.md#lizenz) gilt [CC BY-SA 4.0](docs/gehaeuse/LICENSE).

Herstellernamen dienen nur der Zuordnung der Geräte. wMBusScope steht in keiner Verbindung zu den genannten Herstellern oder Messdiensten. Die Software kommt ohne jede Gewährleistung.
