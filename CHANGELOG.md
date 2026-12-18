# Änderungen

Versionen folgen dem Schema MAJOR.MINOR.PATCH. Vorabversionen tragen den Zusatz `-beta.N`.

## 1.3.0 (2026-12-18)

Update von 1.0.0 bis 1.2.0 über die Weboberfläche oder das Online-Update, Einstellungen, Zähler und Statistik bleiben
erhalten.

* Neu (Beta): OMS Security Mode 7 wird mit dem Schlüssel des eigenen Zählers entschlüsselt (Security Profile B,
  z. B. Techem FHKV data IV). Der Telegrammschlüssel wird je Telegramm mit AES-CMAC aus dem
  hinterlegten Schlüssel, dem Nachrichtenzähler und der Zählernummer abgeleitet; sendet der Zähler einen MAC, wird
  er vor dem Entschlüsseln geprüft. Bisher nur mit Testtelegrammen geprüft, deshalb steht in der Weboberfläche
  „Beta“ daneben (D73, Issue #8).

## 1.2.0 (2026-12-14)

Update von 1.0.0 oder 1.1.0 über die Weboberfläche oder das Online-Update, Einstellungen, Zähler und Statistik bleiben
erhalten.

* Neu: Bis zu 16 eigene Zähler auf Boards mit PSRAM (Heltec V4, LILYGO T3-S3, T-Beam, Eigenbau mit PSRAM), bisher
  waren es 8 (D72). Auf allen anderen Boards bleibt es bei 8, dort reicht der Arbeitsspeicher nicht. Zähler, Schlüssel,
  Tarife, Zählerwechsel und Statistik bleiben beim Update erhalten. Die Seite „Eigene Zähler“ zeigt, wie viele Plätze
  belegt sind.
* Behoben: Mit vielen Tarifen, Schlüsseln und Ablesungen konnte der Einstellungsspeicher voll laufen („NVS write
  failed“). Solche Daten gehen jetzt in einen zweiten Bereich, sobald der erste knapp wird.
* Neu: Hinweis in Hilfe und Doku, dass viele Zähler nur zu bestimmten Zeiten senden, manche offenbar nur an Werktagen.
* Neu: Projektwebsite unter <https://slexx88.github.io/wMBusScope/> mit Seiten zu Funktionen, Hardware, Home Assistant,
  MQTT, Modbus TCP, Gehäuse und einer durchsuchbaren Geräteliste mit eigenen Seiten für Zähler und Hersteller, dazu
  [häufige Fragen](docs/faq.md). Die Installationsseite liegt jetzt unter `/installation/`. Online-Update und Installer
  benutzen dieselben Adressen wie vorher, an der Firmware ändert sich nichts (D71).
* Neu: [Wireless M-Bus erklärt](docs/wireless-mbus.md) mit animierter Grafik vom Zähler bis in die Hausautomation, auch
  auf der Startseite der Website.
* Neu: Gehäuse für das Heltec V4 zum Selberdrucken, drei Varianten (Tisch mit Antenne hinten oder oben, Wand), je mit
  einer SMA-Buchse für 868 MHz oder einer zweiten für WLAN. Druckdateien für Bambu Studio (auch alle Varianten in
  einem Projekt) und als STL, für PETG, ASA oder PLA, Teststücke,
  CAD-Quelltext und Bauanleitung in [docs/gehaeuse](docs/gehaeuse/README.md). Hinweis zum 0-Ω-Umbau für die externe
  WLAN-Antenne auch in Einrichtung und Boards. Druckdateien und Bilder unter CC BY-SA 4.0.
* Geändert: Gehäusedeckel mit stärkeren Clips. Beim zweiten Testdruck brachen sie schon bei geringer Last und der Deckel
  saß locker. Wer schon gedruckt hat, braucht nur den Deckel neu, die Unterteile sind unverändert.
* Geändert: Die Warnung „FIFO-Überläufe“ erscheint nur noch, wenn der letzte Überlauf weniger als eine Stunde
  zurückliegt oder mehr als 0,1 % der Telegramme betroffen sind (D70). Ein einzelner alter Überlauf, etwa während
  eines Flash-Schreibvorgangs, ist nur noch ein Hinweis (`info` im Health-Status) und setzt den Status nicht mehr auf
  „degraded“. Der Text nennt Anzahl, Anteil und Zeitpunkt; `GET /health` liefert `fifo_overruns {count, frames,
  last_ago_ms}`, die Diagnosezähler `fifo_overrun_ago_ms`.

## 1.1.0 (2026-12-11)

Update von 1.0.0 über die Weboberfläche oder das Online-Update, Einstellungen und Zähler bleiben erhalten.

* Behoben: Absturz beim Öffnen der Seite „Kosten“, sobald ein Tarif eingetragen ist. Der Stack des Webserver-Tasks
  (6 KB) lief über; nach drei Abstürzen in Folge ging das Gerät in den abgesicherten Modus und war im Netz nicht mehr
  erreichbar. Die Tarif-Puffer liegen jetzt auf dem Heap statt auf dem Stack, der Webserver hat 10 KB Stack auf
  ESP32-S3 und 8 KB auf klassischem ESP32. Neue Warnung `low_stack` im Health-Status, wenn ein Task unter 768 Byte
  freien Stack fällt.
* Geändert: Geräte in Reichweite nur noch per Suchlauf (D69). Im Normalbetrieb wertet das Gerät nur eigene Zähler aus,
  andere Telegramme werden gezählt und verworfen. Unter „Geräte in Reichweite“ startet ein Suchlauf von 10 Minuten bis
  4 Stunden mit leerer Liste; der stärkste Empfang steht oben, neue Filter „nur Zähler“ und Mindestempfang. Der Speicher
  der Liste wird erst beim Suchlauf belegt (auf Boards ohne PSRAM 18 KB mehr frei im Normalbetrieb). Die Seite lädt die
  Liste mit PSRAM in Blöcken zu 50 statt 8 Geräten, ohne PSRAM in Blöcken zu 4 (weniger Spitzenlast im Heap).
  Expertenschalter „dauerhaft erfassen“ für den bisherigen Betrieb. **Nach dem
  Update ist die dauerhafte Liste aus**, auch wenn sie vorher an war; ältere Sicherungen schalten sie nicht wieder ein.
  API `PUT /discovery` mit `mode` (`off|scan|continuous`) und `minutes`, `GET /devices` mit Suchlaufzustand; CLI
  `devices --scan MIN | --stop | --continuous on|off`.
* Neu: Modbus-TCP-Server für Gebäudeleittechnik, DDC-Regler und SPS (D68), Menü „Modbus TCP“, ab Werk aus. Nur
  lesend (Funktion 04 und 03, dieselben Werte; Schreibbefehle werden mit „illegal function“ abgelehnt), Port 502,
  jede Unit-ID. Jede Messstelle hat einen festen Block aus 100 Registern ab 30001 (Messstelle n ab 30001 + (n − 1) ×
  100, bis 16 Blöcke), der beim Löschen anderer Zähler und beim Zählerwechsel bleibt: Zählerstand, Verbrauch heute,
  Momentanleistung, Vor- und Rücklauftemperatur (Float32), RSSI, Status-Bits, Alter des Messwerts, dazu Zählernummer,
  Gerätetyp, Einheit, Zählerstand ganzzahlig mit Exponent (exakt, Float32 hat nur 7 Stellen), Durchfluss, Verbrauch
  gestern, Stichtags- und Monatswert. Einheiten fest (kWh, kW, m³/h, °C), fehlende Werte NaN statt 0. Systemwerte ab
  39001 mit Testwert für die Wortfolge (einstellbar), Read Device Identification. Erlaubte Clients einstellbar, keine
  Verbindungen über das offene Einrichtungs-WLAN, bis zu 4 Verbindungen. Eigener Task mit niedrigster Priorität, der
  nur läuft, wenn Modbus eingeschaltet ist. Teil der Sicherung. API `GET|PUT /modbus`, CLI `wmbusscope.py modbus
  status|set|read` mit eingebautem Modbus-Client. Doku: [docs/modbus.md](docs/modbus.md).
* Neu: Zählerwechsel und Verbrauchskorrektur (D67). Jeder eigene Zähler ist eine Messstelle mit fester Kennung.
  Nach einem Tausch („Eigene Zähler“ → „Wechsel“: neue Nummer, Datum, Endstand alt, Anfangsstand neu) läuft der Stand
  der Messstelle fortlaufend weiter, z. B. 128,450 m³ + 2,350 m³ = 130,800 m³. Tageswerte, Verbrauch, Tarif, Kosten,
  E-Mail-Berichte, MQTT-Themen und Home-Assistant-Entitäten bleiben bei der Messstelle; Home Assistant sieht keinen
  Rücksprung. Die Anzeige am Zähler selbst steht daneben (`device_value`). Korrektur desselben Zählers nach einem
  Rücksetzen, letzten Wechsel bearbeiten oder rückgängig machen (aufgezeichnete Tageswerte werden mit verschoben),
  bis zu 8 Referenzablesungen vom Display mit Vergleich zum aufgezeichneten Tageswert. Teil der Sicherung. API
  `GET /meters/{id}/point`, `POST|PUT|DELETE /meters/{id}/change`, `POST|DELETE /meters/{id}/references`, CLI
  `wmbusscope.py meters point|change|change-edit|change-undo|ref-add|ref-remove`.
* Neu: Sicherung und Wiederherstellung der Konfiguration unter System → Sicherung (D65). Gesichert werden eigene
  Zähler mit Bezeichnungen, Tarife und Abrechnungszeiträume, WLAN/IP-Adresse/Geräte-WLAN, MQTT, E-Mail, Display und
  Status-LED, Funkprofil, Aufzeichnung, Online-Update und die Pins des Boards, auf Wunsch auch die Verbrauchshistorie.
  Ohne Passphrase enthält die Datei keine Geheimnisse; mit Passphrase ist sie verschlüsselt (AES-256, PBKDF2,
  HMAC) und enthält zusätzlich AES-Schlüssel und Passwörter. Die Wiederherstellung prüft die Datei zuerst vollständig,
  zeigt den Inhalt und übernimmt nur die ausgewählten Bereiche, auch auf einem anderen Board (z. B. LILYGO T3 → Heltec
  V4): Pins und Verdrahtung gelten nur auf dem gleichen Board, ein nicht unterstütztes Funkprofil wird übersprungen.
  Auch per CLI: `wmbusscope.py backup export|inspect|restore|decrypt`.
* Geändert: Die Firmware für selbst gebaute Geräte mit klassischem ESP32 (`custom_esp32`) enthält kein TLS mehr, weil
  ihr Programmbereich sonst nicht mehr reicht (D66). E-Mail geht dort nur unverschlüsselt an einen Server im eigenen
  Netz, Online-Updates lädt der Browser. Alle anderen Boards sind unverändert. Was auf welchem Board geht, steht in
  `docs/boards.md`.
* Dokumentation neu gegliedert: Die README ist kurz und zeigt Funktionen, Boards und den Schnellstart. Die
  Anleitungen stehen in `docs/` (Übersicht `docs/README.md`: Installation, Einrichtung, Boards, Eigenbau, Zähler,
  Verbrauch und Kosten, Home Assistant, E-Mail, Sicherung, Schnittstellen, Entwickeln, Bilder), die Unterlagen für
  Entwickler in `docs/dev/`. Hilfe und Info der Weboberfläche verlinken die neuen Seiten.
* Entwicklung: `tools/build_all.py` baut mehrere Boards gleichzeitig; die Versionsnummer steht in
  `include/fw_version.h`, das Release-Skript ändert `platformio.ini` nicht mehr. Beides vermeidet, dass alle Boards
  das Framework neu übersetzen müssen.

## 1.0.0 (2026-12-10)

Die erste stabile Version. Sie enthält alles aus 1.0.0-beta.7 (unten), das nicht als eigene Release erschienen ist:
Update ohne USB, LILYGO T-Beam, Akkuwerte, Mesh-WLAN und Diehl IZAR. Neu dazu sind ein Bereich für die Kosten der
eigenen Zähler und eine neu geordnete Weboberfläche für Handy, Tablet und Computer.

Wer eine Beta bis 1.0.0-beta.6 hat, aktualisiert einmal per USB über die Installationsseite („Erase device“ nicht
anhaken). Ab 1.0.0 gehen Updates über die Weboberfläche oder online. Die Einstellung „Auch Beta-Versionen“ ist ab
1.0.0 ausgeschaltet, eine gespeicherte Wahl bleibt erhalten.

* Neu: Seite „Kosten“. Je eigenem Zähler den Tarif eintragen: Preis je Einheit (bei Wasser auch Abwasser),
  Grundgebühr, Preisänderungen mit Datum, Abschlag, Beginn des Abrechnungsjahres, Zählerstand zu Beginn und bei Gas die
  Umrechnung von m³ in kWh. Die Seite zeigt Kosten heute, im Monat und im Vormonat, den Durchschnitt je Tag, den
  Vergleich mit Vormonat und Vorjahresmonat, ein Diagramm über 30 Tage oder 12 Monate sowie für das Abrechnungsjahr
  Kosten bisher, Prognose und die voraussichtliche Erstattung oder Nachzahlung. Bei mehreren Zählern gibt es Summen.
  Die Tarife liegen im Gerät (NVS `ms_cost`, API `/api/v1/costs`), gerechnet wird ebenfalls im Gerät aus den
  aufgezeichneten Tageswerten, jeder Tag zu seinem Preis (D62, D64).
* Neu: Kosten per MQTT und in den E-Mail-Berichten. Home Assistant bekommt je Zähler mit Tarif Preis (für das
  Energie Dashboard), Kosten heute, Monat, Vormonat, Ø pro Tag, Kosten im Abrechnungsjahr, Prognose und voraussichtliche
  Erstattung oder Nachzahlung (Topic `meter/<id>/costs`). Die Berichte zeigen die Kosten seit dem letzten Bericht, im
  Monatsbericht den Vormonat, dazu das Abrechnungsjahr mit Prognose; abschaltbar unter „Inhalt der Berichte“. Web, Home Assistant und
  E-Mail zeigen dieselben Zahlen.
* Neu geordnetes Menü: Gruppe „Zähler und Verbrauch“ mit Eigene Zähler, Verbrauch, Kosten und Geräte in Reichweite.
  Menüeintrag und Seitentitel heißen gleich („Verlauf“ heißt jetzt „Verbrauch“, „Analyse“ „Empfangsanalyse“).
* Handy und Tablet: Bis 900 px Breite klappt das Menü aus, unten stehen Übersicht, Zähler, Verbrauch, Kosten und
  „Mehr“. Tabellen werden auf dem Handy zu Karten statt seitlich aus dem Bild zu laufen. Kacheln stehen nicht mehr
  einzeln in einer neuen Zeile, Werte mit Einheit brechen nicht mehr um.
* Systemseite in Übersicht, Diagnose und Protokoll geteilt, kürzere Werte, Stack je Task als kompakte Liste,
  Funktionen aufklappbar. Das Firmware-Update ist eine eigene Seite im Menü.
* „Eigene Zähler“ zeigt zuerst die Liste, „Zähler hinzufügen“ ist aufklappbar.
* Live-Telegramme zeigen den Zählernamen und bei Telegrammen von heute nur die Uhrzeit.
* Der Decoder Diehl IZAR hat in der Weboberfläche jetzt einen Namen statt der internen Kennung.
* Behoben: Unter Last konnte eine API-Antwort kaputt ankommen (Seite „Kosten“ meldete „Antwort unvollständig“).
  Texte aus nur lesbaren Feldern (`const char[N]`) übernimmt ArduinoJson als Zeiger statt als Kopie und liest sie erst
  beim Senden. War der Speicher dann schon frei oder neu belegt, passten Länge und Inhalt nicht mehr. Alle solchen
  Stellen (API, MQTT, E-Mail, Netzwerk, Aufzeichnung) kopieren jetzt ausdrücklich.

## 1.0.0-beta.7 (2026-12-09, nicht einzeln veröffentlicht, Teil von 1.0.0)

Schwerpunkt sind Updates ohne USB. Dazu kommen der LILYGO T-Beam, Akkuwerte, Mesh-WLAN und Diehl IZAR.

* Neu: Firmware-Update über die Weboberfläche (System > Firmware-Update) und mit `tools/wmbusscope.py update`. Die
  Datei `…-firmware.bin` wird vor dem Senden im Browser und beim Empfang im Gerät geprüft (Chip, Board, Prüfsumme).
  Startet die neue Version nicht sauber, kehrt das Gerät von selbst zur vorherigen zurück. Während des Updates ruht
  der Funkempfang etwa eine Minute. Ab dieser Version, ältere nur über USB.
* Neu: Online-Update. Das Gerät sucht alle 12 Stunden auf der Installationsseite nach einer neuen Version (abschaltbar,
  Beta-Versionen wählbar) und zeigt sie unter System, auf dem Display und in Home Assistant als Update-Entität an.
  Installiert wird per Klick, aus Home Assistant oder auf Wunsch nachts zu einer festen Stunde. Download über HTTPS mit
  Zertifikatsprüfung, Vergleich mit der SHA-256-Prüfsumme aus `update.json`, danach dieselben Prüfungen wie beim Update
  aus einer Datei. Die Installationsseite enthält dafür die neue Datei `update.json`. Boards mit zu wenig freiem
  Arbeitsspeicher für HTTPS (klassischer ESP32 ohne PSRAM) laden das Update über den Browser, ebenso Geräte ohne
  eigenen Internetzugang.
* Neu: Der Knopf zur Dateiauswahl im Firmware-Update passt jetzt zum übrigen Design.
* Die Weboberfläche steckt jetzt in der Firmware. Die Datei `…-web.bin` und `pio run -t uploadfs` entfallen, ein
  Update besteht aus einer Datei. Wer von Hand über USB aktualisiert, löscht vorher `otadata` (steht in `FLASHEN.txt`).
* Neu: Profile für den LILYGO T-Beam V1.0, V1.1 und V1.2 mit SX1276 (`tbeam_sx1276`) oder SX1262 (`tbeam_sx1262`). Die
  Firmware schaltet über den Ladechip den Funkchip ein und das ungenutzte GPS aus. Ob AXP192 oder AXP2101 verbaut ist,
  erkennt sie selbst. Die Pins hat ein Nutzer auf einem T22 V1.1 bestätigt (Issue 6), das Profil selbst ist noch nicht
  auf Hardware getestet.
* Neu: Akku und Stromversorgung des Geräts. Beim T-Beam kommen Akkuspannung, Ladestatus, USB-Spannung, Chiptemperatur
  und je nach Ladechip Strom oder Ladestand in Prozent direkt vom Chip. LILYGO T3 V1.x, T3-S3 und Heltec V4 messen die
  Akkuspannung über einen Spannungsteiler, auf etwa ±3 % genau und ohne Prozentangabe. Zu sehen auf dem Dashboard,
  unter System, auf der neuen Displayseite „Akku“ und in `/api/v1/power`. Per MQTT kommen Akkuspannung, beim AXP2101
  der Ladestand und mit Ladechip „Akku lädt“ als Diagnosewerte nach Home Assistant.
* Boards, deren LED bei LOW leuchtet, schalten die Status-LED jetzt richtig herum (T-Beam).
* Neu: Mesh-WLAN und Repeater (Issue 5, danke an nero169). Die WLAN-Suche fasst Zugangspunkte mit demselben Namen zu
  einer Zeile zusammen, aufgeklappt mit Signal und Kanal je Zugangspunkt, und unter Netzwerk steht, mit welchem das
  Gerät verbunden ist. Auf Wunsch wechselt es bei dauerhaft schwachem Signal zu einem mindestens 10 dB stärkeren
  Zugangspunkt, höchstens alle 30 Minuten und viermal am Tag, oder auf Knopfdruck. Das ist standardmäßig aus, weil
  manche Mesh-Systeme Geräte selbst verschieben.
* Neu: Diehl/Sappel IZAR (PRIOS) für eigene Zähler (Issue 7, danke an curtosvienna). Zählerstand, Stichtagswert,
  Batterie-Restlaufzeit, Sendeintervall und Alarme. Die Werte liest wMBusScope nur für Zähler, die man selbst
  eingetragen hat; fremde IZAR-Zähler erscheinen in der Geräteliste ohne Werte. Bei IZAR-Telegrammen steht die
  Zählernummer jetzt wie bei wmbusmeters; wer einen IZAR schon unter der alten Nummer eingetragen hatte, trägt ihn neu
  aus der Geräteliste ein. Geprüft mit den öffentlichen Testtelegrammen von wmbusmeters, noch nicht mit
  einem echten Zähler.

## 1.0.0-beta.6 (2026-12-09)

Schwerpunkt ist der CC1101, der jetzt auf echter Hardware läuft.

* Behoben: Selbst gebaute Geräte mit CC1101 blieben nach einem normalen Neustart beim Start hängen, wenn GDO0 als
  Interrupt-Leitung angeschlossen war. USB und Weboberfläche antworteten dann nicht. Der Chip gibt nach jedem Reset an
  GDO0 einen Takt aus, der Treiber schaltet ihn jetzt sofort ab.
* CC1101 auf eigener Hardware getestet: ESP32 mit einem CC1101-Modul, Empfang von C1 über mehrere Stunden, auch der eigenen
  Zähler. T1 ist mit dem CC1101 noch nicht nachgewiesen, die T1-Sender am Testort waren zu schwach.
* Neu: Der CC1101 gleicht die Frequenzabweichung seines Moduls selbst aus. Das getestete Modul lag rund 76 kHz daneben,
  mehr als der Chip von sich aus korrigiert. Der Treiber lernt die Abweichung aus gültigen Telegrammen, im Test kamen
  damit etwa doppelt so viele Telegramme an. Nach einem Neustart lernt er neu.
* SX1276 (LILYGO T3 und T3-S3 mit SX1276, TTGO, Heltec V1/V2, selbst gebaute Geräte): Die automatische
  Frequenzkorrektur wird vor jedem Telegramm zurückgesetzt. Vorher konnte Rauschen den Empfänger bis zum nächsten Telegramm verstimmen. Im Vergleich über 5 Stunden war der Empfang
  gleich gut wie vorher (Issue 4).
* `/statistics` zeigt beim SX1276 und beim CC1101 unter `freq_offset`, wie weit die Telegramme von der Sollfrequenz
  abweichen.
* Hilfe: neuer Abschnitt „Welches Profil?“ mit Empfehlungen je Funkchip, wann „C1T1 breit“ hilft und wie man zwei
  Profile fair vergleicht. Die Seite „Funkkonfiguration“ nennt die Empfehlung für den eingebauten Chip. Der bisherige Rat,
  bei schwachem Signal „C1T1 breit“ zu probieren, war nach den Messungen falsch und ist entfernt.
* WLAN mit mehreren Zugangspunkten gleichen Namens (Mesh, Repeater): Das Gerät verbindet sich jetzt mit dem stärksten
  statt mit dem zuerst gefundenen (Issue 5). Während einer bestehenden Verbindung wechselt es nicht, nach einem Neustart
  oder Verbindungsabbruch wählt es neu.

## 1.0.0-beta.5 (2026-12-07)

Schwerpunkt sind selbst gebaute Geräte und eine einfachere Installation.

* Neu: Firmware für selbst gebaute Geräte mit ESP32 oder ESP32-S3 ab 4 MB Flash. Funkchip (SX1276, SX1262 oder CC1101) und Pins werden in der Weboberfläche unter „Funkmodul“ eingestellt, mit Vorschlägen für die Verdrahtung. Das Gerät prüft eine neue Belegung beim Neustart, nennt bei einem Fehler die Leitung und übernimmt sie nur, wenn sie funktioniert. Über die API und `tools/wmbusscope.py hardware` geht es auch.
* Der CC1101 ist noch nicht auf echter Hardware getestet. Wer ein Modul für 868 MHz hat, findet in `docs/TEST_CC1101.md` eine Anleitung.
* Neu: [Installationsseite](https://slexx88.github.io/wMBusScope/). Firmware und Weboberfläche lassen sich im Browser über USB aufspielen und aktualisieren, für alle Boards. Einstellungen und Zähler bleiben bei einem Update erhalten.
* Neu: WLAN über USB einrichten (Improv Serial), auf allen Boards und auch nachträglich auf der Installationsseite.
* Selbst gebaute Geräte ohne Display: Für die erste Einrichtung öffnet das Gerät ein offenes WLAN mit einer eigenen Einrichtungsseite, höchstens 15 Minuten und nur für ein verbundenes Gerät. Danach hat das Geräte-WLAN immer ein Passwort. Die BOOT-Taste, 10 bis 30 Sekunden gehalten, setzt das Netzwerk zurück.
* Selbst gebaute Geräte: SD-Karte mit frei wählbaren Pins für Aufzeichnung und Verbrauchsverlauf.
* Behoben: Nach einem gescheiterten WLAN-Versuch hatte der nächste weniger Anläufe, die Verbindung aufzubauen.
* Doku: README und `docs/NETWORK_RECOVERY.md` beschrieben noch eine Token-Abfrage für WLAN-Änderungen und Neustart. Sie ist seit 0.9.5 abgeschaltet, jeder im Heimnetz kann das Gerät bedienen.

## 1.0.0-beta.4 (2026-12-06)

* Behoben: Ein Telegramm mit einer sehr langen DIFE-Kette (ab dem neunten Erweiterungsfeld) löste im Parser eine Bitverschiebung über die Breite eines 32-Bit-Werts hinaus aus (undefiniertes Verhalten). Die betroffene Speichernummer wurde ohnehin nie über die ersten acht Stellen hinaus genutzt; der Parser liest die Kette jetzt sauber zu Ende. Auf der ESP32-Hardware war kein Absturz auslösbar, der Empfang und die Zählerfilterung waren nicht betroffen. Dank an den Hinweisgeber für die Analyse.

## 1.0.0-beta.3 (2026-12-06)

* Behoben: Ein Kommando über USB, das während des Starts ankam, brachte die Firmware zum Absturz. Im abgesicherten Modus stürzte schon `status` über USB jedes Mal ab, damit war der Recovery-Weg blockiert. Die Firmware antwortet jetzt in beiden Fällen.
* Behoben: Boards mit SD-Slot starteten ohne eingelegte Karte alle 1–2 Minuten neu (Heap-Beschädigung beim erneuten Einbinden, Fehler in Arduino-ESP32 2.0.17 umgangen).
* Abgesicherter Modus: Änderungen an Speicher- und E-Mail-Einstellungen werden wie bei MQTT und Display abgelehnt statt still nicht ausgeführt.
* `tools/wmbusscope.py` startet das Board unter Linux und macOS beim Öffnen des Ports nicht mehr neu, der Empfang läuft weiter. Vor dem ersten Kommando wartet das Werkzeug, bis die Firmware antwortet.
* TTGO LoRa32 V2.0 auf echter Hardware gestartet (Funkchip, Display, WLAN, USB). Empfang und SD Karte sind dort noch nicht geprüft.
* README: Hinweise für Linux (Portnamen, fehlendes `intelhex` im Python von PlatformIO).

## 1.0.0-beta.2 (2026-12-05)

Schwerpunkt ist die Geräteerkennung: Hersteller, Wasser, Wärme, Heizkostenverteiler, Rauchwarnmelder, Strom, Gas und Sensoren wurden gegen wmbusmeters geprüft, dazu kommen sechs weitere Boards und die ELL-Verschlüsselung. Wer die T3 Dateien aus beta.1 nutzt, sollte die neue `…-web.bin` flashen, dort kam die API-Beschreibung nur abgeschnitten an.

* Sechs weitere Boards mit dem gleichen 0,96 Zoll OLED: Heltec WiFi LoRa 32 V1, V2 und V3, LILYGO T3-S3 V1.x mit SX1262 oder SX1276 und LILYGO T3 V1.6.1 in der Ausführung mit TCXO. Die Pinbelegungen stammen aus den Unterlagen der Hersteller und wurden mit einer zweiten Quelle abgeglichen. Auf Hardware getestet ist keines davon, Rückmeldungen sind willkommen.
* Der SX1276 Treiber kann jetzt einen TCXO statt eines Quarzes nutzen (nötig für die T3 V1.6.1 TCXO Ausführung).
* Heltec V2 und V3 zeichnen wie der V4 im internen Flash auf (eigene Partitionstabelle für 8 MB).
* Hilfe: neuer Abschnitt „Unterstützte Boards“.
* Batterie je Zähler: angezeigt wird nur, was das Gerät selbst sendet (Restlaufzeit, Prozent, Spannung, Warnung). Statt „Batterie ok“ steht jetzt „kein Batteriealarm“, weil viele Geräte gar keinen Batteriestand senden.
* Batteriewarnungen aus den Statusflags der Hersteller werden erkannt, nicht mehr nur das Bit im Statusbyte. Das gilt für Weboberfläche, Display, E-Mail und Home Assistant. Die Bedeutung der Flags kommt aus den öffentlichen Treiberbeschreibungen von wmbusmeters (74 Gerätetypen).
* Neue Zeile „Herstellerstatus“ mit den Namen der gesetzten Flags.
* Home Assistant: neue Sensoren für Batterie in Prozent, Restlaufzeit und Spannung, sofern das Gerät sie sendet. „Batterie schwach“ berücksichtigt auch die Herstellerflags.
* QUNDIS Q heat 5.5: Monatsverbräuche aus dem Kurztelegramm werden jetzt angezeigt.
* Herstellerliste mit dem offiziellen DLMS-FLAG-Verzeichnis abgeglichen: alle 1591 bisherigen Kennungen sind dort registriert, 53 neuere kamen dazu (z. B. Apator Powogaz, Sagemcom Dr. Neuhaus, Heiman). Die Kennungen LUG, LGB und LGZ heißen jetzt „Landis+Gyr (heute EYKON)“.
* Gerätekatalog auf den aktuellen Stand von wmbusmeters gebracht: neue Familie XEE Technology (Stromzähler-Lesekopf), bei Techem MK Radio 4a entfällt die Kennung TCH 95 37 wie in wmbusmeters.
* Behoben: Home Assistant zeigte für Itron-Zähler (ITW) den Hersteller „ista“ und für die Kennung ENG „Engelmann“. Engelmann sendet als EFE, ENG ist ein anderer Hersteller. Kurznamen für weitere Kennungen derselben Hersteller ergänzt (z. B. HYD und SAP für Diehl, KAW für Kamstrup).
* Neu: Entschlüsselung der ELL-Verschlüsselung (AES-128-CTR) mit eigenem Schlüssel. Damit lassen sich Kamstrup Multical 21, flowIQ und Multical 403/603 auswerten. Geprüft mit einem echten Multical 21 Telegramm aus der Testsammlung von wmbusmeters (6,408 m³ wie dort).
* Wärme- und Kältezähler: Energie hat jetzt Vorrang vor dem Volumen, und Energie in MWh oder GJ (VIF-Erweiterung FB) zählt als Hauptwert. Vorher zeigte z. B. Kamstrup Multical das Volumen als Hauptwert. In Home Assistant ändert sich dadurch bei betroffenen Zählern die Einheit des Hauptsensors.
* BFW 240 Radio: Der Inhalt ist herstellereigen. Statt falscher Zahlen steht dort jetzt „Format nicht unterstützt“.
* Referenztest gegen wmbusmeters überarbeitet: Kabelgebundene M-Bus-Telegramme und Telegramme anderer Gerätetypen zählen nicht mehr gegen eine Familie, bereits entschlüsselte Testtelegramme werden mit verglichen. 59 statt 34 Gerätefamilien gelten jetzt als mit Referenztelegrammen getestet.
* Zähler hinter einem Funkaufsatz (z. B. Strom- und Gaszähler mit Funkmodul, Sensus iPERL, Diehl Hydrus und Sharky, Zenner Minomess, Relay PadPuls M2) werden jetzt wie bei wmbusmeters über die Kennung im Transportkopf erkannt. Adresse und Zählernummer bleiben die des Funktelegramms.
* Gaszähler: Der Stand als „unkorrigiert“ oder „im Normzustand“ gilt jetzt als Hauptwert (z. B. Itron Cyble Gas, Diehl Aerius, Apator Unismart, Elster). ABB B23 zeigt den Energiezähler jetzt als Hauptwert.
* Herstellerkennungen mit gesetztem obersten Bit werden wie bei wmbusmeters erkannt (z. B. Sanxing als KPL). Vorher galten sie als unbekannt.
* Sanxing S34U28: Entschlüsselung trotz abweichender Prüfbytes, wie in wmbusmeters.
* Rauchwarnmelder, Strom, Gas und Sensoren gegen wmbusmeters geprüft: Stufe 5 jetzt bei 71 Familien. Kompakttelegramme zählen im Referenztest getrennt und sind auf der Kompatibilitätsseite ausgewiesen.
* Neue Geräteliste [docs/GERAETE.md](docs/GERAETE.md): alle 140 Gerätefamilien nach Geräteart mit Prüfstand in Worten, dazu eine Übersicht im README. Beides entsteht automatisch aus dem Gerätekatalog. Mit einem echten Gerät geprüft ist weiterhin nur der QUNDIS Q water 5.5.
* Funk: Die Quelle der Funkparameter steht nicht mehr in der Profiltabelle, sondern als Hinweis beim Darüberfahren und im Kasten „Aktiv“. Die Tabelle passt damit auch auf schmalen Bildschirmen.
* README und Info-Seite nennen jetzt auch die Projekte, aus denen die Funkparameter stammen (SzczepanLeon/esphome-components, Kustonium/esphome-wmbus-bridge-rawonly, RadioLib).
* Behoben: Auf dem LILYGO T3 V1.x war das Dateisystem für die Weboberfläche zu klein geworden, `openapi.json` kam dort nur abgeschnitten an. Die Web-Dateien sind jetzt kleiner, und der Bau bricht ab, sobald sie nicht mehr in die 128 KB passen.

## 1.0.0-beta.1 (2026-12-05)

Erste öffentliche Version. Inhaltlich entspricht sie dem internen Entwicklungsstand 0.9.20 und bringt alles mit, was in den Abschnitten darunter beschrieben ist. Neu gegenüber 0.9.20 sind nur die Versionsnummer, dieses Changelog und fertige Firmware-Dateien zum Flashen ohne PlatformIO.

Warum Beta: Der Empfang läuft auf drei Boards im Alltag, aber der 24-Stunden-Dauertest steht noch aus, S1 und Updates über das Netzwerk fehlen, und im Funkbetrieb geprüft ist bisher vor allem der QUNDIS Q water 5.5. Rückmeldungen mit anderen Zählern und Boards helfen sehr.

## Interne Entwicklung vor der Veröffentlichung

Die folgenden Versionen sind in einem privaten Repository entstanden. Ihre einzelnen Commits enthalten Messdaten aus der Wohnung des Entwicklers und wurden deshalb nicht übernommen. Was sich geändert hat, steht hier zusammengefasst; die Begründungen stehen in [docs/dev/DECISIONS.md](docs/dev/DECISIONS.md) (D1 bis D40), die Messungen in [docs/dev/TEST_REPORT.md](docs/dev/TEST_REPORT.md).

### 0.9.18 bis 0.9.20 (4. Dezember 2026)
* Neuer Name wMBusScope und eigenes Logo (vorher MeterScope und kurz WMBusRadar)
* Info-Seite mit Version, Lizenz und allen verwendeten Komponenten, überarbeitete Hilfe
* Startlogo auf dem Display, eigener Einrichtungsbildschirm mit WLAN-Passwort und QR-Code
* Lizenz GPL-3.0-or-later

### 0.9.14 bis 0.9.17 (4. Dezember 2026)
* Status-LED mit Blinkmustern, Verbrauch und 7-Tage-Diagramm auf dem Display
* Tagesverlauf je Stunde, Dashboard mit wechselnden Ansichten
* Zeitzonenfehler bei der Aufzeichnung behoben
* Weniger Arbeitsspeicherspitzen beim Seitenaufbau auf dem T3

### 0.9.5 bis 0.9.13 (3. und 4. Dezember 2026)
* Unterstützung für den Heltec WiFi LoRa 32 V4 mit SX1262, beide Bestückungen des Funk-Frontends
* Empfang des SX1262 in mehreren Messreihen verbessert: Präambeldetektor, Filterbreite 187 kHz, Toleranz für ein gekipptes Bit im Frame-Typ, WLAN-Sendeleistung abhängig vom Empfangspegel
* Aufzeichnung im internen Flash für Boards ohne SD-Slot, Flash-Belastung gemessen und gesenkt
* WLAN-Einrichtung über das Geräte-WLAN repariert

### 0.9.0 bis 0.9.4 (2. und 3. Dezember 2026)
* Gerätekatalog mit 1591 Herstellerkennungen und 139 Gerätefamilien, Kompatibilitätsseite
* Decoder für QUNDIS, Techem und Ei Electronics, AES-Entschlüsselung mit eigenem Schlüssel je Zähler
* Hardwareerkennung, Meldung der verfügbaren Funktionen, zentraler Speicherplan
* Funkschnittstelle so umgebaut, dass weitere Funkchips dazukommen können

### 0.6.0 bis 0.8.0 (2. Dezember 2026)
* Zusatzwerte eigener Zähler: Stichtag, Monatswert, Fehlerdatum, Batterie und Störung
* Einstellbares Display mit Seitenauswahl, Nachtmodus und Taster
* Aufzeichnung auf SD-Karte mit Tageswerten und Verbrauchsverlauf
* E-Mail-Berichte und Warnungen

### 0.5.0 bis 0.5.2 (2. Dezember 2026)
* MQTT mit Home Assistant Discovery
* Zähler lassen sich direkt aus der Liste der Geräte in Reichweite übernehmen

### 0.1.0 bis 0.4.0 (1. Dezember 2026)
* Boardprofile, USB-Diagnose, Erkennung des SX1276
* Empfang von C1 und T1, CRC, Kopfdaten, Liste eigener Zähler, Ringpuffer
* Erster eigener Zähler empfangen und mit der Anzeige am Zähler abgeglichen
* Netzwerkverwaltung mit Bestätigung und Rückfall, REST API, WebSocket, Weboberfläche, Display
* Liste aller Geräte in Reichweite, Verbrauchswerte aus unverschlüsselten Telegrammen
