# wMBusScope (vormals WMBusRadar, MeterScope) – verbindliche Projektspezifikation für Claude Code

> Revision 2 – vollständige Spezifikation einschließlich Referenzgerät und konkreter Live-Teststrategie.

> **Nutzerentscheidungen vom 01.12.2026 (gehen den folgenden Abschnitten vor, Details in `docs/dev/DECISIONS.md` D10/D11):**
> 1. *Geräteliste:* Alle empfangenen wM-Bus-Geräte in Reichweite werden mit Kopfdaten (ID, Hersteller, Medium, Version, Modus, Verschlüsselungsstatus, RSSI, Anzahl, letzte Sichtung) in UI/API angezeigt, damit weitere eigene Zähler gefunden und per Klick übernommen werden können. Nur RAM, nach Neustart leer, keine Rohdaten/Nutzdaten fremder Geräte, keine Weitergabe an MQTT/Logs. Abschaltbar. Telegrammspeicherung, Statistik und Rohdaten weiterhin nur für eingetragene Zähler. Verbrauchswerte werden für **alle** Geräte aus unverschlüsselten Telegrammen dekodiert und angezeigt (Entscheidung D12), ebenfalls nur im RAM und ohne Weitergabe an MQTT/Logs/KI-Ausgaben.
> 2. *Zugriff im LAN:* Standardmodus „offen“ – Dashboard und normale Bedienung ohne Token im lokalen Netz. WLAN-Änderungen, Netzwerk-Reset, Neustart und Änderung des Zugriffsmodus verlangen weiterhin das API-Token. Modus „Token erforderlich“ bleibt wählbar.
> 3. *Name (04.12.2026, D34/D37):* Das Produkt heißt **wMBusScope** (genau diese Schreibweise: kleines „w“, großes „M“, „B“ und „S“). „MeterScope“ ist anderweitig vergeben, der Zwischenname „WMBusRadar“ wurde verworfen. Wo diese Spezifikation „MeterScope“ nennt, gilt wMBusScope; das CLI heißt `tools/wmbusscope.py`. Kleingeschriebene Kennungen (Hostname `wmbusscope-xxxx`, MQTT-Präfix `wmbusscope`) bleiben klein. Interne Kennungen (NVS-Namensräume `ms_*`, Ordner `/meterscope` auf SD/Flash, MQTT-Node-ID `meterscope_<mac>`) bleiben aus Kompatibilitätsgründen.
> 4. *Hilfe und Info (04.12.2026, D38):* Bei **jeder** Änderung an Firmware, Weboberfläche, Bibliotheken oder Bedienung prüfen, ob die Seiten „Hilfe“ (`renderHelp`) und „Info“ (`renderInfo`, Konstanten `ABOUT`/`THIRD_PARTY`, Bibliotheksversionen passend zu `platformio.ini`) in `web/app.js` noch stimmen, und sie im selben Commit mit anpassen.

## 1. Auftrag und Ziel

Entwickle eine vollständig funktionsfähige, mobile, lokale Wireless-M-Bus-Diagnoseplattform auf einem vorhandenen LILYGO T3 LoRa32 (868 MHz). Ziel ist zunächst der passive Empfang und die Analyse des eigenen Kaltwasserzählers QUNDIS Q water 5.5, anschließend der dauerhafte Betrieb als Gateway für Home Assistant. Das Produkt soll als eigenständiges, bedienerfreundliches Gerät mit OLED, responsiver Weboberfläche, dokumentierter Maschinen-API und optionalem Akkubetrieb funktionieren. Kein Cloud-Zwang, keine Internetabhängigkeit der Firmware.

Du bist für Implementierung, Build, Flash, Tests, Dokumentation und iterative Fehlerbehebung verantwortlich. Liefere keine bloße Demo, keine Mock-API und keine simulierten Messwerte im Produktivbetrieb. Arbeite schrittweise, aber mit dem Ziel des vollständigen Programms. Dokumentiere offene Punkte und tatsächlich nachgewiesene Hardwarefunktionen. Bei fehlender Hardware oder Berechtigungen keine Erfolge behaupten.

### Entwicklungsumgebung

- Windows 11, VS Code, Claude Code, PlatformIO, C++ und Arduino-Framework.
- Python 3 als lokales Diagnose- und Automatisierungswerkzeug; pyserial für USB.
- Vorhandenes LILYGO T3 LoRa32, 868 MHz; genaue Revision und Funkchip noch unbekannt.
- Später optional Debian-LXC unter Proxmox, vorhandener EMQX-Broker, Home Assistant.
- Versionsverwaltung Git, reproduzierbare Builds, dokumentierte und fixierte Abhängigkeiten.

## 2. Nicht verhandelbare Architekturregeln

**Der Funkempfang hat jederzeit höchste Anwendungspriorität.** Webserver, WLAN, OLED, MQTT, Dateisystem, SD-Karte, API, Logging und CLI sind nachrangig. Keine Komfortfunktion darf die Funkverarbeitung blockieren. Sicherheits- und systemkritische ESP-IDF-Tasks dürfen nicht durch unkontrollierte Prioritäten oder Busy-Loops ausgehungert werden.

- Empfangspfad: Radio-IRQ → zeitkritische Radioverarbeitung → begrenzte Queue → Parser/CRC/Filter → Ringpuffer → unabhängige Verbraucher (API, WebSocket, MQTT, Storage, OLED).
- ISR nur für minimale Signalisierung (ISR-sichere Task-Notification/Queue); keine SPI-Transfers, Heap-Allokationen, String-Formatierung, Serial-Ausgabe oder Netzwerkoperationen in der ISR.
- Radio-Task exklusiver Eigentümer des Transceivers; FIFO rechtzeitig leeren, Empfang nach Telegramm sofort wieder aktivieren, keine langen kritischen Abschnitte. Treiberspezifische Anforderungen an FIFO und Timing prüfen.
- Vorallokierte Empfangspuffer und begrenzte Queues; keine dynamischen Allokationen im zeitkritischen Pfad. Keine unbeschränkten Container oder Logs.
- Bei Dual-Core-ESP32 Radio-Task möglichst vom WLAN-Lastschwerpunkt trennen; Core-Affinität, Prioritäten und Stackgrößen anhand des tatsächlichen Arduino/ESP-IDF-Setups und Messungen wählen. Keine pauschale Annahme über Core-Zuordnung.
- Bei gemeinsamem SPI-Bus von Radio und SD: Radio bevorzugen, SD-Transaktionen begrenzen; falls das nicht verlässlich funktioniert, SD während des Scans deaktivieren oder separate SPI-Busse nutzen, sofern Hardware erlaubt. Kein lang gehaltener Mutex im Empfangspfad.
- Keine blockierenden HTTP-Handler, reconnect-Schleifen, delay()-Warteketten, synchronen DNS-Auflösungen oder Dateizugriffe im Radio-Task. Änderungen am Radio ausschließlich über validierte Befehlsqueue und kontrollierte Zustandsübergänge.
- Bei Überlast zuerst WebSocket-Updates, UI-Refresh, Debug-Logs und persistentes Logging drosseln oder verwerfen; Empfang priorisieren. Verluste transparent zählen, niemals still verschweigen.
- WLAN-Ausfall, fehlender MQTT-Broker, fehlende SD und langsame Browser dürfen den Scanner nicht stoppen.
- Flash-Schreibvorgänge (NVS, LittleFS, OTA) können systemweite Latenzen verursachen. Minimieren, bündeln und messen. OTA und unvermeidbar störende Operationen als expliziten Wartungszustand mit sichtbarer Empfangsunterbrechung behandeln; keine Garantie lückenlosen Empfangs während Flash-Erase/OTA.
- Watchdogs aktiv lassen. Fehlerzustände und Recovery implementieren; keine Neustartschleifen.

## 3. Hardwareerkennung und Boardprofile

Zuerst vorhandene Projektdateien prüfen. COM-Ports ermitteln, MCU/Flash/PSRAM soweit möglich auslesen, vorhandene Firmware nicht ungefragt überschreiben, falls sie erhaltenswert ist. Vor dem ersten Flash auf das Zielgerät sicherstellen, dass der richtige Port ausgewählt ist; bei mehreren Kandidaten nachfragen.

Unterstütze über getrennte PlatformIO-Environments und eine Hardwareabstraktion die relevanten LILYGO/TTGO LoRa32-Revisionen (klassische T3/LoRa32 einschließlich V1.x, V2.x, T3 V1.6/V1.6.1 sowie T3-S3-Varianten mit SX1276/SX1262), soweit Herstellerunterlagen und Treiber dies belegen. Keine erfundenen Board-IDs. Initialer Fokus: klassischer ESP32 mit SX1276 in EU868-Ausführung. Andere Profile nur als getestet kennzeichnen, wenn tatsächlich geprüft.

- Hersteller-Pinouts und Schaltpläne verwenden; SPI, CS, RESET, DIO, BUSY, TCXO, RF-Switch, OLED/I²C, SD, Batterie-ADC und eventuelle Taster pro Boardprofil dokumentieren.
- MCU und Funkchip-Familie soweit möglich per Diagnose erkennen; exakte Revision und RF-Matching lassen sich nicht zuverlässig automatisch bestimmen. Keine beliebigen GPIOs blind als Ausgänge schalten. Bei Mehrdeutigkeit manuelle Profilauswahl.
- Hardwarediagnose mit Einzelstatus: MCU, Flash, PSRAM, Radio-SPI, Funkchip, OLED, SD, WLAN, Resetursache, Heap, Stack-Reserven. Optionale Hardwarefehler dürfen Kernfunktion nicht blockieren.
- SX1276/SX1262 sind separate Treiberpfade. SX1278/433 MHz und reine 2,4-GHz-Varianten nicht als geeignet ausgeben.
- Funk ausschließlich RX. Keine Sendefunktion, kein Jamming, keine Zählerparametrierung. WLAN bleibt natürlich bidirektional.

## 4. Funkempfang und Wireless M-Bus

Verwende etablierte Implementierungen, prüfe aktuelle Quellcodes, Lizenz, tatsächliche Chip-/Modusunterstützung und Arduino-Kompatibilität. Kandidaten: RadioLib, wmbus1276, SzczepanLeon/esphome-components, Kustonium/esphome-wmbus-bridge-rawonly, wmbusmeters, offizielles LILYGO LoRa-Series Repository. ESPHome-Komponenten ggf. als Referenz, nicht ungeprüft als Arduino-Bibliothek einbinden. Keine Vermischung von LoRaWAN und wM-Bus.

### Zielprotokolle

- C1 zuerst, danach T1 und S1 soweit tatsächlich implementierbar und validierbar. C1/T1 bei 868,95 MHz, S1 bei 868,30 MHz als Ausgangsprofile. Datenrate, Frequenzhub, Bandbreite, Sync, Bitkodierung und Frameformat aus belastbaren Spezifikationen bzw. getesteten Referenztreibern übernehmen, nicht raten.
- C1 Frame A/B, T1 3-aus-6 und S1 Manchester/Framevarianten entsprechend unterstützter Implementierung verarbeiten. Je Modus und Chip Capability-Matrix ausgeben. Nicht unterstützte Profile in UI/API sichtbar deaktivieren.
- Paketlängen, FIFO-Verhalten, CRC-Blöcke und ggf. vom Treiber entfernte CRC-Bytes korrekt behandeln. CRC-Status `valid`, `invalid`, `not_checked` unterscheiden. Keine pauschale Hardware-CRC als Ersatz für wM-Bus-CRC.
- Telegramme mit Längenprüfung, Bounds-Checks, robustem Parser und expliziter Angabe des Rohdatenformats verarbeiten.
- Ein Transceiver empfängt nur das jeweils eingestellte Profil bzw. nachweislich gleichzeitig unterstützte Modi. Kein angeblicher lückenloser Multimode-Scan bei Profilwechsel. Optional zeitgesteuerter Profilwechsel mit Dwell-Zeit, Statistik und offengelegten Empfangslücken; Standard ist kontinuierlicher Empfang eines Profils.
- Funkparameter zur Laufzeit lesbar und kontrolliert änderbar: Profil, Frequenz, Datenrate, Frequenzhub, RX-Bandbreite, Sync-Word, RSSI-Schwelle, Scanmodus/Dwell-Zeit. Nur unterstützte Kombinationen innerhalb des RX-Hardwarebereichs zulassen. Standardprofile schützen, Expertenparameter gesondert darstellen; Rücksetzen auf validiertes Profil ermöglichen.

### QUNDIS-Zielgerät

Datenblatt Q water 5.5 (04.06.2024): C-Mode 868,95 MHz, S-Mode 868,30 MHz; optional OMS Security Mode 5/Profile A. C-Mode Walk-by 112 s von 08–18 Uhr, AMR 450 s ganztägig. S-Mode Walk-by 128 s in eingeschränkten Auslesezeiträumen, AMR 4 h ganztägig. Die tatsächliche Konfiguration des eingebauten Zählers ist unbekannt. Ein kurzer Scan ohne Treffer beweist weder einen Defekt noch fehlenden Funk. Plane C1-Messungen über mehrere volle Intervalle (z.B. 20–30 min), S1-Messungen bei Bedarf über mehrere Stunden. Keine Wasserentnahme zur Erzwingung von Telegrammen voraussetzen.

### Konkretes Referenzgerät (Foto vom 01.12.2026)

Das tatsächlich installierte Gerät ist ein QUNDIS Q water 5.5 beim Nutzer. Folgende Angaben stammen vom fotografierten Typenschild bzw. Display und sind keine aus Funktelegrammen bestätigten Werte:

| Feld | Wert |
|---|---|
| Zählernummer / erwartete Geräte-ID | `12345678` |
| Typ | `WME5-000T-1011` |
| Aufgedruckte Versionskennzeichnung | `00V00` (nicht mit dem Link-Layer-Versionsbyte gleichsetzen) |
| Referenzanzeige | `0.077 m³` = 77 Liter, Momentaufnahme, kein aktueller Live-Wert |
| Kennzeichnung | weitere Aufdrucke vom Typenschild (hier nicht wiedergegeben) |
| Durchfluss / Temperatur | Q3 2,5 m³/h, T30, Kaltwasser |
| Einbaulänge | 110 mm |
| Schutz / Druck | IP65/IP68, MAP16 |
| Optische Schnittstelle | IR; nicht Bestandteil der aktiven Tests am Zähler |
| Aktiver Funkmodus / Verschlüsselung / AES-Key | unbekannt / unbekannt / nicht vorhanden |

Erwartete BCD-ID im üblichen Little-Endian-Link-Layer: `78 56 34 12`. Erwartete Herstellerkennung QDS: `0x4493`, auf dem Übertragungsweg üblicherweise `93 44`. Erwartete zusammenhängende Folge `93 44 78 56 34 12` ausschließlich als Diagnosehypothese verwenden. Nicht durch beliebige Suche nach einer Bytefolge im Payload identifizieren: Adresse aus validiertem Frameheader parsen, CRC und Adressfelder prüfen und mit dem Typenschild abgleichen. Abweichende Hersteller-/Versions-/Mediumfelder nicht erfinden; bei Abweichung Zuordnung manuell verifizieren.

Die Zählernummer ist als konfigurierbarer eigener Zählereintrag beim ersten Setup vorzuschlagen, nicht fest in Parser, Treiber oder Firmwarelogik zu kodieren. Andere Installationen müssen ohne Rebuild konfigurierbar sein. Keine fremden Zähler dauerhaft speichern. Die optische Anzeige von 77 Litern ist kein Beweis, dass Funk aktiv ist oder dass eine bestimmte Verschlüsselung eingestellt wurde. Wenn FC/FS am Display sichtbar sind, als zusätzliche Beobachtung dokumentieren; tatsächlichen Funkmodus mit Empfang belegen.

### Konkreter Ablauf für die erste Live-Analyse

1. Boardprofil anhand Herstellerunterlagen und physischer Revision bestätigen; COM-Port, Funkchip und Antenne prüfen. USB-Diagnose und Funkinitialisierung dokumentieren.
2. Eigenen Zähler `12345678` in die Whitelist aufnehmen, Antenne nahe dem eigenen Zähler positionieren, C1 kontinuierlich bei 868,95 MHz einstellen. Empfang ohne Weblast zunächst per USB überwachen.
3. Messung mindestens über mehrere AMR-Intervalle (z.B. 30 Minuten) durchführen; am Abend keine Walk-by-Telegramme voraussetzen. Bei ausbleibendem Empfang Hardware, IRQ, Frequenzprofil und Parser getrennt untersuchen; danach ggf. S1 über mindestens ein vollständiges vierstündiges AMR-Intervall plus Reserve, besser mehrere Intervalle. Nur tatsächlich unterstützte Profile testen.
4. Beim ersten eigenen gültigen Frame Zeitstempel, vollständige Adresse, RSSI, CRC, Profil, Länge, Frameformat, CI und Security Mode soweit erkennbar dokumentieren. Unbekannte Nutzdatenformate eigener Frames als solche kennzeichnen und begrenzt lokal aufzeichnen. Empfang nicht mit erfolgreicher Nutzdatendekodierung verwechseln.
5. Lokalen Decoder mit autorisierten eigenen Frames testen. Bei verschlüsseltem Frame ohne bereitgestellten Schlüssel `key_required` anzeigen; keine Schlüsselsuche oder Umgehung von Zugriffsschutz. Nach Erhalt eines legitimen Schlüssels Verbrauchswert mit zeitnah abgelesenem Display vergleichen; Einheit und Skalierung prüfen.
6. Dieselbe Empfängerkonfiguration unter WebSocket-/HTTP-/WLAN-/Speicherlast prüfen. Ergebnisse samt Messdauer und tatsächlicher Stichprobengröße in `docs/dev/ANALYSIS.md` dokumentieren. Keine absolute Empfangsquote aus unbekannter Anzahl ausgesendeter Frames ableiten.

### Telegrammdaten

Für autorisierte eigene Zähler: monoton steigende Sequenznummer, Boot-ID, Empfangszeit (UTC falls synchronisiert, ansonsten monotone Uptime + Zeitqualitätsflag), Hersteller, Geräte-ID als String einschließlich führender Nullen, Version, Medium, Profil, Frequenz, RSSI soweit verfügbar, Länge, Frameformat, CRC-Status, CI-Feld, erkennbarer Security Mode, Decoderstatus, eigene HEX-Rohdaten. Unbekanntes als null/unknown, nicht erfinden. Identifikation anhand vollständiger verfügbarer Geräteadresse (Hersteller, ID, Version, Medium); Zählernummer mit Geräte-ID abgleichen. Empfangszähler, letzte Sichtung, Intervall min/max/Median und RSSI-Verlauf pro autorisiertem Gerät. Wiederholungen nicht unbemerkt löschen; Duplikatmarkierung optional.

## 5. Datenschutz und sichere Auslesung

- Nur passiver Empfang; keine Änderungen am abrechnungsrelevanten Zähler. Keine Schlüsselsuche, Umgehung von Zugriffsschutz oder Entschlüsselung fremder Zähler.
- Onboarding: eigene Zählernummer(n) und optional Hersteller/Medium hinterlegen; standardmäßig keine Speicherung oder Weiterleitung fremder Rohtelegramme, IDs oder Verbrauchsdaten. Nicht passende Frames nach minimaler lokaler Headerprüfung verwerfen; für unzugeordnete Frames nur aggregierte Empfangszähler ohne Identifikatoren. Keine fremden Daten in Logs, UI, MQTT oder KI-Ausgaben.
- Entschlüsselung nur mit legitim bereitgestelltem gerätespezifischem Schlüssel; Mode 5 nicht mit unverschlüsselten Daten verwechseln. Proprietäre oder unbekannte Formate als solche markieren. Decoder vorzugsweise lokal auf Host/LXC via wmbusmeters; ESP32-Decoding optional, nur wenn getestet und ohne Timing-Nachteile.
- AES-Schlüssel, WLAN-Passwörter und API-Tokens nie in Logs, Git, Diagnoseexport, WebSocket oder Claude-Kontext ausgeben. Konfigurations-GET liefert nur redigierte Daten; Schlüssel lokal und separat provisionieren. NVS allein ist kein sicherer verschlüsselter Tresor; Schutzgrenzen dokumentieren.
- Lokale API authentifizieren, AP mit individuellem starkem Passwort sichern, sensible Aktionen zusätzlich schützen. Kein WAN-Portforwarding, kein UPnP. Bei HTTP ohne TLS ausdrücklich auf vertrauenswürdiges lokales Netz beschränken; optionale TLS-/Reverse-Proxy-Lösung dokumentieren. Keine universellen Default-Passwörter.

## 6. Firmware-Zustände und Datenhaltung

Zustände: BOOT, SELF_TEST, IDLE, SCANNING, RECONFIGURING, DEGRADED, MAINTENANCE, ERROR. WLAN-Zustand getrennt vom Funkzustand. Beim Boot Radio möglichst früh starten; Netzwerk asynchron initialisieren. Konfigurierbarer Autostart, Default nach erfolgreicher Hardwarediagnose aktiv.

- Begrenzter RAM-Ringpuffer eigener Telegramme, Größe anhand Heap/PSRAM ermitteln, konfigurierbar innerhalb sicherer Grenzen. Sequenzbasierte Abfrage, älteste/neuste ID, Overrun-Zähler.
- NVS/Preferences für versionierte Einstellungen mit Validierung, Migration, Werkseinstellungen und Last-Known-Good-Konfiguration. Schreibvorgänge nur bei explizitem Speichern bzw. notwendiger Änderung, nicht bei jedem Paket.
- LittleFS für Webassets und ggf. kleine Dateien; SD optional für rotierendes JSONL/CSV-Logging eigener Telegramme. Speicherlimit, freier Platz, Fehlerstatus, sichere Rotation und Export. SD-Ausfall → RAM weiter nutzen. Kein automatisches Formatieren ohne Nutzerfreigabe.
- Ereigniszähler: IRQ, RX-Versuche, vollständige Frames, CRC-Fehler, unbekannte Formate, fremde Frames (aggregiert), eigene Frames, Queue-/Ringbuffer-Verluste, FIFO-Overruns, maximale Queue-Tiefe, maximale IRQ-zu-Service-Latenz soweit messbar, Reinitialisierungen, WLAN-/MQTT-Reconnects, Heap-Minimum und Task-Stack-Reserven.

## 7. WLAN und Netzwerkkonfiguration – vollständig über WebUI

Unterstütze STA, AP und AP+STA, mit verständlichem Einrichtungsassistenten. Bei Erststart ohne gültige Konfiguration geschützten Setup-AP bereitstellen (z.B. MeterScope-XXXX), lokale Standardadresse 192.168.4.1 soweit kein Konflikt. WLAN-Verbindungsversuche asynchron und begrenzt, mit Backoff. Funk läuft unabhängig weiter.

### Einstellbare Parameter

| Bereich | Felder und Verhalten |
|---|---|
| STA | SSID (Scanliste mit RSSI und Verschlüsselung, manuelle Eingabe für versteckte SSID), Passwort, DHCP oder statische IPv4 |
| Statisch | IP-Adresse, Subnetzmaske bzw. Präfix, Gateway, primärer und sekundärer DNS; Validierung von IPv4, Maske, Netz-/Broadcastadresse, Gateway im Subnetz, optionalem DNS |
| DHCP | Automatisch bezogene IP, Gateway, Maske und DNS anzeigen; statische Eingabefelder ausblenden/deaktivieren |
| AP | Aktivierung, SSID, Passwort, Kanal soweit unterstützt, IP/Subnetz; Überschneidungen mit STA-Netz erkennen |
| Allgemein | Hostname (z.B. meterscope), mDNS optional, NTP-Server, Zeitzone für UI, automatische Wiederverbindung, AP-Fallback |

- Anzeige der tatsächlichen Netzparameter getrennt von gespeicherter Sollkonfiguration: IP, MAC, SSID, RSSI, Verbindungsstatus, DHCP/statisch, Gateway, DNS, Hostname, AP-Clients.
- Formulare mit Feldvalidierung sowohl im Browser als auch auf dem ESP32. Passwort standardmäßig maskiert; leeres Passwortfeld bei bestehender Konfiguration bedeutet unverändert, bewusstes Löschen gesondert bestätigen.
- Aktionen: WLAN suchen, Verbindung testen, speichern, anwenden, abbrechen, vorherige Einstellungen wiederherstellen, Netzwerkkonfiguration zurücksetzen. WLAN-Scan nicht im zeitkritischen Funkpfad; bei messbarer Beeinträchtigung begrenzen/verschieben.
- Änderungen transaktional: Kandidatenkonfiguration validieren, persistente letzte funktionierende Konfiguration behalten, neue Verbindung asynchron testen. Nach Wechsel der IP neue Adresse/Hostname anzeigen; Bestätigung über neue Verbindung innerhalb eines konfigurierbaren Zeitfensters (z.B. 120 s). Bei Ausbleiben Rückfall auf Last-Known-Good bzw. geschützten Setup-AP. Im AP+STA-Modus bestehende Bedienverbindung möglichst erhalten; Kanalwechsel/Client-Trennung transparent ankündigen.
- Neustartfestigkeit: bestätigte Netzparameter bleiben erhalten. Nicht bestätigte Konfiguration nach Reset sicher zurückrollen. Fehlerhafte statische IP darf nicht dauerhaft aussperren. IP-Konflikterkennung soweit möglich, keine Garantie bei ausgeschalteten Hosts; manuelle Korrekturmöglichkeit.
- Recovery ohne Netzwerk via USB-CLI; optional dokumentierter Hardwaretaster, falls Boardprofil ihn sicher unterstützt. Netzwerkreset darf Zählerliste und andere Einstellungen nicht löschen.

## 8. REST-API und Live-Schnittstellen für Claude Code

API-first: UI und externe Tools benutzen dieselben validierten Anwendungsdienste. Versionierter Namensraum `/api/v1`. JSON, klare Schemas, stabile Feldnamen, dokumentierte Einheiten, HTTP-Statuscodes, strukturierte Fehler (`code`, `message`, `details`, `request_id`). Begrenzte Requestgröße, Rate Limits, Timeout, Pagination, Authentifizierung und keine blockierenden Messungen in HTTP-Handlern. Lange Aktionen als Jobs mit `202 Accepted` und Statusabfrage; keine unbeschränkte Parallelität.

| Methode | Pfad relativ zu /api/v1 | Aufgabe |
|---|---|---|
| GET | /system | MCU, Boardprofil, Firmware, Build, Uptime, Boot-ID, Speicher |
| GET | /capabilities | Unterstützte Funkmodi, Schnittstellen und Hardwarefunktionen |
| GET | /status | Funk-, Netzwerk-, MQTT-, Speicher- und Systemzustand |
| GET | /health | Health-Status, Fehler und Warnungen |
| GET | /diagnostics | Messwerte, Queue-Tiefen, Latenzen, Verluste, Resetursache |
| POST | /diagnostics/selftest | Nichtdestruktiven Selbsttest starten |
| GET | /radio | Aktive und gespeicherte RF-Konfiguration |
| GET | /radio/profiles | Verfügbare, validierte Funkprofile |
| PUT | /radio | Validierte Kandidatenparameter anwenden |
| POST | /radio/defaults | Standardprofil wiederherstellen |
| POST | /radio/save | Aktive Konfiguration persistent speichern |
| POST | /scan/start | Empfang starten (idempotent) |
| POST | /scan/stop | Empfang stoppen (idempotent) |
| GET | /scan/status | Profil, Laufzeit, Empfangszähler, Empfangslücken |
| GET | /meters | Autorisierte eigene Zähler und Empfangsstatistik |
| POST | /meters | Eigenen Zähler zur Whitelist hinzufügen |
| PUT | /meters/{id} | Zählerkonfiguration ändern |
| DELETE | /meters/{id} | Zähler aus Whitelist entfernen |
| GET | /telegrams | Eigene Telegramme mit `after_seq`, `limit`, `meter_id` |
| GET | /telegrams/{seq} | Ein eigenes Telegramm, falls noch vorhanden |
| GET | /statistics | Aggregierte Empfangs- und Qualitätsstatistik |
| GET | /logs | Redigierte Systemlogs, paginiert |
| GET | /network | Redigierte Sollkonfiguration und aktuelle Verbindungsdaten |
| POST | /network/scan | WLAN-Suche asynchron starten |
| PUT | /network | Netzwerkkandidat validieren und anwenden |
| POST | /network/confirm | Kandidaten als funktionierend bestätigen |
| POST | /network/rollback | Vorherige Netzkonfiguration wiederherstellen |
| GET | /storage | Speicherstatus, Kapazität, Loggingzustand |
| GET | /captures | Liste eigener Aufzeichnungen |
| GET | /captures/{id}/download | Streaming-Export eigener Aufzeichnung |
| POST | /capture/start | Zeitlich begrenzte oder manuelle Aufzeichnung starten |
| POST | /capture/stop | Aufzeichnung beenden |
| GET | /jobs/{id} | Asynchronen Jobstatus abfragen |
| GET | /mqtt | Redigierte MQTT-Konfiguration und Zustand |
| PUT | /mqtt | MQTT-Einstellungen ändern |
| POST | /system/restart | Kontrollierten Neustart auslösen |
| GET | /openapi.json | Maschinell lesbare API-Beschreibung |

WebSocket `/ws/live`: authentifizierter Live-Stream mit typisierten Ereignissen `telegram`, `status`, `statistics`, `warning`, `job`, `gap`. Events mit Schema-Version, Boot-ID und Sequenznummer. Begrenzte Warteschlange pro Client; langsame Clients verlieren UI-Events oder werden getrennt, nie Radioframes wegen eines blockierten Socket-Sends. Wiederverbindung mit REST-Nachladen aus dem Ringpuffer und expliziter Gap-Meldung. Heartbeat und Backpressure. Alternativ SSE nur wenn sinnvoll; kein doppelter Aufwand ohne Nutzen.

Beispielantwort (rein illustrativ; nur die Zählernummer stammt vom Typenschild, kein tatsächlicher Empfang):

```json
{
  "schema_version": 1,
  "boot_id": "example-boot",
  "seq": 42,
  "received_at_utc": null,
  "uptime_ms": 124123,
  "time_quality": "unsynced",
  "meter_id": "12345678",
  "manufacturer": "QDS",
  "mode": "C1",
  "frequency_hz": 868950000,
  "rssi_dbm": -48,
  "crc_status": "valid",
  "security_mode": 5,
  "decode_status": "key_required",
  "raw_hex": null
}
```

Implementiere außerdem einen seriellen, newline-delimited JSON-Kanal (USB, standardmäßig 115200 Baud) mit Request-ID und Antworttypen. Diagnoseausgaben und Protokollantworten trennbar halten. Kommandos für Status, Hardwarediagnose, WLAN-Recovery, Scan, Radio, Logs und Zugriff auf eigene Telegramme. Kein Shell-Zugang auf dem ESP32. Serial-Port exklusiv öffnen; PlatformIO-Monitor und Python dürfen nicht gleichzeitig denselben Port beanspruchen.

## 9. Lokales Python-CLI als Werkzeug für Claude

Erstelle `tools/wmbusscope.py` mit verständlicher Hilfe, JSON-Ausgabe, maschinenlesbaren Exitcodes, Timeouts und robustem Fehlerhandling. Transport per HTTP oder USB, explizite Zielauswahl. mDNS optional; IP und COM-Port als verlässliche Alternativen. Token per lokaler Umgebungsvariable/geschützter Konfiguration, nie im Repository.

```text
python tools/wmbusscope.py discover
python tools/wmbusscope.py ports
python tools/wmbusscope.py status --json
python tools/wmbusscope.py diagnostics --json
python tools/wmbusscope.py scan start
python tools/wmbusscope.py radio profiles
python tools/wmbusscope.py radio set --profile C1
python tools/wmbusscope.py meters list
python tools/wmbusscope.py capture --duration 1800 --output captures/test.jsonl
python tools/wmbusscope.py analyze captures/test.jsonl
python tools/wmbusscope.py logs --limit 50
python tools/wmbusscope.py network status
python tools/wmbusscope.py scan stop
```

Optionale Flags `--host`, `--port`, `--transport`, `--timeout`, `--json`. Capture-Prozess lokal eigenständig mit sauberem Stop und periodischer Zusammenfassung. Claude liest begrenzte Statistiken und eigene Telegramme bedarfsgerecht; kein endloser Terminalstream im Modellkontext. Lokaler Decoderadapter für wmbusmeters, ggf. Windows via WSL oder später Debian-LXC; keine Annahme, dass WSL installiert ist. Schlüssel nicht in Kommandozeilenargumenten oder Modellkontext übertragen. MCP erst optional als dünner Wrapper um die stabile CLI/API; kein MCP-Zwang für das MVP.

## 10. Weboberfläche – vollständige Bedienung am PC und Smartphone

Entwickle eine moderne, technisch hochwertige, responsive WebApp auf dem ESP32. Zielgruppe sind technisch interessierte Anwender und Servicetechniker. Kein generisches Admin-Template, keine überladenen Karten oder unnötigen Animationen. Klare Typografie, kompakte Tabellen, gut sichtbare Zustände, verständliche deutschsprachige Beschriftungen. Dark/Light-Modus optional, Systempräferenz beachten. HTML/CSS/Vanilla-JS oder ähnlich schlanke Lösung; keine CDN-Abhängigkeit, alle Assets lokal und komprimierbar. Mobile Navigation, Tastaturbedienbarkeit, lesbare Kontraste, Touch-Ziele, sinnvolle Lade-/Leer-/Fehlerzustände. Daten nur inkrementell aktualisieren; UI-Refresh begrenzen, keine Vollseitenreloads für Live-Daten.

### Seiten und Funktionen

1. **Dashboard:** Funkstatus, Empfangsprofil, Frequenz, eigene RX-Anzahl, CRC-Statistik, letzter Empfang, RSSI, Empfangsintervall, WLAN, Uptime, Akku sofern messbar. Warnungen bei Bufferverlusten, ungültiger Zeit, Radiofehlern und Speicherproblemen. Eindeutige Scan-Start/Stop-Steuerung.
2. **Eigene Zähler:** Whitelist pflegen, Namen, ID, Hersteller, Medium, letzter Empfang, Anzahl, Verschlüsselungs-/Decoderstatus. Fremde Geräte ausschließlich aggregiert darstellen. Such- und Sortierfunktionen für eigene Zähler.
3. **Live-Telegramme:** pausierbare Anzeige (Pausieren der Anzeige stoppt NICHT den Funk), Filter für eigene ID/Modus/CRC/Zeitraum, Paginierung, Detailansicht mit HEX und Feldinterpretation, Kopieren und Export, Live-Zustand und verlorene UI-Ereignisse. Empfangszeit und Zeitqualität anzeigen.
4. **Funkkonfiguration:** Auswahl validierter Profile, Expertenmodus mit Einheiten und Wertebereichen, verständliche Hinweise zu Auswirkungen; Anwenden versus dauerhaft Speichern klar trennen. Status der tatsächlich aktiven Konfiguration anzeigen. Kontrollierte Rückkehr zu Standardprofilen, Unterstützung je Chip sichtbar.
5. **Analyse und Statistik:** RSSI-Verlauf, zeitliche Empfangsverteilung, gemessene Sendeintervalle, CRC-Fehler, Empfangs- und Queue-Verluste. Zeitraumwahl; keine erfundenen Daten oder Interpolationen, die reale Empfangslücken verbergen.
6. **Netzwerk:** vollständige Funktionen aus Abschnitt 7; eigener Einrichtungsassistent, WLAN-Scan, DHCP/statische IPv4, Gateway, Maske, DNS, AP/STA, Hostname und Recovery. Änderungen mit klarer Rückmeldung und Countdown bis Rollback.
7. **Aufzeichnungen:** Start/Stop, Dauer, Dateiliste, Größe, Export, Speicherzustand, Löschbestätigung und Rotationsregeln. Verfügbares RAM-/SD-Logging erklären.
8. **MQTT / Home Assistant:** Broker, Port, Authentifizierung, TLS soweit verfügbar, Topic-Präfix, Client-ID, Testverbindung, Discovery-Option, Aktivierung und aktueller Status. Geheimnisse maskieren.
9. **System / Diagnose:** Firmwareversion, Board, Radio, Resetursache, freier/minimaler Heap, Stackreserven, Queue-Wasserstände, RX-Latenzen, redigierte Logs, Selbsttest, OTA, Neustart, Netzwerkreset und getrennte Werkseinstellungen. Destruktive Aktionen bestätigen.
10. **Hilfe:** Kurzstart, Erklärung C1/T1/S1, erwartete QUNDIS-Intervalle, Verschlüsselungsstatus, API-Dokumentation und Recovery über USB. Einschränkungen pro Hardwareprofil transparent.

OLED: kompakte Statusseite mit Funkprofil, eigener RX-Zahl, letztem Empfang, RSSI, IP/AP-Status, ggf. Akku; keine vorgetäuschte Prozentanzeige ohne kalibrierte Messung. Begrenzte Refresh-Rate und optional Displayabschaltung. Tasten nur soweit Hardware unterstützt; keine Boot-Strapping-Pins gefährden.

## 11. MQTT und Home Assistant

Erst nach nachgewiesenem Funkempfang aktivieren. Vorhandenen EMQX-Broker konfigurierbar einbinden. Asynchroner Versand, Reconnect mit Backoff, begrenzte Queue, keine Funkblockade. Eigene Rohtelegramme optional an lokalen Decoder weiterleiten; Status/Availability mit LWT, eindeutige Device-ID und Topic-Struktur. Retained für Zustand/Discovery, nicht für jedes Rohtelegramm. Keine Schlüssel in Topics oder Payloads.

Home Assistant: MQTT Discovery für bestätigte Messwerte und Diagnoseentitäten. Wasserzählerstand in m³, `device_class: water`, `state_class: total_increasing` nur für tatsächlich kumulative Verbrauchswerte; Reset/Rollover und Zählerwechsel berücksichtigen. Keine erfundenen Verbrauchswerte, kein 0-Wert bei Decoderfehler. Tages-/Monatsverbrauch über HA Utility Meter. RSSI, letzter Empfang, Empfangszähler und Onlinezustand separat. Decoderfehler explizit anzeigen, letzte valide Messung nicht als frisch ausgeben.

## 12. OTA, Wartung und Wiederherstellung

USB-Flash bleibt verlässlicher Recovery-Weg. OTA authentifiziert, kompatibles Board/Partition/Layout und ausreichenden Platz prüfen; Firmware-Integritätsprüfung, Rollback sofern Partitionierung/Bootloader dies unterstützen. Keine Behauptung kryptographischer Signaturprüfung ohne tatsächliche Implementierung. Vor OTA Nutzer über Empfangspause informieren, Wartungszustand aktivieren, Logging sauber beenden und nach erfolgreichem Neustart Selbsttest durchführen. Firmware/FS-Versionen kompatibel halten. Konfiguration exportierbar nur ohne Geheimnisse, Import validieren. Factory Reset getrennt von Netzwerkreset, explizite Bestätigung.

## 13. Projektstruktur und Dokumentation

Nutze PlatformIO-konforme Verzeichnisstruktur, z.B.:

```text
MeterScope/
  CLAUDE.md
  README.md
  platformio.ini
  include/
  src/
    board/ radio/ wmbus/ scanner/ storage/
    network/ api/ display/ mqtt/ modbus/
    main.cpp
  data/                 # lokale Webassets für LittleFS
  web/                  # optionaler Quellcode/Build der WebApp
  website/              # Projektwebsite auf GitHub Pages (tools/make_site.py, D71)
  tools/                # CLI, Serial, Analyzer, Build-Helfer
  test/                 # PlatformIO-/Host-Tests
  captures/             # lokale eigene Messungen, gitignored
  docs/                 # Nutzerdoku (Stand 10.12.2026, Index docs/README.md)
    README.md installation.md einrichtung.md boards.md eigenbau.md zaehler.md
    faq.md wireless-mbus.md grafiken/ verbrauch-und-kosten.md home-assistant.md modbus.md email.md sicherung.md
    schnittstellen.md entwickeln.md bilder.md
    HARDWARE.md NETWORK_RECOVERY.md GERAETE.md COMPATIBILITY.md TEST_CC1101.md
    openapi.yaml
    gehaeuse/           # Gehäuse Heltec V4: 3mf/ stl/ bilder/ cad/ (ohne STEP)
    dev/                # Entwicklerdoku
      ARCHITECTURE.md WEBSITE.md WMBUS.md TEST_REPORT.md ANALYSIS.md DECISIONS.md
      PLAN_HARDWARE.md PLAN_EIGENBAU.md ISSUE_HELTEC_EMPFANG.md
```

README enthält Installation, Python-Umgebung, Build/Flash, Boardprofile, erste WLAN-Einrichtung, Whitelist, CLI-Beispiele, HA-Anbindung und Recovery. API als OpenAPI-Schema dokumentieren und mit Implementierung synchron halten. `docs/dev/ANALYSIS.md` enthält echte Messergebnisse, Unsicherheiten und nächste Schritte, keine Geheimnisse. `.gitignore` für Tokens, WLAN-Konfiguration, AES-Keys, personenbezogene Captures und Buildartefakte. Drittanbieter-Lizenzen beachten.

## 14. Tests und Abnahmekriterien

Schreibe automatisierte Tests für Parser, Längenprüfung, CRC, Geräteadresse, Whitelist, Verschlüsselungsstatus, Konfigurationsvalidierung, Netzwerk-Rollback, Ringpuffer, API-Schemas, fehlerhafte Requests und Ereignis-Sequenzen. Testvektoren aus erlaubten öffentlichen Quellen oder selbst erzeugt, eindeutig als synthetisch markieren. Keine realen fremden Verbrauchsdaten verwenden.

Hardwaretests mit realem Gerät und nach Möglichkeit einem kontrollierten, autorisierten Referenzsender bzw. reproduzierbaren Testsignalen in zulässigem Aufbau. Ohne Referenzsender lässt sich die absolute Empfangsverlustrate nicht bestimmen; nur beobachtete Verluste und Latenzen berichten. Keine Tests durch Funkübertragung des MeterScope-Transceivers. Für jede Board-/Modus-Kombination Status `not tested`, `build passed`, `hardware tested`, `verified reception` unterscheiden.

### Last- und Robustheitstest (besonders wichtig)

- Basisempfang ohne Webclient messen; dann dieselbe Testlast mit WebSocket-Clients, HTTP-Polling, OLED, MQTT und Logging wiederholen.
- IRQ-zu-Service-Latenz (Median/P95/P99/Maximum soweit messbar), FIFO-Overruns, Queue-Wasserstände, Drop-Counter, Heap-Minimum und CRC-Erfolgsquote vergleichen. Timing-Budget aus Funkchip, Datenrate, FIFO und tatsächlichem Treiber ableiten; kein willkürliches Millisekundenversprechen.
- Ziel: keine zusätzlichen intern verursachten Funkverluste unter definierter Normal- und Lasttestkonfiguration, keine FIFO-/Queue-Overruns unter spezifizierter Last. Bei Überlast Komfortfunktionen degradieren. Empfangslücken durch Profilwechsel, Flash und Wartung separat ausweisen.
- WLAN-Ausfall/Reconnect, falscher DNS, unerreichbarer MQTT-Broker, langsame WebSocket-Clients, volle SD, entfernte SD soweit sicher möglich, ungültiges Telegramm, hohe Fremdframe-Rate und Neustart testen.
- DHCP → statische IP → DHCP inklusive persistenter Speicherung nach Neustart testen. Fehlerhafte IP und nicht bestätigte Änderung müssen reproduzierbar zur Recovery führen. AP-Fallback und USB-Recovery testen.
- 24-h-Soak-Test anstreben; ohne tatsächlich durchgeführten Test nicht als bestanden markieren. Keine Speicherlecks, keine Watchdog-Resets oder Neustartschleifen, begrenzter Speicherverbrauch.
- QUNDIS-Empfang anhand eigener bestätigter Zähler-ID nachweisen. Verschlüsselungsstatus nur aus belastbar interpretierbaren Feldern ableiten. Falls kein AES-Key vorliegt, ist nachgewiesener Empfang mit `key_required` ein gültiger Meilenstein, nicht jedoch erfolgreiches Verbrauchsdecoding.

## 15. Implementierungsreihenfolge und selbstständige Arbeitsweise

1. Repository und Umgebung prüfen, Herstellerunterlagen und Bibliotheken recherchieren, Hardwareprofile und Build vorbereiten. Entscheidungen dokumentieren.
2. USB-Diagnose und Funkchipinitialisierung real testen. Erstes Firmwareimage kompilieren und nach eindeutiger Port-/Boardidentifikation flashen.
3. Zeitkritischen C1-Empfang, Parser, CRC, Whitelist, Ringpuffer und Messinstrumentierung implementieren. Serieller Test und kontrollierte Langzeitmessung. Weitere Profile nach Capability-Matrix.
4. Netzwerkzustandsmaschine, sichere Provisionierung, DHCP/statische IP, Recovery, API und Python-CLI implementieren und testen. Keine WebUI-Voraussetzung für API-Funktion.
5. Responsive WebApp, WebSocket und OLED anbinden; echte Daten, keine Demo-Endpunkte. Lasttest gegen Basisempfang.
6. Persistentes Logging, MQTT, lokale Decoderintegration, Home Assistant und OTA umsetzen und testen.
7. Regressionstests, Abnahme, Dokumentation und Release-Builds. Offene Hardwaretests konkret benennen.

Arbeite mit kleinen überprüfbaren Änderungen. Kompiliere nach relevanten Änderungen und prüfe reale Ausgaben. Kein blindes Flashen bei uneindeutiger Zielhardware. Erstelle auf dem Rechner lokale Capture-Tools, die unabhängig von Claude laufen können; hole bei Analyse gezielt begrenzte Ergebnisse ab. Keine Cloud-Übertragung kompletter Logs oder fremder Daten. Bei langen Funkintervallen reale Messdauer berücksichtigen; nicht endlos denselben Test wiederholen. Keine Behauptung, dass ein Scan oder Hintergrundjob weiterläuft, wenn kein entsprechender lokaler Prozess gestartet und überprüft wurde.

**Definition of Done:** Auf dem tatsächlich vorhandenen Board startfähige Firmware mit priorisiertem Funkempfang, eigener Zählerfilterung, verifizierter USB/API-Kommunikation, responsiver Weboberfläche, dauerhaft speicherbarer DHCP-/statischer WLAN-Konfiguration samt Recovery, lokalen Diagnosewerkzeugen, dokumentierten Funktionen und nachgewiesenen Tests. Alle übrigen Hardwareprofile und nicht nachweisbaren Funktionen klar mit Teststatus ausweisen. Ein fehlender legitimer AES-Schlüssel verhindert gegebenenfalls die Verbrauchsdekodierung, nicht die Fertigstellung des Empfangs- und Diagnosegeräts.
