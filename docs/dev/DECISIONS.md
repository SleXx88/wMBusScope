# Entscheidungen (ADR-Kurzform)

## D1 – Toolchain fixiert
`espressif32@6.12.0` (Arduino-ESP32 2.0.17, ESP-IDF 4.4.7) und `ArduinoJson@7.4.3`.
Diese Versionen sind lokal installiert und reproduzierbar. Arduino-ESP32 3.x
bringt keinen nötigen Vorteil und wird erst nach eigener Prüfung übernommen.

## D2 – Eigener SX1276-Treiber auf Registerebene, kein Code aus GPL- oder unlizenzierten Quellen
Recherche vom 2026-12-01; die Commits sind in der Recherchenotiz festgehalten:

| Quelle | Lizenz | Nutzung |
|---|---|---|
| SzczepanLeon/esphome-components (`wmbus_radio`) | keine LICENSE-Datei | nur Fakten, kein Code |
| Kustonium/esphome-wmbus-bridge-rawonly | GPL-3.0-or-later | nur Fakten, kein Code |
| wmbusmeters | GPL-3.0 | Referenz; später als Host-Decoder (separater Prozess) |
| RadioLib 8.0.0 | MIT | keine wM-Bus-Unterstützung; der Unlimited-Length-FIFO-Empfang passt nicht zur API |
| LilyGo-LoRa-Series | MIT | Pinouts |

Daraus folgt: Die Firmware wird aus Datenblatt-Fakten und den aus mehreren
Implementierungen übereinstimmend belegten Parametern **eigenständig
implementiert**. So bleibt die Projektlizenz frei wählbar.

## D3 – Gemeinsamer Empfang von T1 und C1 auf 868,95 MHz
Beide etablierten SX1276-Treiber arbeiten mit einem einzigen Sync-Wort
`0x54 0x3D`. Danach entscheidet die Software anhand der ersten Bytes:

* `0x54 0xCD` → C1 Frame A
* `0x54 0x3D` → C1 Frame B
* sonst → T1 (3-aus-6)

Eine Verwechslung ist ausgeschlossen, weil `0x54` kein gültiges
3-aus-6-Codewort ergibt.

Daraus folgt: Das Standardprofil „C1+T1 @ 868,95 MHz“ empfängt beide Modi
gleichzeitig, ohne Profilwechsel. S1 (868,30 MHz, 32,768 kcps, Manchester,
Sync `0x54 0x76 0x96`) ist ein **getrenntes** Profil und gilt als
experimentell, bis es real verifiziert ist.

Belegte Parameter:

| Profil | Bitrate | Fdev | RxBw | Sync | Paketmodus |
|---|---|---|---|---|---|
| C1/T1 | 100 kbps | 50 kHz | 200 kHz (0x09) | 0x543D | fixed, PayloadLength 0 = unlimited, ohne HW-CRC |
| S1 | 32,768 kbps | 50 kHz | 125 kHz (0x02, KU) | 0x547696 | wie oben |

## D4 – FIFO-Auslese über FifoLevel-Interrupt mit Overrun-Erkennung
Varianten:

* SZ wartet zeitgesteuert (80 µs pro Byte) und prüft keinen Overrun.
* KU liest blockweise, sobald FifoLevel (Schwelle 16) meldet, und prüft
  RegIrqFlags2.FifoOverrun.

Daraus folgt: MeterScope nutzt den KU-Ansatz. DIO1 ist als FifoLevel auf
GPIO33 gemappt (T3 V1.6). Die ISR gibt nur eine Task-Notification. Overruns
werden gezählt, nicht verschwiegen. Boards ohne dokumentiertes DIO1 fallen auf
Polling zurück.

## D5 – wM-Bus-Protokolllogik als hardwareunabhängige Bibliothek (`lib/wmbus`)
Die Bibliothek umfasst CRC (Polynom 0x3D65, Startwert 0, invertiert,
big-endian im Frame), Frame A/B, 3-aus-6 und DLL/ELL/TPL-Header. Sie enthält
keine Arduino-Abhängigkeit und ist so später nativ testbar.

`data[0]` behält das empfangene L-Feld. Im Unterschied zu wmbusmeters wird es
nicht umgeschrieben. Das Rohformat steht immer explizit dabei (`frame_a_with_crc` / `frame_b_with_crc`).

CI-Werte werden nur interpretiert, wenn sie belegt sind:

| CI | Bedeutung |
|---|---|
| 0x78 | kein TPL-Header |
| 0x7A | kurzer TPL-Header |
| 0x72 | langer TPL-Header |
| 0x8C–0x8F | ELL |

Alle anderen CI-Werte gelten als `unknown`.

## D6 – Host-Unit-Tests vorerst auf dem Zielgerät
Auf dem Entwicklungsrechner ist kein gcc/clang installiert. Die Unity-Tests
laufen deshalb per `pio test` auf dem ESP32. Ein `native`-Env lässt sich
ergänzen, sobald ein Host-Compiler vorhanden ist, z.B. w64devkit oder MSYS2.

## D7 – Serielles Protokoll
Das Protokoll ist NDJSON mit 115200 Baud. Jede Protokollzeile beginnt mit `{`
und trägt einen Typ `t`: `resp`, `log` oder `evt`. Alles andere, etwa
ROM-Ausgaben oder Panics, gilt als Nicht-Protokoll und wird von
`tools/meterscope.py` getrennt ausgewiesen. Der Port wird exklusiv geöffnet.
Beim Öffnen werden DTR und RTS nicht gesetzt, damit kein ungewollter Reset
ausgelöst wird.

Nachtrag 2026-12-06 (Linux, TTGO LoRa32 V2.0 mit CP2104): Linux und macOS setzen
DTR und RTS beim Öffnen gemeinsam, das ist für die Auto-Reset-Schaltung neutral.
Erst das anschließende Zurücknehmen (DTR vor RTS) zieht EN auf Low und startet
das Board neu. Unter Windows nimmt das CLI DTR/RTS deshalb wie bisher vor dem
Öffnen zurück, unter Linux/macOS lässt es sie so, wie der Treiber sie gesetzt
hat. Vor dem ersten Kommando schickt das CLI `ping`, bis die Firmware antwortet
(höchstens 10 s), damit ein Kommando nie in einem Bootvorgang verloren geht.

## D8 – RX-Bereitschaft des SX1276 (Hardwarebefund 2026-12-01)
Bei RxTrigger=PreambleDetect (RegRxConfig 0x1E) verhält sich der Chip so:

* Er bleibt nach dem RX-Befehl im Zustand **FSRX (OpMode 0x04)** und wechselt
  erst bei erkannter Präambel nach RX (0x05).
* **ModeReady** wird erst gesetzt, wenn die RSSI-Abtastung beginnt.

Beides wurde am T3 V1.6 per Register-Dump beobachtet. Der Treiber gilt deshalb
als empfangsbereit, wenn **PLL-Lock** vorliegt und OpMode **FSRX oder RX**
anzeigt. Die Zeit vom RX-Befehl bis zum PLL-Lock wird als `arm_fsrx_max_us`
gemessen.

## D9 – Standard-RX-Bandbreite
Das Standardprofil `C1T1` nutzt RxBw/AfcBw = 125/125 kHz (SSB), wie KU im
Modus „both“. Die breitere Variante 200/333 kHz (SZ) steht als `C1T1_WIDE`
zum Vergleich bereit. Welche besser ist, entscheidet die gemessene CRC-Quote
am eigenen Zähler, nicht eine Annahme.

## D10 – Geräteliste aller Geräte in Reichweite (Nutzerentscheidung 2026-12-01)
Die Spezifikation (§5) sah für fremde Geräte nur anonyme Zähler vor. Der
Nutzer möchte weitere eigene Wasserzähler finden und alle Geräte im Umkreis
sehen. Umsetzung mit möglichst geringem Datenumfang:

* Die Tabelle wird nach der vollständigen Adresse geführt (Hersteller, ID,
  Version, Medium). Sie liegt nur im RAM, fasst max. 128 Einträge mit
  LRU-Verdrängung (gezählt) und ist nach einem Neustart leer.
* Gespeichert werden Kopfdaten und Empfangsstatistik: CI, Security Mode,
  RSSI min/max/letzter Wert, Anzahl, CRC-Fehler, Intervall min/letzter Wert.
  **Keine** Rohdaten und **keine** Nutzdaten fremder Geräte.
* Ein Eintrag entsteht nur, wenn der CRC-Block mit der Adresse gültig ist.
* Weitergabe nur über `/api/v1/devices` bzw. die Web-UI, nicht an MQTT,
  serielles Streaming oder Logs. Abschaltbar (`PUT /api/v1/discovery`,
  persistent).
* Per Klick lässt sich ein Gerät auf die Whitelist übernehmen. Ab dann gelten
  die bisherigen Regeln für eigene Zähler (Telegrammspeicher, Statistik).
* Hinweis an den Nutzer: Beim Mitlesen und Auswerten von Funkaussendungen, die
  nicht für einen selbst bestimmt sind, sind Fernmeldegeheimnis und Datenschutz
  zu beachten (z. B. § 5 TDDDG). Die Verbrauchswerte fremder Zähler sind
  personenbezogene Daten. Entscheidung dazu: siehe D12.

## D11 – Zugriffsmodus „offen im LAN“ (Nutzerentscheidung 2026-12-01)
Die Spezifikation (§5/§8) verlangte eine authentifizierte lokale API. Der
Nutzer möchte im eigenen WLAN ohne Token auf das Dashboard zugreifen.

Umsetzung:
* `access_mode` in NVS (`ms_auth/mode`), Standard **open**.
* In `open` ist alles ohne Token nutzbar, **außer**:
  * `PUT /network`
  * `POST /network/confirm`, `/rollback`, `/reset`
  * `POST /system/restart`
  * `PUT /access`

  Diese Aktionen verlangen weiterhin das Token. Die UI fragt es nur bei
  Bedarf ab.
* `token`: Verhalten wie bisher, jede Anfrage braucht das Token.
* `GET /api/v1/access` ist immer ohne Anmeldung lesbar; damit entscheidet die
  UI, ob eine Anmeldung nötig ist.
* Folge: Jeder Teilnehmer im WLAN kann Daten sehen und den Funkempfang
  bedienen (Profil, Start/Stopp, Whitelist). Im Setup-AP schützt weiterhin das
  AP-Passwort.

## D12 – Verbrauchswerte aller Geräte dekodieren (Nutzerentscheidung 2026-12-01)
Der Nutzer wurde auf Fernmeldegeheimnis (§ 5 TDDDG) und Datenschutz
hingewiesen. Er entschied, Werte für **alle** Geräte in Reichweite anzuzeigen.

Umsetzung:
* Decoder `lib/wmbus/src/wmbus_records.*` nach EN 13757-3 (DIF/DIFE/VIF/VIFE,
  Ganzzahl, BCD inkl. negativem BCD, Datum Typ G und Datum/Zeit Typ F,
  LVAR-Längen).
  * Werte sind exakt als Mantisse und Zehnerexponent gespeichert, ohne Float.
  * Einheiten: m³, kWh, MJ, kW, °C, bar, HKV.
  * Unbekannte Codierungen und Herstellerdaten werden als solche markiert,
    nicht geraten.
  * Erweiterungstabellen (0xFD/0xFB) werden nur als `other` geführt.
  * Datensätze mit VIFE zählen nicht als Hauptwert. Die Bedeutung der VIFE
    wird bisher nicht ausgewertet.
* Hauptwert eines Telegramms ist der erste Datensatz, der alle diese
  Bedingungen erfüllt:
  * Funktion „momentan“,
  * Speicher 0, Tarif 0, Untereinheit 0, ohne VIFE,
  * Größe Volumen, Energie oder HKV.

  Dazu kommt die Zähleruhr (VIF 0x6D/0x6C, Speicher 0).
* Dekodiert wird nur, wenn die gesamte CRC gültig ist **und** das Telegramm
  unverschlüsselt ist: Security Mode 0, oder Mode 5/7 mit 0 verschlüsselten
  Blöcken, oder CI 0x78. Verschlüsselt ergibt `key_required`. Es gibt keine
  Schlüsselsuche.
* Fremde Werte: nur in der RAM-Geräteliste (letzter Stand je Gerät), nur über
  `/api/v1/devices` bzw. die Web-UI. Keine Speicherung, kein MQTT, keine Logs.
  Claude gibt fremde Werte in Antworten nicht wieder.
* Eigene Zähler: Wert in der Zählerstatistik. Vollständige Datensatzliste in
  der Telegrammdetailansicht.
* Validierung: 5 Unit-Tests mit synthetischen Datensätzen. Am eigenen Zähler
  ist das Ergebnis plausibel (steigt während der Messung). Ein Abgleich mit
  der Display-Ablesung hat der Nutzer am 2026-12-01 **bestätigt**. Eine
  Gegenprüfung mit wmbusmeters steht noch aus.

## D13 – Letzten Stand eigener Zähler über Neustarts erhalten (Nutzeranforderung 2026-12-01)
Die Spezifikation (§2, §6) verlangt, Flash-Schreibvorgänge zu minimieren,
weil sie beide Kerne kurz anhalten (Cache aus) und damit den Funk-Task
verzögern können. Ein Sektor-Löschen kann einige zehn Millisekunden dauern;
der FIFO läuft schon nach 5,1 ms über. Umsetzung:

* Eigener NVS-Namespace `ms_mval`: **ein** Blob für alle eigenen Zähler mit
  Wert (Mantisse, Exponent, Einheit, Größe), Zähleruhr und UTC-Empfangszeit
  (falls NTP synchron war). Zählerkonfiguration und Werte liegen getrennt;
  häufige Wertschreibungen berühren die Whitelist nie.
* Geschrieben wird nur, wenn sich ein Wert **geändert** hat:
  * höchstens alle **15 min**;
  * der **erste Wert jedes Zählers** nach dem Boot sofort, also höchstens ein
    Schreibvorgang pro Zähler und Start. Anlass: Bei einem Reset kurz nach
    dem ersten Empfang gingen Stände sonst verloren (am 2026-12-02
    beobachtet);
  * vor einem kontrollierten Neustart (`restart` über API/USB) immer.

  Ein Stromausfall verliert damit höchstens die Änderungen der letzten 15 min.
  Angezeigt wird dann der letzte gesicherte Stand mit Kennzeichnung.
* Geschrieben wird im Processor-Task, direkt nach der Verarbeitung eines Frames
  (RX ist dann bereits wieder scharf). Gemessen werden Anzahl
  (`value_flash_writes`) und maximale Dauer (`value_flash_write_max_us`). Die
  Wirkung auf den Empfang zeigt sich in `fifo_overruns`.
* Nach dem Neustart steht der Wert sofort zur Verfügung: `value_restored: true`,
  in der UI „gespeichert“. Das Alter wird aus der UTC-Empfangszeit berechnet,
  wenn die Uhr wieder synchron ist, sonst `null`. Das nächste empfangene
  Telegramm ersetzt den Wert.
* Abschätzung des Verschleißes: Der Blob umfasst rund 600 Byte, also ~20
  NVS-Einträge. Bei max. 4 Schreibvorgängen pro Stunde ergibt das ein
  Seiten-Löschen etwa alle 1,5 h; NVS verteilt das auf alle Seiten. Bei
  100 000 Zyklen pro Sektor reicht das für Jahrzehnte.
* Die Statistiken (Anzahl, Intervalle, RSSI-Verlauf) gelten weiterhin seit dem
  Start und werden nicht gesichert.

## D14 – MQTT und Home-Assistant-Discovery (2026-12-02)

**Bibliothek:** PubSubClient 2.8 (knolleary, MIT) in einem eigenen Task
`mqtt` auf Core 0 mit Priorität 2. Das in Arduino-ESP32 enthaltene `esp-mqtt`
wurde verworfen: Sein Task ist in der vorkompilierten Konfiguration nicht an
einen Core gebunden, und Reconnect-Backoff und Verbindungsauf- und -abbau
lassen sich darin nicht vollständig steuern. Mit PubSubClient laufen DNS,
TCP-Verbindungsaufbau (max. 3 s) und Senden ausschließlich in diesem Task.
Radio- und Processor-Task rufen das Modul nie auf. Der Task kopiert etwa
einmal pro Sekunde die Zählerliste (kurzer Lock) und liest neue eigene
Telegramme aus dem Ringpuffer.

**Topics** (`<base>` = `<topic_prefix>/<mac6>`, z. B. `meterscope/96b4d0`):

| Topic | Inhalt | retained |
|---|---|---|
| `<base>/status` | `online` / `offline` (LWT) | ja |
| `<base>/state` | Gerätediagnose, alle 60 s | ja |
| `<base>/meter/<id>/value` | Zählerstand als JSON-Zahl (exakter Dezimalwert), Einheit, Zähleruhr, Empfangszeit | ja |
| `<base>/meter/<id>/state` | letzter Empfang (UTC), RSSI, Anzahl, Modus, Dekodierstatus | ja |
| `<base>/meter/<id>/telegram` | optional: Rohtelegramm (Hex, Link-Layer mit CRC) für einen lokalen Decoder | nein |

**Home Assistant:** Discovery pro Entität unter `<discovery_prefix>/…`.
Angelegt werden:
* ein Gerät *MeterScope* mit Verbindung (`connectivity`), Laufzeit, WLAN-Signal,
  freiem Speicher, Telegramm-, CRC-Fehler- und Verlustzählern, IP und
  Funkprofil;
* je eigenem Zähler ein Gerät (`via_device` MeterScope) mit:
  * **Zählerstand** – `device_class water` (bzw. `gas`/`energy`),
    `state_class total_increasing`. Als Primärwert werden nur kumulative
    Größen dekodiert;
  * Signalstärke, letzter Empfang (`timestamp`), Telegrammzähler und
    Dekodierstatus.

**Regeln:**
* Nur eigene Zähler. Die Geräteliste fremder Geräte geht nie an MQTT (D10/D12).
* Ein aus dem Flash wiederhergestellter Stand (D13) wird nicht als neuer
  Messwert gesendet. Der retained Wert im Broker bleibt bis zum nächsten
  echten Empfang stehen.
* Ein Zähler wird angemeldet, sobald nach dem Start ein Telegramm von ihm
  ankommt. Erst dann sind Gerätetyp und Einheit bekannt.
  Wird er aus der Geräteliste übernommen, gilt er sofort als empfangen
  (0.5.1). Kopfdaten und letzter Stand kommen dann aus der Geräteliste
  (`seeded_from_device_list`).
* Wird ein Zähler aus der Whitelist entfernt, werden seine Discovery- und
  State-Topics gelöscht: leere retained Nachrichten, auch nach einem Neustart,
  über die Liste `ann` in NVS `ms_mqtt`.
* Beim Abschalten der Discovery werden alle Entitäten entfernt. Beim
  Abschalten von MQTT selbst nicht: Die Entitäten werden nur „nicht verfügbar“.
* Die Birth-Message von HA (`homeassistant/status` = `online`) löst eine
  erneute Anmeldung aus.
* Reconnect mit Backoff 5 s → 60 s (bis 0.5.1: 5 min). Nach einem WLAN-Reconnect folgt der
  nächste Versuch nach 2 s.

**Sicherheit:**
* Das Broker-Passwort ist write-only: Es wird nie ausgegeben, auch nicht in
  Logs oder Diagnose. In der API steht nur `password_set`.
* Wer Broker-Host, Port oder Benutzer ändert, muss das Passwort neu
  eingeben (`password_required`). Sonst könnte jemand im LAN im Modus
  „offen“ den Broker auf einen eigenen Server umbiegen und so das
  gespeicherte Passwort abgreifen.
* MQTT-Einstellungen verlangen im Modus „offen“ kein Token. Das entspricht
  der Nutzerentscheidung D11, nach der nur WLAN, Reset, Neustart und
  Zugriffsmodus geschützt sind.
* TLS wird nicht unterstützt. MQTT ist nur für das vertrauenswürdige LAN
  gedacht.

## D15 – Zusatzwerte eigener Zähler und QUNDIS-Kurztelegramm (2026-12-02)

**Anlass:** Die QUNDIS Q water 5.5 senden abwechselnd zwei Telegrammarten:
* CI 0x7A mit Standard-Datensätzen (EN 13757-3);
* CI 0x78 mit einem herstellerspezifischen Block `0D FF 5F` (53 Byte,
  „WalkByDataSet“).

Bis Firmware 0.5.2 wurde nur der Zählerstand aus 0x7A-Telegrammen gelesen.
0x78-Telegramme lieferten keinen Wert. Bei den eigenen Zählern machen sie den
größeren Teil aus.

**Entscheidung:** Der Decoder ordnet Zusatzwerte festen Feldern mit stabilen
Schlüsseln zu (`wmbus::Extra`):

| Schlüssel | Quelle |
|---|---|
| `due_value` / `due_date` | Speicher 1 der Primärgröße mit Datum (OMS: Stichtagswert) |
| `month_value` / `month_date` | jüngster datierte Speicher ≥ 2 der Primärgröße (QUNDIS: Speicher 17 = Monatsende) |
| `volume`, `flow`, `flow_temperature`, `return_temperature`, `temperature_difference`, `external_temperature`, `power` | Momentanwerte (Speicher 0, ohne VIF-Erweiterung) |
| `error_date` | Datum mit Funktion „during error“ |
| Zählerstatus | TPL-Statusbyte (nur kurzer/langer TPL-Kopf): Batterie schwach (Bit 2), dauerhafte (Bit 3) und vorübergehende Störung (Bit 4), Anwendungsstatus (Bits 0–1) |

**QUNDIS-Kurztelegramm:** Der Block wird nur ausgewertet, wenn alles Folgende
zutrifft:
* Hersteller QDS;
* Länge 53 Byte;
* feste Kopfbytes `00 82 xx 00 00 … C1 13`.

Das Layout ist aus dem öffentlichen wmbusmeters-Treiber `qwaterv2`
übernommen:
* Fehlerdatum;
* Gesamtstand in Litern (BCD);
* Jahresstichtag und Wert;
* Monatsstichtag und Wert.

Damit liefert auch jedes 0x78-Telegramm den Zählerstand. Die Quelle steht in
der API als `value_source = qds_walk_by`.

**Nicht ausgewertet, um nichts zu raten:**
* Ist Kopfbyte 4 = `0x35`, ist der Block AES-verschlüsselt. Ergebnis:
  `key_required`, keine Entschlüsselung.
* Die 12 Verbrauchsdeltas im Block werden nicht ausgegeben. Ihre
  Monatszuordnung ist nicht belegt.
* Das Flag-Byte 5 des Blocks wird ebenfalls nicht ausgewertet.
* Der Datensatz `02 BB 56` (Durchfluss mit VIFE 0x56) wird nicht als
  Durchfluss gezeigt. Laut EN 13757-3 kennzeichnet die Erweiterung eine
  Dauer bzw. Grenzwertangabe und keinen reinen Momentandurchfluss. Er steht
  weiter roh in der Telegrammansicht.

**Haltung im Speicher:**
* Die Werte liegen nur im RAM, getrennt von der Statistik (`metersExtras`).
* Gemischt wird pro Feld: Ein Feld behält seinen Wert, bis ein Telegramm es
  erneut liefert.
* Nach einem Neustart sind die Felder leer, bis das nächste Telegramm kommt.

**MQTT:**
* Neues Topic `<base>/meter/<id>/extra` (retained, JSON).
* HA-Entitäten werden pro Feld angelegt, sobald es Daten hat:
  * Stichtagswert und Monatswert mit Gerätekategorie des Zählers, ohne
    `state_class`, weil es historische Stände sind;
  * Stichtage als `device_class date`;
  * Fehlerdatum als Diagnose-Entität;
  * „Batterie schwach“ und „Störung“ als `binary_sensor`.
* Beim Entfernen werden alle Einträge des festen Katalogs gelöscht. Dafür ist
  kein zusätzlicher Flash-Speicher nötig.

## D16 – Display-Einstellungen und eigene Display-Hardware (2026-12-02)

**Einstellungen** (NVS `ms_disp`, wirken sofort ohne Neustart, API `/display`):

| Bereich | Optionen |
|---|---|
| Inhalte | Seiten Übersicht, Zählerstände (je eigenem Zähler eine Seite), Funkstatistik, Netzwerk/MQTT, System; Wechselzeit 2–120 s; automatischer Wechsel |
| Einschaltdauer | immer an · aus nach Zeit (Taste, Weboberfläche oder optional ein neues Telegramm eines eigenen Zählers wecken; dabei wird dieser Zähler gezeigt) · nur auf Anforderung (Taste oder Weboberfläche); Dauer 5–3600 s |
| Nachtmodus | von–bis in Ortszeit (Zeitzone aus den Netzwerkeinstellungen), stark dimmen oder aus. Ohne NTP-Zeit nicht aktiv |
| Taste | beliebiger zulässiger GPIO, aktiv LOW/HIGH, interner Pull-up/-down oder keiner. Kurz drücken: einschalten bzw. nächste Seite. Lang drücken (1,5 s): aus/ein |
| Darstellung | Kontrast, 180° drehen, invertiert, Einbrennschutz (Inhalt minütlich um 1 px verschoben) |
| Hardware | Board-Display oder eigene Hardware: SSD1306 oder SH1106; 128×64 oder 128×32; SDA, SCL, optional RST; I²C-Adresse automatisch/0x3C/0x3D; 100 oder 400 kHz |

Dazu kommen:
* I²C-Bus-Suche als Job;
* Fernbedienung über `/display/action`: weiter, zurück, ein, aus, Testbild.

**Prüfung der Pins** (Firmware und Weboberfläche):

| Pin | Regel | Grund |
|---|---|---|
| Funkchip, SD-Karte und Akku-ADC des Boardprofils | gesperrt | belegt |
| GPIO 1/3 | gesperrt | USB-Seriell, Diagnose und Wiederherstellung |
| GPIO 6–11 | gesperrt | Flash |
| GPIO 12 | gesperrt | Strapping-Pin, bestimmt die Flash-Spannung |
| GPIO 16/17 beim ESP32-PICO | gesperrt | intern belegt |
| GPIO 34–39 | nur für die Taste, nur ohne internen Pull | reine Eingänge |
| GPIO 0, 2, 5, 15 und die Board-LED | Warnung | Strapping bzw. LED |

* Als Ausgang wird nur die optionale RST-Leitung geschaltet.
* Den Tastenpin liest die Firmware nur.

**Architektur:**
* Ein Task auf Core 0 mit Priorität 1 und 25-ms-Zyklus. Er zeichnet höchstens
  einmal pro Sekunde und ist alleiniger Nutzer von `Wire`.
* Funk- und Processor-Task rufen das Modul nicht auf.
* Die Prüfung beim Start nutzt die gespeicherte Hardware. Der Task startet
  auch ohne erkanntes Display, damit eigene Hardware live eingerichtet werden
  kann.

## D17 – WLAN: kein Modem-Sleep, Erreichbarkeitsprüfung über das Gateway (2026-12-02)

**Befunde am Router des Nutzers:**
1. Eine Trennung mit Grund 2 (AUTH_EXPIRE) ließ `WiFi.status()` auf
   `WL_CONNECTED` stehen. Behoben in 0.7.0: Der Link wird zusätzlich über
   `esp_wifi_sta_get_ap_info` und die IP geprüft.
2. Nach 36 min Laufzeit blieb die Station „verbunden“: IP vorhanden,
   −51 dBm, kein Trennereignis. Trotzdem kam kein Paket mehr durch, weder
   ARP vom PC noch TCP zum MQTT-Broker. HTTP und MQTT waren bis zum Neustart
   weg, der Funkempfang lief weiter.

**Entscheidung (0.7.1):**
* **Modem-Sleep aus** (`WiFi.setSleep(false)`):
  * Der Arduino-Standard `WIFI_PS_MIN_MODEM` lässt die Station zwischen den
    Beacons schlafen. Mit manchen Routern führt das zu verpassten Frames und
    abgemeldeten Stationen.
  * MeterScope ist ein stationärer Empfänger, Erreichbarkeit geht vor.
  * Kosten: höherer Strombedarf des WLAN-Teils. Für späteren Akkubetrieb muss
    das ggf. einstellbar werden.
* **Prüfung über das Gateway:**
  * Das Gateway wird alle 30 s mit einem Ping geprüft (eigener
    `esp_ping`-Task, Priorität 1, Timeout 3 s).
  * Hat es seit dem Verbindungsaufbau mindestens einmal geantwortet, lösen
    4 Ausfälle in Folge (etwa 2 min) einen Neuaufbau der Verbindung aus. Er
    läuft über den bestehenden Backoff-Pfad.
  * Ein Gateway, das ICMP nie beantwortet, schaltet die Prüfung damit
    automatisch ab.
  * Zähler in `/network` → `actual.sta.link_check`, Energiesparstatus in
    `actual.sta.power_save`.

## D18 – SD-Karte: Aufzeichnung eigener Telegramme und Tageswerte (2026-12-02)

**Entscheidung:** Die SD-Karte speichert fortlaufend die Telegramme der
eingetragenen Zähler und daraus berechnete Tageswerte. Das ersetzt die
geplanten „Aufzeichnungen“ mit Start/Stopp:
* `/meterscope/tel/<id>/<JJJJ-MM>.csv` enthält eine Zeile je Telegramm.
* `/meterscope/daily/<id>.csv` enthält eine Zeile je Ortstag (erster/letzter
  Stand, Anzahl, RSSI min/max).

**Vorrang des Funkempfangs:**
* SD und Funkchip hängen an getrennten SPI-Bussen (HSPI/VSPI, Boardprofil).
* Ein eigener Task auf Core 0 (Priorität 1) liest den RAM-Ring der eigenen
  Telegramme. Funk- und Processor-Task rufen das Modul nie auf.
* Jede Datei wird nach dem Schreiben geschlossen (Stromausfall verliert
  höchstens die laufende Zeile).
* Fehlt die Karte, ist sie voll oder defekt, läuft der Empfang unverändert
  weiter. Telegramme, die den Ring vor dem Schreiben verlassen, werden als
  `records_missed` gezählt.

**Zeit:** Ein Telegramm wartet bis zu 10 min im Ring auf die NTP-Zeit, länger
nur, solange der Ring Platz hat. Danach wird es mit Laufzeit und Boot-ID in
`unsynced.csv` geschrieben und zählt nicht zu den Tageswerten.

**Tageswerte:**
* Der laufende Tag liegt im RAM und wird beim Tageswechsel (Ortszeit)
  angehängt.
* Nach Neustart oder erneutem Einbinden wird er aus der Monatsdatei
  rekonstruiert, ebenso Tage, die mangels Strom nicht abgeschlossen wurden.
  Dafür wird rückwärts in 512-Byte-Schritten gelesen.
* Verbrauch eines Tages = letzter Stand des Tages − letzter Stand des
  vorigen Tages mit Daten. Tage ohne Empfang werden nicht interpoliert; der
  Verbrauch erscheint am nächsten Tag mit Empfang (`gap_days`).

**Aufbewahrung:**
* Monatsdateien älter als `retention_months` (Standard 24, 0 = unbegrenzt)
  werden gelöscht.
* Bei weniger als 32 MB freiem Speicher wird die älteste Monatsdatei
  gelöscht, nie die des laufenden Monats. Reicht das nicht, ist der Zustand
  `full`.

**Formatieren:**
* Nur auf ausdrückliche Anforderung mit `{"confirm":"FORMAT"}`. In der
  Weboberfläche muss der Nutzer „FORMATIEREN“ eintippen.
* FatFs `f_mkfs(FM_ANY)` legt FAT16 für kleine und FAT32 für große Karten an.
  exFAT wird von der ESP-IDF 4.4 nicht unterstützt: solche Karten erscheinen
  als `no_filesystem`.
* Es wird nie automatisch formatiert (CLAUDE.md §6).

## D19 – E-Mail-Berichte und Warnungen (2026-12-02)

**Versand:**
* Eigener SMTP-Client (`src/mail/smtp_client.cpp`) mit SSL/TLS (465),
  STARTTLS (587) oder unverschlüsselt (25, dann ohne Anmeldung).
* Arduino-ESP32 2.0.17 kann STARTTLS nicht, deshalb läuft mbedtls direkt auf
  dem lwIP-Socket.
* Das Serverzertifikat wird standardmäßig gegen die eingebettete
  Mozilla-Stammzertifikatsliste geprüft: `tools/gen_ca_bundle.py` erzeugt sie
  lokal aus dem Python-Paket certifi, das Format ist ESP-IDF `esp_crt_bundle`.
  Die Prüfung ist abschaltbar, die Oberfläche weist dann darauf hin.

**Speicher:**
* Eine TLS-Sitzung braucht etwa 45 KB Heap, weil mbedtls feste
  16-KB-Puffer für Ein- und Ausgabe nutzt.
* Gesendet wird deshalb in einem kurzlebigen Task (8 KB Stack) und nur, wenn
  mindestens 46 KB frei sind und der größte Block mindestens 18 KB groß ist.
* **Korrektur nach Hardwaretest 0.8.0:** Der Versand läuft im Arduino-Loop-Task.
  Byte-adressierbar sind im Betrieb nur rund 31 KB frei (der früher gemeldete
  Wert enthielt etwa 41 KB IRAM-Heap, der nur 32-Bit-Zugriffe erlaubt); TLS
  braucht etwa 50 KB mit zwei zusammenhängenden 16,7-KB-Blöcken. TLS wird
  deshalb unterhalb von 60 KB (Block 34 KB, 8-Bit-Heap) sauber abgelehnt
  (`low_memory`). Unverschlüsseltes SMTP an einen Relay im LAN funktioniert.
  Sonst folgt ein Wiederholversuch nach 5/15/30 min.
* Während eines Versands (wenige Sekunden) kann die API wegen ihres
  Speicherschutzes kurz mit 503 antworten.
* Funk- und Processor-Task sind davon nicht betroffen: statische Puffer,
  Core 1.

**Berichte:**
* Tages-, Wochen- und Monatsbericht zu einer einstellbaren Ortszeit. Ist
  das Gerät zur Sendezeit aus, wird bis zu 3 h später nachgeholt.
* Inhalt wählbar: Stände und Stichtagswerte, Verbrauch, Tagestabelle von der
  SD-Karte, Empfang, System.
* Der Verbrauch wird gegen den Stand gerechnet, der beim vorigen Bericht
  derselben Art gespeichert wurde (NVS `ms_mail`/`st`, ein Schreibvorgang je
  Bericht). Er ist damit auch ohne SD-Karte verfügbar. Der Zeitpunkt des
  Bezugswerts steht im Bericht.
* „Jetzt senden“ verschickt eine Vorschau und ändert die Bezugswerte nicht.

**Warnungen** werden beim Eintreten gemeldet und frühestens nach
`alert_repeat_hours` wiederholt:

| Warnung | Auslöser |
|---|---|
| Zähler nicht empfangen | länger als N Stunden kein Telegramm |
| Gerätestatus | Statusbyte des Zählers: Batterie schwach oder Fehler |
| Tagesverbrauch | Verbrauch seit Mitternacht über dem Grenzwert, einmal pro Tag |
| Dauerverbrauch | nach 24 h Beobachtung keine einzige Stunde ohne Verbrauch (mögliches Leck; Auflösung 1 L) |
| SD-Karte | fehlt, unformatiert, voll oder Schreibfehler, während die Aufzeichnung aktiv ist |
| Neustart | Reset durch Absturz, Watchdog oder Unterspannung |

**Datenschutz:**
* Mails enthalten nur eingetragene Zähler.
* Das SMTP-Passwort ist write-only: Die API liefert es nie aus, es landet in
  keinem Log. Es wird nur an den Server gesendet, für den es eingegeben wurde
  (Regel wie D14).
* NVS ist nicht verschlüsselt.

## D20 – Speicheraufteilung ab 0.8.0 (2026-12-02)

* **Partitionen:** `min_spiffs.csv` mit 2 × 1,9 MB App-Slots (OTA-fähig) und
  128 KB LittleFS (Weboberfläche etwa 50 KB).
  * NVS bleibt bei 0x9000, die Einstellungen überstehen den Wechsel.
  * Der Wechsel erfordert einmal das Flashen von Firmware und Dateisystem
    per USB.
* **Statischer RAM:** Auf dem ESP32 mit Arduino sind statische Variablen
  auf etwa 124 KB begrenzt (BT-Reserve). Mit 0.7.1 waren 123 KB belegt.
  * Geräteliste (20 KB) und Telegramm-Ring (11 KB) werden deshalb beim Start
    einmalig auf dem Heap angelegt. Der Gesamtverbrauch ändert sich dadurch
    nicht.
  * Die neuen Module legen große Puffer (Verlauf, Mail-Inhalt) nur bei Bedarf
    an.

## D21 – Hersteller-, Geräte- und Decodererweiterung (2026-12-02)

**Ziel:** Jedes empfangene Gerät wird nach Hersteller, Geräteart und – soweit
bekannt – Modell eingeordnet, auch wenn der Inhalt verschlüsselt ist. Messwerte
werden nur angezeigt, wenn sie tatsächlich dekodiert wurden.

**Architektur (`lib/wmbus`):**
* `wmbus_catalog` – Flash-Tabellen, erzeugt von `tools/gen_catalog.py`:
  1 591 Herstellerkennungen (DLMS-FLAG-Liste), 139 Gerätefamilien mit 357
  Erkennungskennungen (Hersteller, Version, Gerätetyp), Geräteklasse,
  Decoder und Unterstützungsstufe. Binärsuche, kein RAM.
* `wmbus_values` – Decoderauswahl (`selectDriver`, nur Kopf + 1 Byte, keine
  Datenbanksuche im Prozessor) und herstellerspezifische Decoder. Diese
  wandeln proprietäre Nutzdaten in gewöhnliche Datensätze um; Hauptwert,
  Zusatzwerte, MQTT/HA, SD-Log, E-Mail und die Messwertliste nutzen damit
  denselben Pfad. Neue Formate brauchen nur eine weitere `expand…`-Funktion.
* `wmbus_records` – EN 13757-3 um die VIF-Erweiterungstabellen 0xFD und
  0xFB (Fehlerflags, Versionen, Zähler, Spannung, Strom, Luftfeuchte,
  Batterie-Restlaufzeit, …), kombinierbare VIFE (vorwärts/rückwärts),
  Datum Typ I und Gleitkommawerte erweitert.
* `wmbus_crypto` – AES-128 (portabel, ohne Heap), siehe D22.
* Herstellerspezifische CI 0xA0–0xB7 werden als solche erkannt und nur mit
  passendem Decoder ausgewertet, sonst `unsupported_format` – **nie** als
  „verschlüsselt“. Die AFL-Schicht (CI 0x90) wird übersprungen, damit der
  Security Mode dahinter sichtbar wird; die ELL-Sitzungsnummer liefert, ob
  ELL-Inhalte wirklich verschlüsselt sind.

**Decoder:** generisch OMS/EN 13757-3; QUNDIS-Kurztelegramm (Q water, Q heat,
Q caloric; Block 0D FF 5F inkl. zwölf Volumendifferenzen); Techem MK Radio 3
und 4 (CI A2); Techem FHKV data III (CI A0/A2); Ei Electronics Ei6500-OMS
(benannte Felder: Alarme, Demontagen, Testknopf, Installation, Verschmutzung,
Batteriespannung, Hindernisabstand, Statusbits).

**Unterstützungsstufen** (`docs/COMPATIBILITY.md`, API `support_level`):
1 Hersteller bekannt, 2 Geräteart erkannt, 3 Modell identifiziert,
4 Decoder implementiert, 5 mit Referenztelegrammen getestet, 6 mit realer
Hardware verifiziert. Eine Familie, deren Referenzwerte der generische
Decoder nicht trifft, bleibt auf Stufe 3. Modell „vermutet“ heißt: nur über
eine Platzhalter-Version erkannt.

**Quellen und Lizenzen:**
* Herstellerliste: wmbusmeters `src/manufacturers.h` (CC0), Inhalt =
  DLMS-FLAG-Kennungen.
* Erkennungskennungen, Feldbedeutungen der Herstellerformate und
  Testtelegramme: wmbusmeters (GPL-3.0). Übernommen werden nur Fakten
  (Kennungen, Byte-Positionen, Bitbedeutungen) und die öffentlichen
  Testtelegramme für den Test; kein Treibercode, keine Texte. Die Decoder
  sind eigenständig implementiert.
* EN 13757-3/-4/-7 und OMS für die Standardteile.

**Bewusst nicht umgesetzt:** Diehl/Sappel IZAR (PRIOS-Verschleierung mit
bekannten Standardschlüsseln – für fremde Zähler wäre das eine Umgehung von
Zugriffsschutz; seit D61 für eigene, eingetragene Zähler umgesetzt),
Kamstrup-Kompaktrahmen (CI 0x79), Apator-, Engelmann-, Kamstrup- und
Techem-Wärmezähler-Spezialformate, Mode 7 und ELL-AES-CTR (siehe D22).
Diese Geräte werden erkannt und als „Format nicht unterstützt“ bzw.
„Verfahren nicht unterstützt“ angezeigt.

**Fremdgeräte:** Wie bisher (D10/D12) nur RAM, nur Hauptwert, keine Rohdaten.
Die ausführliche Messwertliste gibt es nur für eigene Telegramme aus dem
Ringpuffer. Fremde Telegramme werden nie entschlüsselt.

**Speicher:** Statischer RAM +344 B (Schlüssel, Zähler), Geräteliste
unverändert 112 B je Eintrag (neue Felder im Ausrichtungsrest, per
`static_assert` gesichert), Flash +87 KB (Katalog ~55 KB).

## D22 – AES-Schlüssel eigener Zähler (2026-12-02)

* Hinterlegung je eigenem Zähler über Web („Eigene Zähler“ → Schlüssel),
  `PUT /api/v1/meters/{id}/key` oder `meterscope.py meters key-set ID`
  (Eingabe verdeckt, nie als Argument). Setzen und Löschen verlangen das
  API-Token auch im offenen Zugriffsmodus.
* Write-only: Die API gibt nur `key_set` zurück. Der Schlüssel erscheint in
  keinem Log, keinem Export, keinem WebSocket-Ereignis und nicht im
  Diagnoseexport. Puffer werden nach Gebrauch überschrieben.
* Speicherung: NVS-Namensraum `ms_keys`, Schlüssel = Zähler-ID. NVS ist nicht
  verschlüsselt: Wer das Gerät physisch ausliest, kann den Schlüssel lesen.
  Beim Entfernen des Zählers wird der Schlüssel gelöscht.
* Verfahren: OMS Security Mode 5 (AES-128-CBC, IV = M + A + 8 × ACC, Prüfung
  auf 2F 2F) für kurze und lange TPL-Köpfe; QUNDIS-Kurztelegramm mit
  demselben Verfahren, IV aus der Enhanced-ID des Zählers, falls vorhanden
  (Funkmodule Typ 0x37). Ein falscher Schlüssel ergibt
  `decryption_failed`, nie erfundene Werte.
* Nicht unterstützt (werden als `method_not_supported` gemeldet): Mode 7
  (Schlüsselableitung mit Nachrichtenzähler aus der AFL), ELL AES-CTR,
  Modes 8–13. Es gibt keine öffentlichen Testtelegramme mit Schlüssel, mit
  denen eine Umsetzung geprüft werden könnte.
* Entschlüsselt wird im Prozessor-Task (Priorität 10, Core 1), nie im
  Funk-Task; Software-AES braucht für ein volles Telegramm unter 1 ms.
  API und SD-Log entschlüsseln gespeicherte Telegramme bei Bedarf erneut.

## D23 – Heap-Reserve für den Webserver (2026-12-02)

**Befund (0.9.0 auf Hardware):** Mit geöffneter Weboberfläche brach der
Webserver mehrfach mit `std::bad_alloc` ab (Antwortpuffer `cbuf`,
WebSocket-`makeSharedBuffer`, HTTP-Header) → Neustart, nach drei Abstürzen
Safe Mode. Ursache: Der byte-adressierbare Heap (~31 KB) zerstückelt; die
größeren Geräteliste-Seiten (Erkennungsfelder) und mehrere Browser-Tabs
reichten für eine fehlgeschlagene Anforderung. Funk war nie betroffen
(0 FIFO-Überläufe, 0 Queue-Verluste).

**Maßnahmen:**
* JSON-Antworten und WebSocket-Ereignisse werden in einen einzigen
  `malloc`-Puffer serialisiert (NULL statt Ausnahme) und gegen den größten
  freien Block geprüft; sonst `503 low_memory` bzw. verworfenes Ereignis.
  HTTP-Antworten werden aus dem Puffer stückweise gesendet (kein zweiter
  Puffer in voller Größe). Überlaufene JSON-Dokumente → 503.
* Pauschale Vorprüfung der API von 8 KB Block / 14 KB frei auf 4 KB / 12 KB
  gesenkt: Bei 26 KB freiem, aber zerstückeltem Heap wurde sonst jede Anfrage
  abgelehnt.
* Geräteliste 8 statt 16 Einträge je Seite, kompakte Felder; Live-Ereignisse
  ohne Datensatzliste (Detail per `GET /telegrams/{seq}`); Web-UI lädt die
  Geräteliste alle 30 s statt 10 s und nicht in Hintergrund-Tabs, wiederholt
  503-Antworten automatisch.
* Mehr Reserve: Geräteliste 160 statt 192 Einträge (−3,6 KB), Telegrammring
  24 statt 32 (−2,9 KB), WebSocket-Warteschlange 8 statt 16 Nachrichten je
  Client, höchstens 2 Live-Ansichten gleichzeitig.

**Grenze:** Die Bibliothek ESPAsyncWebServer bricht bei jeder fehlgeschlagenen
`new`-Anforderung ab; das lässt sich nicht vollständig abfangen. Unter
künstlicher Dauerlast (Abfrageschleife ohne Pause plus Weboberfläche) bleibt
ein Restrisiko. Ein Board mit PSRAM (z. B. ESP32-S3) behebt die Ursache.


## D24 – Token-Prüfung abgeschaltet (2026-12-03, Nutzerentscheidung)

**Entscheidung des Nutzers:** Das Gerät läuft im eigenen Netz; ein API-Token wird dort nicht gebraucht. Alles,
was das Token betrifft, wird deaktiviert, der Code bleibt erhalten. Ersetzt D11 Punkt 2 (Token für
WLAN-Änderungen, Netzwerk-Reset, Neustart und Zugriffsmodus) bis auf Widerruf.

Umsetzung (0.9.5):

* `core::kTokenAuthEnabled = false` (`src/core/auth.h`). Die HTTP-API fragt kein Token mehr ab, auch nicht für
  WLAN-Änderungen, Neustart und AES-Schlüssel. Der Zugriffsmodus ist fest „open“; `PUT /access` antwortet
  `not_supported`. `GET /access` meldet `token_auth: false` und eine leere Liste `token_required_for`.
* Weboberfläche: keine Token-Abfrage, keine Anmelde-/Abmeldeknöpfe, statt der Zugriffsumschaltung ein Hinweis
  auf den Betrieb nur im vertrauenswürdigen Netz.
* Unverändert: Token und AP-Passwort werden weiter erzeugt und sind per USB (`auth show`) abrufbar; der Setup-AP
  bleibt mit Passwort geschützt; AES-Schlüssel bleiben write-only.

**Folge:** Jeder im WLAN kann alles bedienen, auch WLAN-Einstellungen ändern, das Gerät neu starten oder
AES-Schlüssel eigener Zähler setzen bzw. löschen (lesen weiterhin nicht). Nur in einem vertrauenswürdigen Netz
betreiben, kein Portforwarding, kein UPnP (wie bisher). Wieder einschalten: Konstante auf `true` setzen, neu bauen.

## D25 – Aufzeichnung im internen Flash ohne SD-Karte (2026-12-04, Firmware 0.9.9)

**Anlass:** Der Heltec V4 hat keinen SD-Slot; der Nutzer hat kein SD-Modul zum Testen und wünscht Logging im
Flash, „wichtig ist, dass der Speicher nicht überläuft“.

**Entscheidung:**

* Eigene Partition `mslog` (LittleFS, 9,3 MB) in `partitions/meterscope_16MB.csv` für 16-MB-Boards; Web-Assets
  bleiben in `spiffs` (1 MB). `mslog` steht vor `spiffs`, weil PlatformIO `uploadfs` die letzte
  SPIFFS-Partition beschreibt. Zwei App-Slots à 3 MB bleiben für späteres OTA.
* Dieselbe Aufzeichnungslogik wie bei SD (`storage::`), Medium wird beim Start gewählt: SD, wenn das Boardprofil
  einen Slot hat, sonst Flash, wenn `mslog` existiert, sonst keines.
* Tagesdateien `tel/<id>/JJJJ-MM-TT.csv` statt Monatsdateien, damit das Aufräumen in kleinen Schritten löschen
  kann. Tageswerte `daily/<id>.csv` werden nie automatisch gelöscht.
* Schreiben gebündelt: Telegramme warten im RAM-Ring (PSRAM) und werden alle `flush_minutes` (Standard 15,
  1–60) als Block geschrieben, außerdem vor einem geplanten Neustart, auf Anforderung („Jetzt schreiben“) und
  wenn der Ring halb voll ist. Grund: Flash-Schreiben hält auf dem ESP32-S3 den Cache an (auch PSRAM-Zugriffe).
* Überlaufschutz: Reserve max(256 KB, 10 % der Partition). Vor jedem Block die ältesten Tagesdateien löschen,
  bis die Reserve frei ist (danach `unsynced.csv`); reicht das nicht, Zustand `full` und Aufzeichnung pausiert.
  Aufbewahrung in Monaten gilt zusätzlich.
* Aufzeichnung auf Flash standardmäßig **aus** (Flash-Verschleiß, Schreiblatenz); Einschalten in der
  Oberfläche oder per API.
* Automatisch formatiert wird nur eine Partition ohne LittleFS-Superblock (leer/neu). Ein beschädigtes
  Dateisystem bleibt unangetastet (Zustand „kein Dateisystem“), Löschen nur über die Format-Aktion mit
  Bestätigung.

**Folgen:** Wechsel auf die neue Partitionstabelle erfordert einmal das Neu-Hochladen des Web-Dateisystems;
NVS bleibt erhalten. Die Aufzeichnung verliert bei Stromausfall höchstens die noch nicht geschriebenen
Telegramme (bis `flush_minutes`), die RAM-Historie bleibt davon unberührt. Ein SD-Modul mit wählbaren Pins am
Heltec ist zurückgestellt (kein Modul zum Testen).

**Nachtrag 0.9.10 (2026-12-04):** Messung mit Flash-Zählern (`flash_wear`) ergab etwa eine Blocklöschung je
Telegramm, weil abwechselnd an zwei Zählerdateien angehängt wurde und LittleFS beim erneuten Öffnen den letzten
Block kopiert. Seitdem sammelt ein 32-KB-Puffer (PSRAM, sonst nur bei viel freiem internem RAM) die Zeilen
eines Durchgangs und schreibt je Datei einmal: ~3 Löschungen je 15-Minuten-Block statt ~20, 183 ms statt
1,3 s. Das Schreibintervall bleibt bei 15 min (Kompromiss aus Datenverlust bei Stromausfall und Anzahl der
Unterbrechungen); für den Verschleiß wäre auch 1 min unbedenklich. Siehe TEST_REPORT 04.12.2026 (0.9.10).

## D26 – C-Frame-Typ-Byte mit einem Bitfehler annehmen (2026-12-04, Firmware 0.9.12)

**Anlass:** Die Fehlstart-Diagnose (0.9.11, ISSUE_HELTEC_EMPFANG Kandidat 3) zeigte, dass am Heltec V4.3 rund
45 % der verworfenen Frame-Anfänge echte C-Telegramme sind, deren Frame-Typ-Byte (`0xCD`/`0x3D` nach `0x54`)
genau einen Bitfehler hat (T3: ~35 %). Bisher wurde exakt verglichen und der Frame verworfen.

**Entscheidung:** Ein Bitfehler im Frame-Typ-Byte wird toleriert, die Zuordnung A/B erfolgt nach dem kleineren
Abstand (Abstand zwischen `0xCD` und `0x3D` ist 4 Bit, also eindeutig). Gültigkeit entscheiden unverändert die
CRC-Blöcke; das Byte selbst wird nicht gespeichert (Link-Daten beginnen danach). Zähler `c_prefix_fixed` /
`c_prefix_fixed_crc_ok` machen den Effekt sichtbar. Build-Flag `MS_STRICT_C_PREFIX` stellt das alte Verhalten
für Vergleiche wieder her. Gilt für beide Funkchips (gemeinsamer Code im Radio-Task).

**Folgen:** +2,6 % (V4.3) bzw. +2,8 % (V4.2) gültige Frames gemessen. Fehlerhafte korrigierte Frames belegen den
Empfänger kurz (< 0,5 % der Zeit). Ein Frame mit zufällig gültiger CRC trotz Fehlern ist durch die
CRC-16 je Block so unwahrscheinlich wie bisher.

## D27 – WLAN-Sendeleistung abhängig vom WLAN-Pegel (2026-12-04, Firmware 0.9.13, Nutzerentscheid)

**Anlass:** Am Heltec V4.3 kostet das eigene WLAN den 868-MHz-Empfang gültige Frames durch Bitfehler (ohne WLAN
+7 %, mit 8,5 statt 20 dBm Sendeleistung +5,5 %, TEST_REPORT 04.12.). Eine feste Absenkung machte ein Board mit
−80 dBm WLAN-Pegel aber kaum erreichbar.

**Entscheidung:**

* Nur auf dem Heltec V4 (gemessener Nutzen); T3 und andere Boards behalten die Treiber-Standardleistung.
* Absenkung auf 8,5 dBm, wenn der geglättete Stationspegel (RSSI, Mittel alle 5 s) 60 s lang bei −60 dBm oder
  besser liegt. Sofort zurück auf 20 dBm, wenn das Mittel unter −68 dBm fällt (oder ein Einzelwert unter
  −73 dBm), die Verbindung abreißt, der Access Point läuft, eine Netzänderung getestet wird oder eine
  WLAN-Suche läuft. Nach jedem Neustart der Station beginnt der Treiber mit voller Leistung.
* Anzeige in `/network` (`station.tx_power_dbm`, `tx_power_mode`, `tx_power_changes`), Wechsel im Log.
* Build-Flag `MS_WIFI_TX_POWER` legt die Leistung stattdessen fest (Tests).

**Folgen:** Bei gutem WLAN weniger Störung des Empfängers, bei schwachem WLAN unverändert volle Reichweite. Die
Schwellen sind aus wenigen Messungen abgeleitet (−50 dBm mit 8,5 dBm problemlos, −80 dBm nicht); die
Lücke von 8 dB verhindert ständiges Umschalten.

## D28 – Status-LED (2026-12-04, Firmware 0.9.14, Nutzeranforderung)

**Anlass:** Viele ESP32-Boards haben eine LED (T3 V1.6: GPIO 25, Heltec V4: GPIO 35). Sie soll ohne Display und
Weboberfläche zeigen, was das Gerät tut.

**Entscheidung:**

* Eigenes Modul `board/status_led` im 10-ms-Takt (seit 0.9.15 ohne eigenen Task, siehe D33). Es liest nur
  Zähler und Zustände; Radio- und Verarbeitungstask rufen das Modul nie auf (Architekturregel: Funk zuerst).
* Muster nach Priorität: „Gerät finden“ (4 Hz, 15 s) > abgesicherter Modus (Dreifachblitz) > Funkfehler (2 Hz)
  > Einrichtung über Access Point (1 s an/aus) > Heim-WLAN länger als 30 s weg (Doppelblitz) > Empfang
  gestoppt (langer Puls). Darüber Ereignisse: Blitz bei jedem Telegramm eines eigenen Zählers (Standard an),
  optional schwaches Flackern bei jedem gültigen Frame und ein Lebenszeichen alle 5 s.
* Helligkeit per LEDC-PWM (quadratische Kurve), Nachtpause nach Ortszeit, „Gerät finden“ wirkt auch dann.
* Pin: LED des Boardprofils oder ein frei wählbarer GPIO (aktiv-low wählbar). Prüfung mit dem neuen
  `core::gpioProblem` (chipabhängig) und gegen die Display-Pins; Funk-, SD-, FEM- und Flash-Pins sind gesperrt.
* API `GET/PUT /led`, `POST /led/action` (`locate`, `stop`), USB-Befehle `led`, `led_set`, `led_action`;
  Einstellungen in NVS `ms_led`, geschrieben nur beim Speichern.

**Folgen:** Heltec-V4-Profil hat jetzt `led = 35` (Heltec-Pinbelegung V3/V4, LED an = HIGH). Ob die LED an GPIO 35
sichtbar leuchtet, ist am Gerät noch zu bestätigen. Die LED wird auch bei ausgeschalteter Funktion als Ausgang
initialisiert (LOW), damit „Gerät finden“ immer funktioniert.

## D29 – Verbrauch und 7-Tage-Diagramm auf dem Display (2026-12-04, Firmware 0.9.14, Nutzeranforderung)

**Anlass:** Das Display soll neben dem Zählerstand den Verbrauch zeigen (heute, Woche, Monat).

**Entscheidung:**

* Zwei neue Seitentypen je eigenem Zähler: `consumption` (heute groß, darunter gestern, Woche ab Montag,
  Monat ab dem 1.) und `chart` (Balken der letzten 7 Tage, heute als Umriss, Tage ohne Daten mit Strich,
  Tagesdurchschnitt).
* Quelle sind die gespeicherten Tageswerte (`storage::readDays`, erster/letzter Stand je Tag). Verbrauch eines
  Zeitraums = letzter Stand im Zeitraum minus letzter Stand davor (ohne Vortag: erster Stand des ersten Tags).
  Keine Interpolation; fehlen Tage, sinkt der Wert nicht künstlich, sondern wird über die Lücke gerechnet.
* Zwischenspeicher je Zähler, neu gelesen alle 60 s oder bei neuem Telegramm; Lesen mit 50 ms Wartezeit, das
  Display wartet nie länger auf die Aufzeichnung.
* Wasser in Litern, solange alle Werte unter 10 m³ liegen, sonst in der Zählereinheit mit Dezimalkomma.
* Seiten nur, wenn die Aufzeichnung (SD oder Flash) eingebunden ist. Bestehende Display-Einstellungen (Version 1)
  werden beim ersten Start auf Version 2 gehoben und bekommen beide Seiten dazu.

**Nebenbefund:** Die Pinprüfung des Displays nutzte auf dem ESP32-S3 die Regeln des klassischen ESP32 (bot die
Flash/PSRAM-Pins 26–32 an, sperrte 34–39 als „nur Eingang“). Neu `core/gpio_check` mit getrennten Regeln je Chip.

## D30 – Überarbeitung der Weboberfläche (2026-12-04, Firmware 0.9.14, Nutzeranforderung)

Formulare in Gruppen (`fieldset`), Zusatzoptionen direkt unter dem Feld, zu dem sie gehören (Passwort löschen,
mDNS), abhängige Eingaben neben ihrem Schalter und gesperrt, solange er aus ist. Zeitzone als Auswahl mit
eigener POSIX-Angabe als Ausweg. Englische Zustände übersetzt (WLAN, Funk, Resetursache, Akku, CRC,
Dekodierstatus), Dezimalkomma bei dBm/MHz, Schaltflächen nach Wirkung beschriftet, „…“ bei Schaltflächen mit
Rückfrage. Geräteliste seitenweise (50), „Liste leeren“ mit Rückfrage. Neue Seite „Display und LED“.

## D31 – Tagesverlauf je Stunde, Dashboard-Karussell (2026-12-04, Firmware 0.9.15, Nutzeranforderung)

**Anlass:** Das Dashboard zeigte nur die Signalstärke des zuletzt gehörten Zählers. Gewünscht: alle eigenen Zähler
(wischen), Umschaltung Verbrauch/Signal, Standard „Verbrauchsverlauf am Tag“. Der Verlauf zeigte bei nur einem Tag
mit Daten einen einzigen, seitenbreiten grauen Balken.

**Entscheidung:**

* Der laufende Tageswert je Zähler (`Agg`, RAM) führt zusätzlich je Ortsstunde den letzten Stand (als `float`-
  Abstand zum ersten Stand des Tages) und die Zahl der Telegramme mit Wert – 120 Byte je Zähler, 960 Byte für 8
  Zähler. Nach einem Neustart wird er wie bisher aus den Telegrammdateien neu aufgebaut, jetzt mit Stunde.
* `GET /history?resolution=hour` liefert die Stunden des laufenden Tags bis zur aktuellen Stunde. Startwert ist
  der letzte Stand des Vortags aus der Tageswertdatei; fehlt er, zählt der Tag ab dem ersten Telegramm (`partial`).
  Nur mit eingeschalteter Aufzeichnung (SD oder Flash) – ohne sie gibt es keinen gespeicherten Tagesverlauf.
* Dashboard: Karussell mit einer Seite je eigenem Zähler (Wischen per CSS-Scroll-Snap, Pfeile, Punkte,
  Pfeiltasten), Umschalter „Verbrauch heute | Signal“ (Standard Verbrauch, Wahl im Browser gespeichert).
  Wasser in Litern. Stundenwerte werden höchstens einmal pro Minute neu geladen, sofort bei neuem Telegramm.
* Verlauf: Tagesbereiche zeigen immer alle Tage des Zeitraums (leere Tage als Lücke), der erste, unvollständige
  Tag schraffiert statt grau.

## D32 – Zeitzone gegen Rücksetzen durch configTime() absichern (2026-12-04, Firmware 0.9.15)

**Befund:** Auf den Heltecs stand in den Aufzeichnungen UTC als Ortszeit (Spalte 1 = Spalte 2), der T3 war korrekt.
Arduinos `configTime()` (Start von NTP nach WLAN-Verbindung) setzt `TZ` auf UTC. Die Firmware merkte sich nur,
welche Zone sie selbst zuletzt gesetzt hatte, und setzte sie danach nicht erneut. Auf dem T3 lief NTP vor der
ersten Umrechnung, auf dem Heltec danach – deshalb nur dort.

**Entscheidung:** Vor jeder Umrechnung wird die tatsächliche Umgebungsvariable `TZ` mit der gewünschten Zone
verglichen und bei Abweichung neu gesetzt.

**Folgen:** Betroffen waren auf den Heltecs Ortszeit in den CSV-Dateien, Tagesgrenzen (Tageswechsel eine Stunde zu
spät), Nachtmodus von Display und LED sowie die Berichtszeiten der E-Mail. Die bereits geschriebenen Zeilen vom
04.12. bleiben unverändert (UTC als Ortszeit); der Tagesverlauf dieses Tages ist bis 18 Uhr um eine Stunde
verschoben.

## D33 – Weniger RAM-Spitzen auf Boards ohne PSRAM (2026-12-04, Firmware 0.9.15, nach Hänger des T3)

**Befund:** Nach dem Flashen von 0.9.15 hing der T3 (ESP32-PICO-D4, kein PSRAM) beim Laden der Weboberfläche:
freier Heap minimal 460 Byte, eine Web-Datei kam als 404, danach keine Antwort mehr. Gemessen kostet jede
gleichzeitig ausgelieferte Datei rund 9,6 KB (Sendepuffer des Webservers, lwIP-Puffer, offene LittleFS-Datei);
JavaScript und CSS parallel drückten das Minimum von 28 KB auf 10,8 KB, mit API-Abfragen und WLAN-Puffern darunter
bis auf null. Die API-Abfragen selbst fallen kaum ins Gewicht.

**Entscheidung:**

* Status-LED ohne eigenen Task: das 10-ms-Muster läuft als `esp_timer`-Rückruf (kurz, nur Zähler lesen und PWM
  setzen), der langsame Teil (Zustände, Nachtzeit, Konfiguration) in `led::loopOnce()` im Arduino-Loop. Spart den
  Task-Stack.
* Die Tageswerte für die Verbrauchsseiten des Displays werden nur während des Ladens auf dem Heap gehalten statt
  dauerhaft als statisches Feld.
* Das Stylesheet wird beim Bauen der Web-Dateien in `index.html` eingebettet. Danach läuft beim Seitenaufbau
  immer nur eine größere Übertragung gleichzeitig (Startseite, dann JavaScript). Ein leeres Inline-Icon verhindert
  die zusätzliche Anfrage nach `/favicon.ico`.
* Ist der Heap knapp (weniger als 12 KB frei) oder läuft gerade der E-Mail-Versand, beantwortet der
  Server Startseite und Web-Dateien mit `503` und `Retry-After: 2` statt sie zu öffnen; die Seite lädt sich dann
  bis zu viermal mit wachsender Pause neu und zeigt danach einen Hinweis. Zähler `low_memory_rejects` in
  `/diagnostics`.

**Folgen:** Gilt für alle Boards; auf den Heltecs mit PSRAM ändert sich nur, dass die LED im Timer läuft. Der
Funkempfang war vom Hänger nicht als Ursache betroffen, wurde durch ihn aber unterbrochen – genau das soll diese
Entlastung verhindern.

## D34 – Neuer Name WMBusRadar (2026-12-04, Firmware 0.9.16, Nutzerentscheidung)

**Anlass:** „MeterScope“ ist als Produkt- und Projektname bereits vergeben. Der Nutzer wollte einen Namen mit
„wMBus“ und hat aus geprüften Kandidaten (GitHub-Namenssuche und Websuche ohne Treffer; keine Markenregisterprüfung)
**WMBusRadar** gewählt.

**Entscheidung:**

* Sichtbarer Name überall WMBusRadar: Weboberfläche, Display-Startbild, E-Mail (Absendername, Betreff, X-Mailer),
  Home-Assistant-Gerätename, serielle Startmeldung, OpenAPI-Titel, README, CLI `tools/wmbusradar.py`.
* Standardwerte nur für neue Konfigurationen: Hostname `wmbusradar-xxxx`, Setup-AP `WMBusRadar-XXXX`, MQTT-Präfix
  `wmbusradar`, MQTT-Client-ID `wmbusradar-<mac6>`. Gespeicherte Werte (Hostname, AP-SSID, MQTT-Präfix) bleiben
  unverändert – keine stille Änderung der Nutzerkonfiguration; wer will, ändert sie in der Oberfläche.
* Unverändert aus Kompatibilitätsgründen: NVS-Namensräume `ms_*` (sonst Verlust aller Einstellungen), Ordner
  `/meterscope` auf SD-Karte und Flash (sonst unsichtbare Aufzeichnungen), MQTT-Node-ID `meterscope_<mac6>` (HA-Geräte-
  kennung und Teil jeder unique_id; eine Änderung erzeugte neue Geräte ohne Verlauf), Build-Makros `MS_*`.
* CLI: Token aus `WMBUSRADAR_TOKEN` oder weiterhin `MESCOPE_TOKEN`; eine vorhandene `tools/meterscope.local.json` wird
  weiter gelesen.
* Das HA-Gerät meldet als Modell jetzt den Boardnamen statt fest „LILYGO T3 LoRa32“.

**Erledigt (04.12.2026, auf Wunsch des Nutzers):** GitHub-Repository in `SleXx88/WMBusRadar` umbenannt; GitHub leitet
die alte Adresse weiter. **Offen:** Umbenennung des lokalen Projektordners (nur auf Wunsch des Nutzers).

## D35 – Eigenes Logo (2026-12-04, Nutzeranforderung)

**Endfassung (Nutzervorgabe vom 04.12.2026 abends):** Wasserzähler von vorn (achteckiges Gehäuse mit Rohrstutzen,
Zählwerk mit vier Ziffern, Kontrollscheibe), rechts oben drei Funkbögen, unten rechts eine Lupe mit
Empfangsbalken. Der Nutzer hat die Vorlage als Bild geliefert (`entwuerfe/6-vorlage.png`); `tools/gen_logo.py`
baut sie als SVG aus Grundformen nach (Abweichung zur Vorlage 1,6 % der Pixel, nur Kanten).

Farben (Nutzerwunsch): das Lila der Oberfläche `#7c3aed` (`--accent`) statt des dunkleren Lilas der Vorlage, und Weiß.
Auf dem dunklen Hintergrund (`#0b0b0f`) hat dieses Lila nur 3,4 : 1 Kontrast, die Funkbögen und die Außenkontur
wären damit knapp. Deshalb umgibt ein schmaler weißer Rand (12 von 1070 Einheiten) die ganze Silhouette: auf
dunklem Grund klar abgesetzt, auf hellem Grund praktisch unsichtbar. Innen: Weiß auf Lila 5,7 : 1.

Zwei Varianten:
* `wmbusscope.svg` – nur das Symbol, quadratisch (Seitenleiste, Favicon, App-Symbol).
* `wmbusscope-text.svg` (weiße Schrift, für dunklen Grund) und `wmbusscope-text-dark.svg` (dunkle Schrift, für
  hellen Grund) – Symbol mit Schriftzug „wMBusScope“. Schrift: DejaVu Sans Bold (freie Lizenz), in Pfade
  umgewandelt, damit sie ohne installierte Schrift überall gleich aussieht. Das README wählt die Variante über
  `prefers-color-scheme`.

Weg dorthin (alle am 04.12.2026): erste Fassung „W“ als Antenne mit Funkbögen; fünf Entwürfe
(`docs/logo/entwuerfe/`, Vergleich in `vergleich.png`), gewählt das Rollenzählwerk, umgefärbt in Lila, danach
weiße Rollen „w S“ auf lila Kachel (`entwuerfe/3a-lila-ws.svg`, Firmware 0.9.18); ersetzt durch die Vorlage des
Nutzers.

Dateien in `docs/logo/`: die drei SVGs, `wmbusscope-512.png`, `wmbusscope-192.png`, `wmbusscope-text*.png`
(1200 px breit), `apple-touch-icon.png` (180 px, weißer Grund, iOS rundet die Ecken selbst), `favicon.ico`
(16/32/48). Die Oberfläche bettet das Symbol als Logo der Seitenleiste und als Favicon (Daten-URL) in
`index.html` ein – keine zusätzliche Anfrage beim Seitenaufbau, wichtig für Boards ohne PSRAM (D33).
`favicon.ico` und `apple-touch-icon.png` liegen zusätzlich im Dateisystem für Browser, die sie selbst anfragen.

## D36 – Heap-Spitzen bei API-Antworten und Seitenaufbau (2026-12-04, Firmware 0.9.17)

**Befund:** Der T3 fiel unter wiederholter Seitenlast auf 2,7–4 KB freien Heap, die 503-Sicherung (D33) griff. Ein
neuer Einbruchsrekorder (`core/heap_watch`, 5-ms-Abtastung, die letzten 4 Einbrüche unter 8 KB samt den letzten
Aktivitäten des Webservers in `/diagnostics` → `heap_watch`) zeigte drei Ursachen:

1. API-Antworten hielten beim Senden gleichzeitig das JSON-Dokument, den daraus erzeugten Text, den Sendepuffer und die
   lwIP-Puffer. Bei 4,7 KB Antwort (`/devices`, `/display`) kostete das deutlich über 15 KB.
2. Die Displayseite holte alle 2 s die volle `/display`-Antwort, davon 4,6 KB GPIO-Übersicht, die nur das Formular
   braucht.
3. Der Browser lud `app.js` schon, während die Startseite noch übertragen wurde (zwei Dateiübertragungen gleichzeitig).

**Entscheidung:**

* `sendJson()` gibt das Dokument nach dem Serialisieren frei, der Handler die Anfrageparameter nach der Verarbeitung.
* `GET /display?gpio=0` liefert den Zustand ohne GPIO-Übersicht (840 statt 4 758 Byte); die 2-s-Aktualisierung nutzt es.
* Die Startseite fügt `app.js` erst nach `DOMContentLoaded` ein, also nach vollständigem Empfang der Seite.
* Der Einbruchsrekorder bleibt als Diagnose im Betrieb (424 Byte RAM, ein Heap-Abruf je 5 ms im esp_timer-Task).

**Grenzen:** Die 5-ms-Abtastung trifft das exakte Minimum nicht immer (`heap_8bit_min_free` liegt tiefer als der tiefste
erfasste Einbruch). Der verbleibende Einbruch beim Laden der Seite (Startseite und `app.js` kurz hintereinander, noch
nicht bestätigte TCP-Daten) bleibt; ihn weiter zu senken hieße, die lwIP-/WLAN-Puffer je Verbindung zu begrenzen.

## D37 – Neuer Name wMBusScope (2026-12-04, Firmware 0.9.18, Nutzerentscheidung)

Der Nutzer hat den Namen „WMBusRadar“ (D34) durch **wMBusScope** ersetzt, ausdrücklich in dieser Schreibweise
(„w“ klein wie in der Norm „wM-Bus“, „M“, „B“ und „S“ groß). Umsetzung wie bei D34:

* Sichtbarer Name überall wMBusScope: Weboberfläche, Display-Startbild, E-Mail (Absendername, Betreff, X-Mailer),
  Home-Assistant-Gerätename und -Hersteller, serielle Startmeldung, OpenAPI-Titel, README, Code-Kommentare.
* Kleingeschriebene Kennungen bleiben klein: Standard-Hostname `wmbusscope-xxxx`, MQTT-Präfix `wmbusscope`,
  MQTT-Client-ID `wmbusscope-<mac6>`, SMTP-HELO `wmbusscope`. Setup-AP `wMBusScope-XXXX`.
* Gespeicherte Werte (Hostname, AP-SSID, MQTT-Präfix, Client-ID) bleiben, wie sie sind; nur neue bzw. leere
  Konfigurationen bekommen die neuen Standardwerte. Unverändert aus Kompatibilitätsgründen: NVS-Namensräume `ms_*`,
  Ordner `/meterscope`, MQTT-Node-ID `meterscope_<mac6>`, Makros `MS_*`.
* CLI heißt `tools/wmbusscope.py`; Token aus `WMBUSSCOPE_TOKEN`, weiterhin `WMBUSRADAR_TOKEN` und `MESCOPE_TOKEN`;
  lokale Datei `tools/wmbusscope.local.json`, vorhandene `wmbusradar.local.json`/`meterscope.local.json` werden genutzt.
* Partitionstabelle heißt `partitions/wmbusscope_16MB.csv` (Inhalt unverändert), Logo-Dateien `docs/logo/wmbusscope*`.
* GitHub-Repository in `SleXx88/wMBusScope` umbenannt (GitHub leitet die alten Adressen weiter). Der lokale
  Projektordner heißt weiterhin `MeterScope` (nur auf Wunsch des Nutzers umbenennen).
* Historische Einträge in DECISIONS (D34, D35) und TEST_REPORT bleiben mit dem damaligen Namen stehen.

## D38 – Info-Seite und überarbeitete Hilfe (2026-12-04, Firmware 0.9.19, Nutzeranforderung)

* Neue Seite **Info** (`#/info`): Software (Firmware, Build, ESP-IDF, Arduino-Core, API), Projekt (Herausgeber,
  Copyright, Lizenz, GitHub, Issues, Releases), Gerät, Datenschutz, Hinweise (nur Empfang, kein geeichtes
  Messgerät, ohne Gewähr, Herstellernamen nur zur Zuordnung) und die Tabelle der verwendeten Komponenten mit
  Version und Lizenz. Die Projektangaben stehen als Konstanten `ABOUT` und `THIRD_PARTY` in `web/app.js`;
  `THIRD_PARTY` muss bei Bibliothekswechseln mit `platformio.ini` nachgezogen werden.
* `GET /api/v1/system` liefert zusätzlich `arduino` (Version des Arduino-ESP32-Cores).
* Hilfe vollständig überarbeitet: Inhaltsverzeichnis, Einrichtung, Seitenübersicht, Profil „C1T1 breit“,
  AES-Schlüssel, Aufzeichnung, MQTT/Home Assistant, E-Mail, alle LED-Muster, Fehlersuche (inkl. abgesichertem
  Modus: Netzwerk und Weboberfläche sind dort aus), Begriffe, Update per USB.
* Lizenzen der Abhängigkeiten (geprüft an den installierten Paketen): Arduino-ESP32 LGPL-2.1-or-later,
  ESP-IDF Apache-2.0, ESPAsyncWebServer und AsyncTCP LGPL-3.0, ArduinoJson, ThingPulse-OLED und PubSubClient
  MIT, CA-Liste MPL-2.0, Herstellerliste CC0. Die Projektlizenz ist noch nicht festgelegt (`ABOUT.license = null`).
* Menü links (Desktop/Tablet): `overscroll-behavior: contain` und `height: 100dvh`. Vorher scrollte das Mausrad
  am Ende des Menüs die Seite rechts mit, und auf Tablets war `100vh` höher als der sichtbare Bereich, sodass die
  untersten Menüpunkte erst nach dem Scrollen der Seite erreichbar waren.
* Regel ab jetzt (Nutzerwunsch, auch in `CLAUDE.md`): Hilfe und Info bei jeder Änderung mit anpassen.

## D39 – Startlogo und eigener Einrichtungsbildschirm auf dem OLED (2026-12-04, Firmware 0.9.20, Nutzeranforderung)

* Nach dem Einschalten zeigt das Display 2,5 s das Logo mit Schriftzug (1-Bit-Fassung von
  `docs/logo/wmbusscope-text.svg`, 128 × 33 px, erzeugt mit `tools/gen_oled_logo.py` → `src/display/oled_logo.h`)
  und darunter „Version x.y.z“. Die Display-Task läuft mit niedriger Priorität; der Funk startet unabhängig davon.
* Ersteinrichtung (Geräte-WLAN mit erzeugtem Passwort an, kein Heim-WLAN eingetragen – dieselbe Bedingung wie
  bisher für die Passwortanzeige, jetzt `net::setupInfo`): Das Display zeigt **ausschließlich** drei Ansichten im
  Wechsel – Logo mit Version und „Ersteinrichtung“ (4 s), WLAN-Name mit Passwort in großen Einzelzeichen (9 s)
  und einen QR-Code (12 s). Die Seitenauswahl, Ein-/Ausschaltmodus und Nachtmodus der Displayeinstellungen
  gelten in dieser Phase nicht; ein langer Tastendruck schaltet weiterhin aus. Sobald ein Heim-WLAN eingetragen
  ist, gilt wieder die normale Seitenfolge.
* QR-Code: `WIFI:T:WPA;S:<SSID>;P:<Passwort>;;` (Sonderzeichen `\ ; , : "` maskiert), von Android- und
  iOS-Kamera als WLAN-Zugang erkannt. Erzeugt mit der ESP-IDF-Komponente `qrcode` (Nayuki QR Code generator,
  MIT; im Arduino-Core bereits enthalten, keine neue Abhängigkeit), höchstens Version 3 (29 Module) bei
  Fehlerkorrektur L, je Modul 2 × 2 px, dunkle Module auf hellem 64 × 64-Feld (Scanner erwarten eine helle
  Ruhezone). Mit Standard-SSID und 14-stelligem Passwort ~47 Byte (Version 3 fasst 53). Passt der Text nicht,
  entfällt die QR-Ansicht. Rechts daneben „Mit Kamera scannen, dann im Browser:“ und die AP-Adresse.
  Der Code wird nur bei geänderter SSID/Passwort neu berechnet (kurz ~2 × 107 B Heap) und als 106-Byte-Bitfeld
  gehalten.
* 128 × 32-Displays: Logo ohne Versionszeile, keine QR-Ansicht (zu klein zum Scannen).
* Das Passwort verlässt das Gerät weiterhin nicht über das Netz; Display und USB wie bisher.

## D40 – Projektlizenz GPL-3.0-or-later und Dokumentation für die Veröffentlichung (2026-12-04, Nutzerentscheid)

* wMBusScope steht unter der **GNU General Public License v3.0 oder später** (`LICENSE`, kanonischer Text der FSF).
  Gründe: Alle Abhängigkeiten (LGPL-2.1/LGPL-3.0, MIT, Apache-2.0, MPL-2.0, CC0) sind damit vereinbar; Code aus
  wmbusmeters (GPL-3.0) darf später übernommen werden; Weitergaben und veränderte Geräte bleiben quelloffen.
  MIT/Apache wurden verworfen, weil sie die Übernahme von wmbusmeters-Code ausschließen.
* Info-Seite: `ABOUT.license = 'GPL-3.0-or-later'`.
* README für die Öffentlichkeit neu geschrieben (Funktionen, Grenzen, Hardware, Einrichtung, Home Assistant,
  Datenschutz, Lizenzen). Bilder der Weboberfläche mit `tools/doc_screenshots.py`: ersetzt vor der Aufnahme
  Zähler- und Geräte-IDs, IP- und MAC-Adressen, WLAN-Namen, Hostnamen, Boot-ID, MQTT-Client-ID, E-Mail-Adressen,
  lange HEX-Folgen und Zählernamen (können Personennamen enthalten); auf der Geräteliste wird die Wertspalte
  fremder Geräte geleert. Jedes Bild wird vor dem Commit zusätzlich von Hand geprüft.
* Bereinigung für die Veröffentlichung: In allen versionierten Dateien sind die eigenen Zählernummern durch
  Platzhalter ersetzt (`12345678`, `12345679`, Testeinträge `12345680`/`12345681`, Byte-Schreibweise
  `78 56 34 12`), die Board-Adressen durch `192.168.1.50` bis `.52`, MAC-Adressen durch `xx:xx:xx:xx:xx:xx`;
  Typenschild-Aufdrucke und der Hinweis auf die Wohnsituation sind entfernt. Messergebnisse bleiben unverändert.
  Offen: Die Git-Historie enthält die alten Werte und in allen Commits die private Autor-Adresse.

## D41 – Öffentliches Repository und Version 1.0.0-beta.1 (2026-12-05, Nutzerentscheid)

* Das bisherige Repository wurde in `SleXx88/wMBusScope-dev` umbenannt und bleibt privat. Es enthält die
  vollständige Entwicklungshistorie bis 0.9.20 (letzter Commit `f4b8e50`), deren ältere Stände private Messdaten
  und die private Autor-Adresse enthalten.
* Das neue öffentliche Repository `SleXx88/wMBusScope` beginnt mit einem einzigen Commit des bereinigten Stands.
  Commits verwenden die GitHub-Noreply-Adresse des Nutzers. Die bisherige Geschichte ist in `CHANGELOG.md`
  zusammengefasst; DECISIONS und TEST_REPORT bleiben vollständig erhalten.
* Versionsschema Semantic Versioning, Vorabversionen mit `-beta.N`. Erste öffentliche Version `1.0.0-beta.1`
  (inhaltlich 0.9.20). Begründung: Funktionsumfang für 1.0 ist vorhanden und läuft auf drei Boards im Alltag;
  offen sind der 24-Stunden-Dauertest, Rückmeldungen mit weiteren Zählern und Boards sowie S1 und OTA (die beiden
  letzten nicht zwingend für 1.0). `1.0.0` folgt, wenn der Dauertest auf T3 und Heltec bestanden ist.
* Die Info-Seite kennzeichnet Versionen mit `-alpha`, `-beta` oder `-rc` als „Vorabversion“.
* Releases enthalten je Board `…-komplett.bin` (0x0, Erstinstallation, löscht NVS), `…-firmware.bin` (0x10000,
  Update) und `…-web.bin` (LittleFS-Partition) samt `FLASHEN.txt` und `SHA256SUMS.txt`, erzeugt mit
  `tools/make_release.py` aus den Parametern des PlatformIO-Uploads.

## D42 – Weitere Boards ohne Hardwaretest (2026-12-05, Nutzerwunsch)

Der Nutzer wünscht Profile für weitere Heltec- und LILYGO-Boards mit dem gleichen Display (SSD1306 0,96",
128 × 64), damit andere sie nutzen können, ausdrücklich ungetestet. Aufgenommen wurde nur, was zwei unabhängige
Quellen gleich beschreiben (Herstellerdatei bzw. Arduino-Variante und Meshtastic-Variante, Stand 05.12.2026):

| Env | Board | Besonderheit |
|---|---|---|
| `heltec_v1_sx1276` | Heltec WiFi LoRa 32 V1 | 4 MB, DIO1 nicht überall verdrahtet → FIFO-Abfrage wie LoRa32 V1.0, kein Vext |
| `heltec_v2_sx1276` | Heltec WiFi LoRa 32 V2/V2.1 | 8 MB, Vext GPIO21 (LOW = an), DIO1 35, Aufzeichnung im Flash |
| `heltec_v3_sx1262` | Heltec WiFi LoRa 32 V3/V3.1/V3.2 | ESP32-S3FN8 ohne PSRAM, CP2102 (Serial auf UART0), Funk/OLED wie V4 ohne FEM |
| `t3_s3_sx1262` | LILYGO T3-S3 V1.x SX1262 | 4 MB + 2 MB PSRAM, natives USB, SD auf eigenem Bus, TCXO 1,8 V, DIO2 als RF-Schalter |
| `t3_s3_sx1276` | LILYGO T3-S3 V1.x SX1276 | wie oben, DIO0 9 / DIO1 33 / DIO2 34 |
| `t3_v1_6_tcxo_sx1276` | LILYGO T3 V1.6.1 TCXO | GPIO33 schaltet den TCXO ein (DIO1 entfällt), Treiber setzt `RegTcxo.TcxoInputOn` |

* Neue Partitionstabelle `partitions/wmbusscope_8MB.csv` (2 × 2 MB App, 3,6 MB `mslog`, 256 KB Weboberfläche).
* Akkumessung bleibt bei den Heltec-Boards aus (V2/V2.1 unterschiedlich verdrahtet, V3 braucht `ADC_CTRL`).
* Die adaptive WLAN-Sendeleistung (D27) bleibt auf den Heltec V4 beschränkt, weil nur dort gemessen.
* Nicht aufgenommen: Heltec Wireless Stick (64 × 32-OLED), Wireless Stick Lite und Wireless Tracker (kein
  passendes Display), LILYGO T-Beam (Display nur optional, Funkversorgung über PMU AXP192/AXP2101, eigener
  Treiber nötig; seit 1.0.0-beta.7 mit Profil, D57), T-Beam Supreme (SH1106 1,3"), LILYGO T3 V3.0 (TCXO-Spannung und RF-Schalter des SX1262 nicht
  belegt).
* Status aller neuen Envs: `build passed`. Erst mit einem Bericht von echter Hardware wird ein Profil höher
  eingestuft.


## D43 – Batterie und Statusflags der Hersteller (2026-12-05, Nutzerwunsch)

Der Nutzer wollte wissen, ob die unterstützten Geräte eine echte Batterieanzeige in Prozent haben und ob alles
ausgelesen wird. Ergebnis der Prüfung: Prozent sendet nur Axioma (Q400/W1, 1-Byte-Datensatz `01 FD 74`). Einige
Geräte senden die Restlaufzeit in Tagen (`FD 74`), einige eine Spannung, die meisten nur Warnbits. Bisher stand in
der Oberfläche „Batterie ok“, sobald das Bit POWER_LOW im TPL-Statusbyte nicht gesetzt war. Das war bei Geräten
falsch, die ihre Batteriewarnung nur in eigenen Statusflags melden (z. B. Kamstrup, Apator, Zenner).

* Angezeigt wird nur, was das Gerät selbst sendet: Restlaufzeit, Prozent, Spannung, Warnung. Keine geschätzten
  Prozente aus Spannung oder Alter. Ohne Warnung heißt es „kein Batteriealarm“ statt „Batterie ok“.
* Die Batteriewarnung (`battery.warning`, MQTT `battery_low`) ist gesetzt, wenn das TPL-Bit POWER_LOW oder ein
  Batterieflag des Herstellers gesetzt ist. Als Batterieflag gilt ein Flag, dessen Name „BATT“ enthält.
* Die Bedeutung der Herstellerflags stammt aus den öffentlichen Treiberbeschreibungen von wmbusmeters
  (`drivers/src/*.xmq`, Commit `f502bf0f`). Übernommen werden nur Fakten (welcher Datensatz, welches Bit, welcher
  Name), kein Code, wie in D21. `tools/gen_flags.py` erzeugt daraus `lib/wmbus/src/wmbus_flags_data.inc`
  (74 Gerätetypen, 128 Regeln) und die Testvektoren `test/test_catalog/flag_vectors.h`.
* Nicht abgedeckt sind Flags, die wmbusmeters aus herstellereigenen Datenblöcken liest (z. B. Diehl IZAR,
  Apator, Hydrodigit, QUNDIS Q heat 5.5 US, Gran-System), und kombinierte Felder einzelner Treiber.
* Ei6500: Batteriespannung und LOW_BATTERY_FAULT aus dem Kopfwort `84 40 FF 2C` (wie bisher in der Werteliste).
* QUNDIS Q heat 5.5: die Monatsdifferenzen im Kurztelegramm werden wie beim Q water als Energiedifferenzen
  ausgegeben.
* Status: Test `test_flag_vectors` auf dem Heltec V4: 47 Vergleiche gleich, 0 abweichend, 17 nicht abgedeckt
  (siehe oben), übrige Vektoren verschlüsselt, kabelgebunden oder nur mit TPL-Status.

## D44 – Herstellererkennung gegen das DLMS-FLAG-Verzeichnis geprüft (2026-12-05, Nutzerwunsch)

**Anlass:** gründliche Prüfung, ob die Hersteller richtig erkannt werden (Etappe 1 von 3, danach Gerätefamilien).

**Geprüft:**
* Herstellertabelle der Firmware gegen wmbusmeters `f502bf0fca` (Stand 04.12.): 1591 Kennungen, identisch
  einschließlich der Namen, sortiert und ohne Doppel (Binärsuche).
* Gegen das offizielle DLMS-FLAG-Verzeichnis (`https://www.dlms.com/srv/FlagIdLoader.php`, 1644 Kennungen):
  jede Kennung der Firmware ist dort registriert, 53 neuere fehlten.
* Alle 71 Herstellerkennungen, die in den Gerätefamilien vorkommen, sind in der Liste. Keine Kennung
  (Hersteller, Version, Typ) führt zu zwei Familien, Platzhalter für die Version überschneiden sich nicht mit
  genauen Einträgen.

**Geändert:**
* `tools/gen_catalog.py --flag-list` übernimmt fehlende Kennungen aus dem DLMS-Verzeichnis (nur Kennung, Firma,
  Land, als ASCII) nach `tools/catalog/flag_supplement.json`; ohne den Schalter wird diese Datei benutzt.
* LUG, LGB und LGZ führt das DLMS-Verzeichnis inzwischen unter EYKON; angezeigt wird „Landis+Gyr (heute EYKON)“,
  weil die Geräte im Feld als Landis+Gyr bekannt sind.
* Katalog auf wmbusmeters `f502bf0fca`: neue Familie `xeeny`, `mkradio4a` ohne `TCH 95 37`.
* MQTT-Kurznamen: `ITW` war fälschlich „ista“ (richtig Itron), `ENG` fälschlich „Engelmann“ (ENG ist ENER-G
  Switch2, Engelmann sendet `EFE`). Weitere Kennungen derselben Marken ergänzt.
* Neuer Test `test_catalog_all_triples`: jede Kennung der Tabelle ist gültig und sortiert, jede Erkennungszeile
  führt mit genau einem Kandidaten zu ihrer eigenen Familie.

**Status:** `test_catalog` auf dem Heltec V4: 9 von 9 Tests bestanden. Über die API des Boards geprüft:
1644 Hersteller, 140 Familien, `PWG` bekannt, `XEE 02 37` wird als `xeeny` erkannt, `QDS 1A 07` weiter als Q water
5.5 (Stufe 6). Die beiden Referenztelegramme von `mkradio4a` tragen `TCH 95 37` und zählen jetzt als anderer
Gerätetyp. Bei `xeeny` wird keines der 4 Referenztelegramme verglichen (3 gelten als verschlüsselt ohne Schlüssel);
die Ursache wird in Etappe 2 geprüft.

**Offen:** Ein gesetztes oberstes Bit im M-Feld wird weiterhin als „kein gültiger Hersteller“ behandelt;
wmbusmeters ignoriert das Bit. Ohne belastbare Quelle zur Bedeutung bleibt das Verhalten unverändert.

## D45 – Wasser-, Wärme- und Heizkostenzähler gegen wmbusmeters geprüft (2026-12-05, Nutzerwunsch)

**Anlass:** Etappe 2 der Herstellerprüfung (D44): Werden die Geräte der großen Hersteller richtig gelesen?

**Befund:**
* Der Referenztest verglich auch kabelgebundene M-Bus-Telegramme (68 L L 68) und Telegramme anderer
  Gerätetypen aus denselben Treibertests mit der Familie. Bereits entschlüsselte Testtelegramme von wmbusmeters
  (Kopf sagt verschlüsselt, Inhalt ist Klartext) wurden übersprungen. Dadurch standen z. B. Kamstrup, Diehl
  Sharky und Hydrus schlechter da, als sie sind.
* ELL mit Sitzungsnummer (CI 0x8D, ENC = 1, AES-128-CTR) wurde nur erkannt, nicht entschlüsselt. Das betrifft
  Kamstrup Multical 21, flowIQ und Multical 403/603.
* Energie aus der VIF-Erweiterung FB (MWh, GJ) wurde nie Hauptwert, und bei Wärmezählern wurde ein Volumen, das
  vor der Energie stand, zum Hauptwert (Kamstrup Multical: Volumen statt GJ).
* BFW 240 Radio sendet hinter einem normalen Kurzkopf ein eigenes Format; als Datensätze gelesen kamen falsche
  Zahlen heraus.
* Offen: kompakte Telegramme (CI 0x79/0x7B/0x73) brauchen eine gemerkte Formatbeschreibung aus einem
  vollständigen Telegramm. Ohne sie fehlen bei Kamstrup 6 von 10 Wasser- und 5 von 20 Wärmevergleichen, bei
  Engelmann SensoStar 2. SensoStar überträgt die Energie teils in einem herstellereigenen Feld (FB 0D, Gcal),
  das sich nicht dezimal in kWh oder MJ ausdrücken lässt. Security Mode 7 bleibt offen. Proprietäre Formate
  ohne Decoder: Apator 08/16-2/17-2/NA-1/E-ITN, BFW 240 Radio, Techem Compact V, Vario 4.5.1, MK Radio 3a,
  Diehl IZAR, BMeters RFM-TX1, Zenner Typ 0B.

**Geändert:**
* `wmbus_crypto`: ELL AES-128-CTR nach EN 13757-4 (Zählerblock wie wmbusmeters `decrypt_ELL_AES_CTR`),
  Prüfung über die Payload-CRC, bei falschem Schlüssel werden die Originalbytes wiederhergestellt. Danach wird
  AFL/TPL normal weitergelesen (`parseAfterEll`), eine verschlüsselte TPL dahinter mit demselben Schlüssel.
* Hauptwert: Energie und Volumen auch aus Tabelle FB; bei Gerätetyp 0x04, 0x0A–0x0D hat Energie Vorrang.
* BFW mit Gerätetyp 0x08: `unsupported_format` statt Datensatzauswertung.
* Referenztest: nur eigene Gerätetypen werden verglichen, kabelgebundene Telegramme gezählt und übersprungen,
  Klartext-Testtelegramme nur akzeptiert, wenn der Klartext sich selbst belegt (gültige ELL-Payload-CRC bzw.
  `2F 2F` am Anfang). Nennt wmbusmeters bei einem Wärmezähler das Volumen als ersten Wert, wird mit dem Volumen
  verglichen. Neuer Test `test_ell_aes_ctr` mit einem echten Multical 21 Telegramm und dem öffentlichen
  Testschlüssel der wmbusmeters-Tests (Ergebnis 6,408 m³ wie wmbusmeters).
* `gen_catalog.py`: Eine Familie mit herstellereigenem Teil gilt als „Decoder implementiert“, wenn der
  allgemeine Decoder alle vergleichbaren Hauptwerte trifft (z. B. BMeters Hydrodigit 7/7).

**Status:** `test_catalog` auf dem Heltec V4: alle 10 Tests bestanden, 0 Fehlzuordnungen. Stufe 5 jetzt bei 59
statt 34 Familien. Im Funkbetrieb ist die ELL-Entschlüsselung mangels eigenem Kamstrup-Zähler nicht geprüft.

## D46 – Rauchwarnmelder, Strom, Gas und Sensoren gegen wmbusmeters geprüft (2026-12-05, Nutzerwunsch)

Etappe 3 der Geräteprüfung (D44, D45). Grundlage wie dort: die öffentlichen Testtelegramme der
wmbusmeters-Treiber (`f502bf0fca`), Vergleich des Hauptwerts auf dem Heltec V4.

**Befunde:**
* Die Firmware erkannte Geräte nur über die Kennung im Link-Layer-Kopf. Sitzt ein Zähler hinter einem
  Funkaufsatz (Gerätetyp 0x37, bei GWF und Diehl 0x0E), ist das die Kennung des Aufsatzes, und kein Modell
  wurde gefunden. wmbusmeters nimmt in diesem Fall die Kennung aus dem langen Transportkopf (`pickMeterDriver`:
  Link-Layer zuerst, sonst TPL). In den Testdaten betrifft das 15 Familien, darunter Strom (EBZ), Gas (Elster,
  GWF, Pipersberg), Wasser (Sensus iPERL, Diehl Hydrus, Zenner Minomess, GWF) und Wärme (Sharky, Apator ELF).
* Gaszähler senden den Stand mit der kombinierbaren VIFE 0x3A (unkorrigiert) oder 0x3E (Normzustand), ABB B23
  die Energie mit VIFE 0x00 („kein Fehler“). Solche Werte wurden nie Hauptwert.
* Herstellerkennungen mit gesetztem Bit 15 galten als ungültig (offener Punkt aus D44). wmbusmeters blendet
  das Bit bei Namen und Treibererkennung aus; ein reales Gerät dafür ist Sanxing S34U28 (KPL als 0xAE0C,
  wmbusmeters Issue 2042). Damit gibt es jetzt eine belastbare Quelle, und das Verhalten wird übernommen.
* Sanxing setzt nach der Mode-5-Entschlüsselung `60 9B` statt `2F 2F` an den Anfang; wmbusmeters prüft dann
  das `2F 2F` am Ende. Eng auf KPL 01 02 begrenzt übernommen.
* Kompakttelegramme (CI 0x79/0x7B) wurden im Referenztest als Fehlvergleich gezählt. Sie werden jetzt getrennt
  gezählt und auf der Kompatibilitätsseite ausgewiesen. Stufe 5 heißt damit: alle vollständigen Telegramme
  stimmen.
* Security Mode 7 betrifft hier Hager-Rauchmelder, XEE, Elster und Pipersberg (Testtelegramme mit Mode 7
  werden übersprungen). Rauchwarnmelder und Raumsensoren haben keinen kumulativen Hauptwert; dort wird nur
  geprüft, dass die Datensätze lesbar sind (Ei6500 mit eigenem Decoder ist auf Stufe 5).

**Geändert:**
* `Header`: Adresse des langen Transportkopfs (`has_tpl_addr`, `tpl_m_field`, `tpl_version`, `tpl_type`) und
  Identitäts-Tripel `ident_m/ident_version/ident_type/ident_inner`, gesetzt von `resolveIdentity()` im Katalog.
  Genutzt für Modell, Geräteklasse, Statusflags, Wärmevorrang, Geräteliste, Zählerstatistik und Home Assistant
  (Hersteller, Modell, device_class). API-Feld `identity_from_tpl`.
* `decodeManufacturer`, `manufacturerName`, `identify`: Bit 15 wird ausgeblendet; `m_field` bleibt roh.
* Hauptwert und Stichtagswerte: eine einzelne VIFE 0x00, 0x3A oder 0x3E gilt als neutral.
* Mode 5: Sanxing-Ausnahme in `decryptTpl`, der Marker wird durch Füllbytes ersetzt.
* Referenztest: Zuordnung nach der Entschlüsselung über das Identitäts-Tripel, Zähler `compact` und `inner`.
  Neuer Test `test_inner_identity_and_neutral_vife` (Elster hinter Funkaufsatz, PadPuls M2, ABB B23, KPL mit
  Bit 15).

**Status:** `test_catalog` (11 Tests) und `test_wmbus` auf dem Heltec V4 bestanden, 0 Fehlzuordnungen. Stufe 5
bei 71 statt 59 Familien (neu: ABB B23, Aerius, Cyble Gas, Unismart, Elster, GWF Gas, Omnipower, Sanxing,
PadPuls M2, Kamstrup Multical Wärme, Zenner Minomess, Apator ELF). Offen bleiben Security Mode 7,
Kompakttelegramme und die herstellereigenen Formate aus D45; Techem TSD2 (Rauchmelder) hat ebenfalls ein
eigenes Format ohne Decoder. Nichts davon ist im Funkbetrieb geprüft.

## D47 – Geräteliste in README und docs/GERAETE.md (2026-12-05, Nutzerwunsch)

**Auftrag:** Abschluss der Geräteprüfung (D44 bis D46): eine Liste der unterstützten Geräte, kurz im README und
vollständig auf einer eigenen Seite. Die meisten Einträge sind nicht mit echter Hardware geprüft, das muss
erkennbar sein.

**Entscheidung:**
* `docs/GERAETE.md` wird von `tools/gen_device_list.py` aus `docs/compat/catalog.json` erzeugt und nicht von
  Hand gepflegt. `tools/gen_catalog.py` ruft das Skript am Ende auf, damit Liste, README und Katalog nie
  auseinanderlaufen. Der README-Block steht zwischen den Markierungen `geraeteliste:start/end`.
* Gruppiert nach Geräteart (Wasser, Wärme und Kälte, Heizkostenverteiler, Rauchwarnmelder, Strom, Gas,
  Sensoren). Statt Stufennummern steht der Prüfstand in Worten: „mit echtem Gerät geprüft“ (Stufe 6),
  „mit Testtelegrammen geprüft“ (5), „Decoder vorhanden, ungeprüft“ (4), „nur erkannt“ (3).
* Hinweise je Gerät nur aus belegten Daten des Referenztests: Verschlüsselung in Testtelegrammen,
  Security Mode 7 (feste Liste aus D46), Kompakttelegramme, Funkaufsatz, Testdaten nur vom Kabel M-Bus.
* Wo wmbusmeters kein Modell nennt, steht „Modell nicht näher bekannt“ und der Hersteller aus der
  DLMS-FLAG-Liste. Keine geratenen Produktnamen. Die Spalte Familie nennt den Treibernamen in wmbusmeters,
  damit Nutzer ihr Gerät dort nachschlagen können.
* `COMPATIBILITY.md` bleibt die technische Sicht mit Kennungen und Testergebnissen; die Kompatibilitätsseite
  der Weboberfläche verlinkt die neue Liste.

**Status:** 140 Familien, davon 122 mit Werten (1 mit echtem Gerät, 71 mit Testtelegrammen, 50 ungeprüft),
18 nur erkannt. Keine Firmwareänderung.

## D48 – Eigenbau-Hardware, Phase 1: Funkchip und Pins zur Laufzeit (2026-12-06, Nutzerwunsch)

**Auftrag:** Selbst verdrahtete ESP32 mit Funkmodul sollen ohne eigenen Build laufen, später auch mit CC1101
(`docs/dev/PLAN_EIGENBAU.md`). Phase 1 schafft die Grundlage mit den beiden vorhandenen Treibern.

**Entscheidung:**
* Je ESP-Typ eine Firmware (`custom_esp32`, `custom_esp32s3`, Flag `MS_BOARD_CUSTOM`) mit beiden Treibern. Zugriff
  auf das Profil überall über `board::profile()`. Feste Boards liefern dort weiter ihre Konstante.
* Beide nutzen die Aufteilung für 4 MB und laufen so auf jeder üblichen Flashgröße. Auf größeren Boards entfällt
  dafür die Aufzeichnung im internen Flash.
* Einstellung, Kandidat und Testzustand liegen als ein Block im NVS (`ms_hw`), damit nie eine halbe Belegung gilt.
  Der Zustand „wird getestet“ wird gespeichert, bevor ein Pin geschaltet wird. Ein Absturz führt deshalb sicher zur
  vorherigen Belegung zurück. Nach drei Neustarts ohne Ergebnis gilt der Test als gescheitert.
* Übernommen wird erst nach Chipkennung, Verdrahtungstest und 60 s stabilem Lauf.
* Der Verdrahtungstest lässt den Chip seine Leitungen selbst umschalten: RESET über ein Register, das danach gelöscht
  sein muss, DIO1 des SX1276 über den FIFO-Füllstand im Standby, BUSY des SX1262 während der Kalibrierung, DIO1 des
  SX1262 über einen Empfang von 1 ms mit Timeout. Gelesen wird gegen den internen Pull-Widerstand, damit ein offener
  Pin nicht zufällig besteht. Gesendet wird nie.
* RXEN liegt fest auf HIGH, TXEN fest auf LOW.
* Antwortet der erwartete Chip nicht, sucht die Firmware an denselben Pins nach SX127x, SX126x und CC1101 und nennt
  den gefundenen. Der SX127x kommt zuerst, weil die CC1101-Abfrage dort Register beschreiben würde.
* Belegte Pins je Modul erkennt die Firmware selbst: GPIO 16/17 beim ESP32-PICO und bei vorhandenem PSRAM, GPIO 33
  bis 37 bei S3-Modulen mit Octal-PSRAM (eFuse).
* Auf dem S3 hört die serielle Schnittstelle auf nativem USB und UART0 und antwortet dort, woher die letzte Anfrage
  kam.
* Ein nicht eingerichtetes Funkmodul ist eine Warnung (`radio_not_configured`), kein Fehler.

**Nicht enthalten:** Bedienung in der Weboberfläche, Einrichtung ohne Display, Release-Dateien (Phase 3), CC1101
(Phase 2). README, Hilfe und Info bleiben bis zur Veröffentlichung unverändert, weil Nutzer die Firmware vorher nicht
bekommen. Der Plan hat dafür einen eigenen Doku-Abschluss.

**Status:** auf T3 V1.6 und Heltec V4.2 geprüft, siehe `docs/dev/TEST_REPORT.md`.

## D49 – Eigenbau-Hardware, Phase 2: CC1101-Treiber ohne eigenes Modul (2026-12-06, Nutzerentscheidung)

**Auftrag:** CC1101 unterstützen, obwohl kein Modul vorhanden ist. Ein Nutzer testet auf seiner Hardware.

**Entscheidung:**
* Eigener Treiber. Registerwerte aus TI AN067, abgeglichen mit zwei Projekten, die den CC1101 für wM-Bus nutzen
  (`docs/dev/WMBUS.md`). Kein Code übernommen.
* Die Logik liegt in `lib/cc1101` hinter einer kleinen Busschnittstelle. So lässt sie sich gegen einen simulierten Chip
  testen, der auch die Fehler aus den Errata nachbildet.
* Der CC1101 ist nur in der Eigenbau-Firmware enthalten, die elf festen Boards bleiben ohne ihn.
* Beide GDO-Leitungen führen dasselbe Signal. Eine genügt, und sie können nicht vertauscht werden. Ohne Interrupt geht
  es nicht: Der FIFO läuft nach 5 ms über, das Abfrageraster beträgt 5 ms.
* Erkannt wird der Chip an PARTNUM 0 und den Werten dreier Register nach dem Reset, nicht an der Versionsnummer. Sie
  unterscheidet sich je nach Ausführung.
* Solange der Chip nicht erkannt ist, sendet der Treiber nur SPI-Befehle, die ein SX1262 oder SX1276 nicht als
  Sendebefehl verstehen kann. Ein normaler Registerzugriff des CC1101 wäre beim SX1262 teilweise einer (0x83 = SetTx).
* Der Empfang wird nach 10 s Ruhe neu gestartet, weil andere Projekte von hängenden Empfängern berichten.

**Offen bis zum Test auf Hardware:** Empfang, Reichweite, Verhalten unter Last, Dauerlauf. Bis dahin gilt der CC1101 als
nicht auf Hardware getestet. README, Hilfe und Info bleiben wie bei D48 bis zur Veröffentlichung unverändert.

**Nachtrag (2026-12-07, Nutzerentscheidung):** Der CC1101 kommt ohne vorherigen Hardwaretest in 1.0.0-beta.5, mit dem
Vermerk „noch nicht auf echter Hardware getestet“ in der Doku. Ein eigenes Testpaket gibt es nicht mehr,
`tools/make_testbuild.py` ist entfernt. `docs/TEST_CC1101.md` beschreibt den Test mit der veröffentlichten Version.

## D50 – Eigenbau-Hardware, Phase 3 (Teil 1): Einrichtung in der Weboberfläche (2026-12-07, Nutzerwunsch)

**Auftrag:** Funkchip und Pins sollen sich ohne Kommandozeile einrichten lassen.

**Entscheidung:**
* Seite „Funkmodul“ (`web/hardware.js`) mit Chipauswahl, Vorschlag für die Belegung, Verdrahtungstabelle, Test mit
  Fortschritt und Fehlerursache. Sie zeigt nur den gespeicherten Zustand an und funktioniert deshalb auch nach dem
  Neuladen oder wenn der Test woanders gestartet wurde.
* `tools/build_web.py` hängt die Seite und ihren Hilfeabschnitt nur für die Eigenbau-Firmware an `app.js` an
  (`data_custom/`). Auf den festen 4-MB-Boards ist dafür kein Platz, und dort wird sie nicht gebraucht.
* Eigene Aufteilung `partitions/wmbusscope_custom_4MB.csv`: 256 statt 128 KB für die Weboberfläche, dafür 1,81 statt
  1,88 MB je App-Bereich. Einstellungen liegen an derselben Stelle wie bisher.
* Die Vorschläge nutzen die Standard-SPI-Pins der DevKits. Die Pins des T3 V1.6 sind als geprüfte Belegung dabei. Beim
  CC1101 am ESP32 entspricht der Vorschlag einem Aufbau, der in einem anderen Projekt läuft (Kustonium #22).
* `POST /hardware/discard` verwirft einen gescheiterten Versuch, ohne die aktive Belegung anzufassen.
* Zu GPIO 5 und 15 des klassischen ESP32 gibt es beim Funkmodul keinen Hinweis mehr. Sie bestimmen beim Start nur das
  SDIO-Timing und die Startmeldungen.

Die übrigen Teile von Phase 3 stehen in D51 bis D53.

## D51 – WLAN-Einrichtung ohne Display: Improv über USB und offenes Einrichtungs-WLAN (2026-12-07, Nutzerwunsch)

**Auftrag:** Wer kein Display hat, soll trotzdem ohne Kommandozeile ins eigene WLAN kommen.

**Entscheidung:**
* **Improv Serial** in allen Firmwares, auch auf den festen Boards. Es ist der empfohlene Weg, weil das Passwort nur
  über das USB-Kabel geht. Wer am USB-Kabel sitzt, braucht keine zusätzliche Bestätigung: Eine erfolgreiche Verbindung
  wird sofort übernommen, sonst bleibt die alte Einstellung.
* **Offenes WLAN nur in der Eigenbau-Firmware** und nur, solange nie eine Netzwerkeinstellung bestätigt wurde. Das ist
  eine bewusste Ausnahme von der Vorgabe „AP mit individuellem starkem Passwort“ in `CLAUDE.md`. Ein festes oder aus
  der MAC berechnetes Passwort wäre kein Schutz, weil es jeder kennt oder berechnen kann.
* Grenzen: höchstens ein verbundenes Gerät, 15 Minuten, nur Einrichtungsseite und vier API-Befehle (`network`,
  `network_set`, `network_scan`, `job`). Abschluss nur mit Heim-WLAN oder eigenem AP-Passwort. Die Sperre gilt für
  Clients dieses WLANs auch nach dem Abschluss, bis es sich schließt.
* Das Passwort des späteren Geräte-WLANs erzeugt der Browser. So sendet das Gerät nie eines.
* Nach der ersten Einrichtung gibt es keine „vorherige“ Einstellung, auf die ein Rollback ins offene WLAN führen könnte.
* **BOOT-Taste** 10 bis 30 Sekunden: nur Netzwerkreset. Die Obergrenze verhindert einen Reset durch eine klemmende
  Taste oder eine dauerhaft auf LOW gezogene Leitung.

**Restrisiko:** Im offenen WLAN ist das eingegebene WLAN-Passwort in diesem Moment mitlesbar. Einrichtungsseite, Hilfe
und README sagen das und nennen USB als Alternative.

## D52 – Installationsseite mit ESP Web Tools (2026-12-07, Nutzerwunsch)

**Auftrag:** Flashen nach Anleitung, ohne Python und ohne die Flashgröße zu kennen.

**Entscheidung:**
* Statische Seite auf GitHub Pages mit ESP Web Tools 10.5.2 (Apache-2.0). Version und SHA-512 sind festgelegt, die
  Dateien liegen auf der eigenen Seite. Es wird nichts von einem CDN geladen. Das Fenster von ESP Web Tools gibt es nur
  auf Englisch, die Seite erklärt seine Einträge auf Deutsch.
* Ein Eintrag für selbst gebaute Geräte, ESP32 oder ESP32-S3 erkennt die Seite selbst. Feste Boards stehen einzeln in der
  Liste, weil sich das Board nicht erkennen lässt.
* Bootloader, Partitionstabelle, Startauswahl, Firmware und Weboberfläche werden einzeln geschrieben. NVS bleibt
  unberührt, deshalb behält ein Update die Einstellungen. Vor einer Neuinstallation fragt das Fenster, ob gelöscht
  werden soll.
* Der Name im Manifest muss genau dem Firmwarenamen aus Improv entsprechen („wMBusScope“), sonst hält ESP Web Tools ein
  Update für eine Neuinstallation.
* `tools/make_installer.py` baut die Seite nur aus den Dateien eines Releases und prüft deren Prüfsummen. Damit kann ein
  GitHub-Workflow sie beim Veröffentlichen eines Releases selbst erzeugen, ohne dass Binärdateien im Repository liegen.

## D53 – SD-Karte für selbst gebaute Geräte (2026-12-07)

**Entscheidung:**
* Vier frei wählbare Pins auf einem eigenen SPI-Bus, alle oder keiner. Ein gemeinsamer Bus mit dem Funkmodul ist
  nicht vorgesehen, weil lange SD-Zugriffe den Empfang stören könnten (Vorrang des Funks).
* Gespeichert in `ms_hw` getrennt von der Funkbelegung, wirksam nach einem Neustart. Einen Testlauf mit Rückfall wie beim
  Funkmodul gibt es nicht: Antwortet keine Karte, läuft alles andere weiter, und die Seite nennt den Zustand.
* Funkmodul, SD-Karte, Display, Taste und LED können nie denselben Pin bekommen. Jede Seite prüft gegen die anderen.

## D54 – SX1276: AFC-Wert vor jedem Warten löschen (2026-12-09, Issue 4)

**Anlass:** Der SX1276 behält den Korrekturwert der AFC, bis die nächste AFC läuft. Löst Rauschen sie aus, wartet der
Empfänger verstimmt auf das nächste Telegramm. Auf dem T3 lag der Wert beim Warten in 65 % der Stichproben über 30 kHz.

**Entscheidung:** `AfcAutoClearOn` und `AfcClear` vor jedem neuen Warten auf eine Präambel. Vorher abgemacht war, dass die
Änderung nur kommt, wenn der Empfang mindestens gleich gut bleibt. Die Nachtmessung vom 09.12. (5 Stunden, TEST_REPORT)
zeigt −1,1 Prozentpunkte (95 %: −5,4 bis +3,1), also keinen nachweisbaren Unterschied. Die Verstimmung tritt nicht mehr auf.
Ob das bei Issue 4 hilft, ist offen.

## D55 – CC1101: Frequenzabweichung des Moduls selbst ausgleichen (2026-12-09, Nachtrag zu D49)

**Anlass:** Das erste getestete CC1101-Modul liegt rund 76 kHz neben der Sollfrequenz. Der Chip gleicht im Profil `C1T1`
nur bis etwa 58 kHz aus (ein Viertel der Filterbreite). Billige Module mit ungenauem Quarz sind verbreitet, eine Einstellung
von Hand wäre für Nutzer schwer zu finden.

**Entscheidung:**
* Nach jedem Telegramm mit gültiger CRC merkt sich der Treiber die gesamte Abweichung (`FSCTRL0` + `FREQEST`). Aus den
  letzten 9 Werten (mindestens 3) nimmt er den Median und schreibt ihn beim nächsten Start des Empfangs in `FSCTRL0`. Der
  Median, weil auch die Sender etwas abweichen. Geändert wird erst ab 6 Stufen (rund 10 kHz), höchstens ±100 Stufen
  (rund 160 kHz).
* Nur im RAM. Nach einem Neustart lernt der Treiber neu, im schmalen Profil kommen dafür auch ohne Ausgleich genug gültige
  Telegramme an (Nachtmessung: 40 in 76 min an einem schwachen Aufbau).
* Kein eigenes breites Startprofil: Mit Ausgleich ist `C1T1` besser als `C1T1_WIDE` (+8,6 Punkte).
* `/statistics` zeigt die Abweichung jetzt auch beim CC1101 (`freq_offset`).

**Ergebnis der Messung:** Ausgleich von Hand mit 76 kHz im Profil `C1T1`: +10,3 Prozentpunkte (95 %: +4,3 bis +16,8).

## D56 – WLAN: stärksten Zugangspunkt wählen, kein Roaming (2026-12-09, Issue 5)

**Entscheidung:** Bei jedem Verbindungsversuch alle Kanäle absuchen und den stärksten Zugangspunkt mit dem eingestellten
Namen nehmen (`WIFI_ALL_CHANNEL_SCAN`, `WIFI_CONNECT_AP_BY_SIGNAL`). Der Aufbau dauert dadurch rund 4 s länger, das stört den
Funkempfang nicht, weil das WLAN getrennt davon läuft.

**Bewusst nicht:** Wechsel während einer bestehenden Verbindung (802.11k/v oder eigener Suchlauf). Ein Suchlauf
unterbricht die Verbindung kurz, und ein stationäres Gerät braucht das selten. Wer nach dem Umstellen von Router oder
Repeatern eine neue Wahl will, startet das Gerät neu.

## D57 – LILYGO T-Beam und Akkuwerte des Geräts (2026-12-09, Issue 6, Nutzerwunsch)

**Anlass:** Ein Nutzer hat wMBusScope (beta.4, eigener Build) auf einem T-Beam T22 V1.1 mit SX1276 zum Laufen gebracht
und die Pins genannt (Issue 6). Der Nutzer des Projekts wollte daraufhin ein eigenes Profil und die Akkudaten des
Ladechips in Weboberfläche und Display, ebenso für andere Boards mit Akkumessung. Damit ist der T-Beam aus der Liste
„nicht aufgenommen“ in D42 heraus.

**Entscheidung:**

* Zwei Profile `tbeam_sx1276` und `tbeam_sx1262` für T-Beam V1.0, V1.1 und V1.2. Den Ladechip (AXP192 bei V1.0/V1.1,
  AXP2101 bei V1.2) erkennt die Firmware beim Start an der Kennung, statt je Revision ein Profil anzulegen.
* Eigener kleiner Treiber in `board/power.cpp` statt XPowersLib als Bibliothek: Gebraucht werden ein Dutzend Register,
  die Bibliothek wäre deutlich größer und brächte Interrupt- und Schlafmodus-Code mit, den die Firmware nicht nutzt.
  Registeradressen und Faktoren stammen aus den Datenblättern, abgeglichen mit XPowersLib (MIT).
* Beim Start: Versorgung des Funkchips auf 3,3 V und an, GPS aus (wird nicht genutzt, spart im Akkubetrieb Strom),
  beim AXP192 den OLED-Anschluss an. Die Versorgung des ESP32 bleibt unberührt, ebenso Ladestrom und
  Ladeschlussspannung: die bestimmt der Hersteller passend zum Board, und Änderungen daran könnten einen Akku schädigen.
* Den I²C-Bus nutzt die Display-Task schon. Die Akkuwerte liest deshalb dieselbe Task alle 3 s (`power::poll`), kein
  zweiter Besitzer und keine Sperre zwischen Tasks. Hängt das Display an anderen Pins, liest der Treiber über den zweiten
  I²C-Controller. Funk- und Verarbeitungs-Task rufen das Modul nie auf.
* Andere Boards: Akkuspannung über den ADC dort, wo zwei Quellen die Beschaltung gleich angeben (T3 V1.x und T3-S3
  1:2, Heltec V4 ×4,9 × 1,045 mit ADC_CTRL GPIO37 HIGH). Heltec V2/V2.1 und V3 bleiben ohne, weil Pin bzw. Pegel je
  Revision abweichen.
* Angezeigt wird nur, was gemessen ist: Spannung immer, Prozent nur vom Ladestand-Schätzer des AXP2101. Aus der
  ADC-Spannung keine Prozente (CLAUDE.md Abschnitt 10), und beim ADC auch kein „Akku vorhanden“, weil er das nicht
  unterscheiden kann.
* Ausgabe: `/api/v1/power` (ausführlich), `power` in `/status` und im WebSocket-Ereignis `status` (kurz), Dashboard,
  System, neue Displayseite „Akku“ (bestehende Einstellungen bekommen sie eingeschaltet, sie erscheint nur bei
  Boards mit Messung), MQTT-Diagnosewerte „Akkuspannung“, „Akku“ (nur AXP2101) und „Akku lädt“ (nur mit Ladechip).
* Board-LED des T-Beam (GPIO4) leuchtet bei LOW; dafür hat das Profil jetzt `led_active_low`.

**Bewusst nicht:** GPS (Uhrzeit ohne WLAN wäre denkbar, Positionsdaten zusammen mit Zählerdaten will das Projekt
nicht), Ladeeinstellungen per Weboberfläche, Abschalten über die PWR-Taste des Ladechips, Laufzeitschätzung.

**Status:** `build passed`. Die Pinbelegung des SX1276-Profils deckt sich mit dem Bericht aus Issue 6, das Profil selbst
lief noch nicht auf einem T-Beam.

## D58 – Firmware-Update über die Weboberfläche, Weboberfläche in der Firmware (2026-12-09, Nutzerwunsch)

**Anlass:** Updates gingen nur über USB („Was es nicht kann“ in der README). Für ein Gerät im Keller oder im
Zählerschrank ist das umständlich. Der Nutzer hat das Update über das Netzwerk als nächsten Schritt gewählt.

**Entscheidung:**

* Die Weboberfläche ist jetzt Teil der Firmware. `tools/pio_web_embed.py` baut sie bei jedem Build aus `web/` und
  `docs/openapi.yaml` (über `tools/build_web.py`) und legt sie als gzip-Arrays in die Firmware (Boards etwa 97 KB,
  Eigenbau mit Einrichtungsseiten etwa 108 KB). Damit gibt es nur noch eine Datei für ein Update, Firmware und
  Oberfläche passen immer zusammen, und der Rückfall auf die vorherige Version nimmt beides mit zurück. Die
  LittleFS-Partition bleibt in der Tabelle, damit sich die Speicheraufteilung nicht ändert, wird aber nicht mehr
  benutzt. `…-web.bin` und `uploadfs` entfallen. `index.html` hat ein ETag (Hash aller Dateien), die versionierten
  Dateien unter `/a/` bleiben ein Jahr im Browser-Cache.
* `POST /api/v1/system/update` nimmt die Datei `…-firmware.bin` als Rohdaten (CLI) oder als Formular-Upload an und
  schreibt sie mit der Arduino-Update-Bibliothek in den freien App-Bereich. Vor dem ersten Schreibzugriff prüft die
  Firmware den Kopf (ESP-Abbild, Chiptyp, Anwendungsbeschreibung), während des Empfangs sucht sie die Abbildkennung
  `WMBSIMG1` mit Board (= PlatformIO-Umgebung), Version, Chip und Speicheraufteilung. Erst wenn Kennung und Board
  passen und ESP-IDF Länge, Prüfsumme und SHA-256 bestätigt hat, wird der Startbereich umgestellt. Dieselben
  Prüfungen laufen schon im Browser, bevor etwas gesendet wird.
* Während des Uploads ruht der Funkempfang (Zustand MAINTENANCE, Lücke `firmware_update` in der Statistik). Flash
  löschen und schreiben blockiert den Cache, ein Empfang daneben wäre ohnehin lückenhaft. Bricht die Übertragung ab
  oder passt die Datei nicht, läuft der Empfang sofort weiter. Die Displayseite zeigt den Fortschritt.
* Rückfall: Der Bootloader des Arduino-Kerns kann zurückrollen (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`). Die neue
  Firmware bleibt „in Prüfung“, bis sie 60 s mit funktionierendem Funkchip gelaufen ist. Stürzt sie vorher ab oder
  wird neu gestartet, startet der Bootloader die vorherige. Findet sie den Funkchip nicht, den die vorherige gefunden
  hat, geht sie selbst zurück. Das Ergebnis steht in NVS (`ms_ota`) und auf der Systemseite.
* Zugriff wie beim Neustart: Mit Token-Prüfung (D11) braucht das Update das Token, in dieser Firmware ist sie nach D24
  abgeschaltet. Über das offene Einrichtungs-WLAN des Eigenbaus geht kein Update.
* USB-Update nach einem Netzwerk-Update: Das Gerät kann dann aus `app1` laufen. `pio run -t upload` und die
  Installationsseite schreiben `otadata` mit, von Hand muss vor `write_flash 0x10000` der Bereich `0xe000` gelöscht
  werden (steht in `FLASHEN.txt`).

**Bewusst nicht:** Signaturprüfung (bräuchte Secure Boot oder eigene Schlüsselverwaltung; ohne sie wäre eine
„Signatur“ nur eine Prüfsumme), Update von einer URL oder automatische Suche nach neuen Versionen (die Firmware soll
ohne Internet auskommen), Update älterer Versionen als 1.0.0-beta.7 über das Netzwerk (ihnen fehlt die Kennung).

**Grenze:** Wer im LAN das Gerät neu starten darf, darf auch eine Firmware einspielen. Bei abgeschalteter
Token-Prüfung ist das jeder im lokalen Netz. Für den Betrieb heißt das wie bisher: nur in einem vertrauenswürdigen
Netz, kein Portforwarding.

## D59 – Online-Update von der Installationsseite (2026-12-09, Nutzerwunsch)

**Entscheidung:** Das Gerät sucht selbst nach neuen Versionen und installiert sie auf Wunsch.

- **Quelle:** `update.json` auf der Installationsseite (GitHub Pages), geschrieben von `tools/make_installer.py` beim
  Release: Version, Vorabversion ja/nein, Link zu den Release-Notizen und je PlatformIO-Environment (= Kennung im
  Abbild) Dateiname, Größe und SHA-256 der `…-firmware.bin`, die auf derselben Seite liegt. Kein Zugriff auf die
  GitHub-API (Ratenlimit, Weiterleitungen auf andere Hosts), kein zusätzlicher Dienst. Adresse fest in der Firmware
  (`MS_UPDATE_URL`, für Tests per Build-Flag änderbar), nicht über die API einstellbar.
- **Wann:** erste Suche 2–10 Minuten nach dem Verbinden mit dem WLAN, danach alle 12 Stunden plus bis zu 30 Minuten
  Zufall je Gerät; nach einem Fehler nach einer Stunde. Abschaltbar, eine Suche von Hand geht immer.
- **Installieren:** nur auf Klick (Weboberfläche, CLI, Home-Assistant-Update-Entität über `<base>/update/install`).
  Automatisch nur, wenn eingeschaltet: zur gewählten Stunde, nur mit synchronisierter Uhr, je Version höchstens
  einmal am Tag, nie eine Version, die auf diesem Gerät zurückgenommen wurde. Ein Update unterbricht den Empfang und
  soll bei einem Messgerät nicht unbemerkt passieren, deshalb ist das aus.
- **Beta-Versionen:** Schalter „Auch Beta-Versionen“. Standard: eingeschaltet, wenn die laufende Firmware selbst eine
  Beta ist, sonst aus. Vergleich nach Semantic Versioning (eine Version ist neuer als ihre Vorabversionen).
- **Prüfungen:** HTTPS mit Zertifikatsprüfung gegen das eingebaute CA-Paket (dasselbe wie für E-Mail, die
  TLS-Verbindung liegt jetzt gemeinsam in `src/core/tls_conn.h`); Größe und SHA-256 müssen zu `update.json` passen,
  die Version im Abbild zur Version in `update.json` (sonst würde das Gerät nach jedem Neustart erneut
  installieren). Danach derselbe Weg wie beim Datei-Update (D58): Board, Chip, Abbild, Rückfall bei Fehlstart.
- **Ablauf im Gerät:** im Arduino-Loop-Task (Kern 1, vorhandener 8-KB-Stack) wie der E-Mail-Versand, also nie
  gleichzeitig mit ihm. Eine erste Fassung lief in einem eigenen Task auf Kern 0 und löste im schnellen LAN einmal
  einen Watchdog-Neustart aus: Die Daten kamen lückenlos, die Leerlauf-Task auf Kern 0 lief über 5 s nicht (Test
  2026-12-09). Zusätzlich gibt der Download nach jedem Block kurz ab. Der Webserver lehnt aufwendige Anfragen ab,
  solange die TLS-Sitzung offen ist und weniger als 32 KB frei sind.
- **Arbeitsspeicher:** mbedTLS ist in diesem Arduino-Build mit je 16 KB Empfangs- und Sendepuffer übersetzt und nutzt
  nur internen RAM; mit Handshake braucht eine Sitzung rund 45 KB. Unter 64 KB freiem internem RAM (oder unter 20 KB am
  Stück) versucht das Gerät es nicht: Auf dem Eigenbau mit klassischem ESP32 ohne PSRAM (49 KB frei) blieben beim
  Handshake 304 Bytes übrig. Dann meldet die API `device_fetch: false`, und die Weboberfläche sucht und lädt über den
  Browser (GitHub Pages erlaubt den Abruf mit `Access-Control-Allow-Origin: *`) und schickt die Datei wie beim
  Datei-Update. Derselbe Weg hilft, wenn das Gerät selbst keinen Internetzugang hat. Eine eigene SHA-256-Prüfung im
  Browser gibt es nicht (`crypto.subtle` fehlt auf einer http-Seite); es bleiben HTTPS zum Browser, die Prüfungen im
  Browser (Größe, Board, Version) und im Gerät (Abbild mit eigener SHA-256).
- **Speicher:** etwa 16 KB mehr Firmware, da TLS und CA-Paket schon für E-Mail vorhanden waren.

**Bewusst nicht:** Signaturprüfung (bleibt offen, siehe D58), Downgrade auf ältere Versionen, Auswahl einer
bestimmten Version, eigene Update-Server über die Weboberfläche.

**Datenschutz:** Bei jeder Suche erfährt GitHub die öffentliche IP-Adresse und die Firmwareversion (User-Agent). Die
Firmware funktioniert ohne Internet unverändert; die Suche ist abschaltbar. Damit bleibt es bei „kein Cloud-Zwang“
aus der Spezifikation.

## D60 – Mesh-WLAN: Zugangspunkte anzeigen, Wechsel zum stärkeren nur auf Wunsch (2026-12-09, Nutzerwunsch, Issue 5)

**Anlass:** In einem Mesh-WLAN erscheint dasselbe Netz in der WLAN-Suche mehrfach, einmal je Zugangspunkt. Seit
beta.6 verbindet sich das Gerät mit dem stärksten, wechselt aber während einer Verbindung nie.

**Anzeige:** Die WLAN-Suche fasst Einträge gleichen Namens zu einer Zeile zusammen („3 Zugangspunkte ▸“). Aufgeklappt
stehen BSSID, Kanal und Signal je Zugangspunkt, der verbundene ist markiert. Unter Netzwerk steht die BSSID des
verbundenen Zugangspunkts. API: `bssid` und `connected` je Scan-Eintrag, `sta.bssid` im Netzwerkstatus.

**Automatischer Wechsel (Roaming), Standard aus:** Manche Mesh-Systeme lenken ihre Geräte selbst (Band Steering, Client
Steering) und trennen Geräte, die eigenmächtig springen. Ein zweiter Mechanismus im Gerät kann dann gegen den des
Routers arbeiten und zu häufigem Hin und Her führen. Deshalb muss der Wechsel bewusst eingeschaltet werden; die
Weboberfläche nennt diesen Grund.

- **Vorbilder:** Tasmota (`SetOption57`, Wechsel ab 10 dB Unterschied, Prüfung alle 44 Minuten) und ESPHome
  (`post_connect_roaming` ab 2026.1, ebenfalls 10 dB). Die Werte hier liegen bewusst in derselben Größenordnung.
- **Wann geprüft wird:** wenn das über 5 s gemittelte Signal 5 Minuten lang unter −75 dBm liegt, höchstens alle
  30 Minuten, oder auf Knopfdruck („Jetzt nach besserem Zugangspunkt suchen“, `POST /network/roaming/check`).
- **Wann gewechselt wird:** Ein anderer Zugangspunkt desselben Netzes ist mindestens 10 dB stärker. Höchstens vier
  Wechsel in 24 Stunden. Klappt die Verbindung zum neuen Zugangspunkt nicht, verbindet sich das Gerät wie gewohnt
  neu und meidet diesen Zugangspunkt eine Stunde lang.
- **Nicht während:** offener Netzwerkänderung (Bestätigungsfenster), aktivem Zugangspunkt des Geräts, laufender
  WLAN-Suche durch den Nutzer und Einrichtung. Die Suche läuft nur über das eigene Netz (gefiltert nach SSID) mit
  120 ms je Kanal, der Funkempfang läuft weiter.
- **Speicherung:** eigener NVS-Schlüssel `roam` in `ms_net`, damit sich das Format der Netzwerkkonfiguration nicht
  ändert. Ein Netzwerkreset schaltet es wieder aus.
- **Nicht möglich:** 802.11k/v (Nachbarberichte, BSS-Transition) sind im verwendeten Arduino-Build nicht übersetzt.

**API:** `PUT /network/roaming` mit `{"enabled": true|false}` (wie andere WLAN-Änderungen tokenpflichtig, sofern der
Zugriffsmodus ein Token verlangt), `POST /network/roaming/check` (202), Zustand unter `roaming` in `GET /network`.
CLI: `tools/wmbusscope.py network roaming --roam on|off|check`.

## D61 – Diehl IZAR (PRIOS) nur für eigene, eingetragene Zähler (2026-12-09, Nutzerwunsch, Issue 7)

**Anlass:** Ein Nutzer aus Wien möchte seinen Diehl/Sappel IZAR lesen. IZAR-Funkmodule senden im herstellereigenen
Format PRIOS. Die Nutzdaten sind mit einem Verfahren verschleiert, dessen Standardschlüssel öffentlich bekannt sind
(wmbusmeters liest sie seit Jahren). D53 hatte IZAR deshalb bewusst ausgelassen.

**Rechtliche Prüfung (keine Rechtsberatung, Stand 2026-12-09):**

- *Datenschutz:* Nach Auffassung der Datenschutzkonferenz (DSK) sind Verbrauchswerte von Wasser- und Wärmezählern
  personenbezogen, weil sie über Zählernummer und Einbauort einer Wohnung zuzuordnen sind. Dass der Empfänger den
  Namen nicht kennt, ändert daran wenig: Im Mehrfamilienhaus oder in der Nachbarschaft lassen sich Zähler oft über
  Signalstärke, Sendezeit oder Verbrauchsmuster einer Wohnung zuordnen. Für den eigenen Zähler gilt die
  Haushaltsausnahme (Art. 2 Abs. 2 lit. c DSGVO), für fremde nicht ohne Weiteres.
- *Funkempfang:* § 5 TDDDG verbietet, mit einer Funkanlage Nachrichten abzuhören, die nicht für sie bestimmt sind; in
  Österreich gilt Entsprechendes nach § 161 TKG 2021. Fremde Zählertelegramme sind nicht für das Gerät bestimmt.
- *Zugangssicherung:* Die PRIOS-Verschleierung ist schwach, soll aber erkennbar verhindern, dass Unbefugte die Werte
  lesen. Sie für fremde Zähler aufzuheben, kommt in die Nähe von § 202a StGB (Ausspähen von Daten), auch wenn der
  Schlüssel öffentlich ist. Für die eigenen Daten des Nutzers besteht dieses Problem nicht.

**Entscheidung:** Der IZAR-Decoder arbeitet nur für Zähler, die der Nutzer selbst eingetragen hat. Dann ist kein
Hinweis nötig, und es gibt keine wiederkehrenden Warnungen.

- Fremde IZAR-Geräte erscheinen in der Geräteliste mit Hersteller, Modell und Signal wie jedes andere Gerät, unter
  Verschlüsselung als „herstellereigen verschlüsselt“ und bei den Werten „nur für eigene Zähler“
  (`encryption: scrambled`, `value_status: own_meter_only`). Ihre Nutzdaten werden nie entschlüsselt, auch nicht im
  Arbeitsspeicher.
- Für eigene Zähler hebt die Firmware die Verschleierung im Empfangsverarbeiter auf (nach einer etwaigen
  AES-Entschlüsselung) und prüft das Prüfbyte. Danach `encryption: descrambled`. Der Ringpuffer speichert wie immer
  das Originaltelegramm; beim Lesen aus dem Ringpuffer wird erneut entschlüsselt.
- **Werte:** Zählerstand (m³), Stichtagswert und Stichtag, Batterie-Restlaufzeit (Jahre), Sendeintervall und Alarme
  (Leck, Rückfluss, Blockade, Unter- und Überlauf, Manipulation u. a.).
- **Adresse:** Bei Diehl (DME, EWT, HYD, SPL) steht die Zählernummer in PRIOS-Telegrammen (CI A0–A7 und B1–B3) an
  anderer Stelle des Kopfs. wMBusScope zeigt sie wie wmbusmeters, damit die Nummer zum Typenschild passt. Telegramme
  anderer CI-Felder desselben Zählers behalten ihre bisherige Adresse, eingetragene Zähler bleiben gültig.
- **Quellen:** Feldbedeutungen und Ablauf der Verschleierung als Fakten aus wmbusmeters (`driver_izar.cc`,
  `manufacturer_specificities.cc`), kein Code übernommen (wie D21/D53). Geprüft mit den sechs öffentlichen
  Testtelegrammen von wmbusmeters: 6 von 6 Hauptwerten stimmen, dazu Einzelwerte in `test_diehl_izar`.
- **Nicht umgesetzt:** PRIOS-Telegramme mit CI B1–B3 (PRIOS_SCR) werden erkannt, aber nicht gelesen, dafür
  gibt es keine Testtelegramme. Nicht auf echter Hardware geprüft.

## D62 – Kosten je Zähler und neue Menüstruktur (2026-12-10, Nutzerwunsch)

**Wunsch:** Kosten der eigenen Zähler ermitteln, mit Werten, die der Nutzer selbst einträgt, und mit Statistik. Dazu
eine übersichtlichere Systemseite und ein Menü, das auf Handy, Tablet und Computer gleich gut funktioniert.

**Kosten – was der Nutzer einträgt (je eigenem Zähler):**

- Preis je abgerechneter Einheit und ein zweiter Preis je Einheit (bei Wasser das Abwasser, sonst frei, z. B. Abgaben),
  Grundgebühr je Monat. Bis zu vier Preiszeiträume mit „gültig ab“, damit eine Preisänderung ältere Tage nicht
  verfälscht.
- Umrechnung von der Zählereinheit in die abgerechnete Einheit (Gas: m³ in kWh über Brennwert × Zustandszahl) und
  deren Name.
- Monatlicher Abschlag, Beginn des Abrechnungsjahres (Tag und Monat, nicht der 29. Februar), Zählerstand zu Beginn des
  Abrechnungsjahres (optional, per Knopf aus dem Stichtagswert des Zählers übernehmbar) und der Name des Versorgers.
- Währung für alle Zähler (ISO-Code, Standard EUR).

**Statistik:** Kosten heute, im laufenden Monat, im Vormonat, Durchschnitt je Tag über die letzten 30 vollen Tage,
Vergleich je Tag mit Vormonat und Vorjahresmonat, Diagramm über 30 Tage oder 12 Monate. Für das Abrechnungsjahr
Verbrauch und Kosten bisher, Prognose für das ganze Jahr (bisher plus Durchschnitt je Tag für den Rest), Abschläge
bisher und die voraussichtliche Erstattung oder Nachzahlung. Bei mehreren Zählern zusätzlich Summen. Alle Beträge
enthalten die Grundgebühr anteilig (Monatsbetrag × 12 / 365 je Tag), damit sich Tage, Monate und Jahr addieren lassen.

**Umsetzung:**

- Die Firmware speichert nur die Tarife (NVS-Namensraum `ms_cost`, je Zähler ein geprüfter JSON-Text bis 700 Byte,
  dazu die Währung). Geschrieben wird nur beim Speichern; wird ein Zähler entfernt, verschwindet sein Tarif. API:
  `GET /costs`, `PUT /costs` (Währung), `PUT /costs/{id}` (Tarif, `{clear: true}` löscht), seriell `costs` und
  `costs_set`. Tarife gibt es nur für eingetragene Zähler (D10).
- Ursprünglich rechnete der Browser. Seit D64 rechnet das Gerät die Kennzahlen selbst, der Browser nur noch die
  Diagramme.
- Ohne Aufzeichnung (kein Verlauf) rechnet die Seite nur mit Zählerstand jetzt minus Stand zu Beginn des
  Abrechnungsjahres.
- **Grenzen:** Schätzung aus den Funkdaten, keine Abrechnung. Tage ohne Empfang werden nicht geschätzt, ihr Verbrauch
  fällt auf den nächsten Tag mit Empfang (wie im Verlauf). Monate rechnen mit dem Preis zur Monatsmitte.
  Heizkostenverteiler zählen Einheiten; der Preis je Einheit kommt aus der letzten Abrechnung und bleibt ungenau.
  Kosten gehen seit D64 auch an MQTT und in die E-Mail-Berichte.

**Menü und Seiten:**

- Gruppen: Dashboard, „Zähler und Verbrauch“ (Eigene Zähler, Verbrauch, Kosten, Geräte in Reichweite), Empfang
  (Live-Telegramme, Empfangsanalyse, Funk), Einstellungen, System (System, Firmware-Update, Kompatibilität, Hilfe,
  Info). Menüeintrag und Seitentitel heißen jetzt gleich.
- Bis 900 px Breite (Handy und hochkant gehaltenes Tablet) ist das Menü eine ausklappbare Leiste, unten stehen
  Übersicht, Zähler, Verbrauch, Kosten und „Mehr“. „Mehr“ leuchtet, wenn die offene Seite nur im Menü steht. Vorher
  lag die Grenze bei 760 px, auf dem Tablet blieb neben dem festen Menü zu wenig Platz.
- Tabellen (Eigene Zähler, Geräte, Telegramme) werden auf dem Handy zu Karten, eine je Zeile, mit dem Spaltentitel
  über jedem Wert, statt seitlich aus dem Bild zu laufen.
- Systemseite mit drei Unterseiten: Übersicht (Gerät, Hardware, Arbeitsspeicher, Stromversorgung, Aktionen, Zugriff),
  Diagnose (Speicherdetails, Stack je Task, Speicherplan, Funktionen aufklappbar) und Protokoll. Das Firmware-Update
  ist eine eigene Seite. Auf dem Handy ist die Übersicht damit etwa 1 300 statt 5 400 Pixel hoch.
- „Eigene Zähler“ zeigt zuerst die Liste, „Zähler hinzufügen“ ist aufklappbar (offen, solange kein Zähler eingetragen
  ist).

## D63 – Version 1.0.0 ohne Beta-Zusatz (2026-12-10, Nutzerentscheidung)

**Entscheidung:** Die nächste Release heißt 1.0.0 und ist keine Vorabversion mehr. Sie fasst die nicht einzeln
veröffentlichte 1.0.0-beta.7 (D57 bis D61) und die Kosten und neue Oberfläche (D62) zusammen.

**Begründung:** Heltec V4 (Primärgerät mit MQTT) und LILYGO T3 V1.6 laufen seit Anfang Dezember im Alltag, dazu
Messungen über mehrere Stunden in der Nacht. Funkempfang der eigenen Zähler, Weboberfläche, MQTT, Aufzeichnung und
Update über das Netz sind auf Hardware geprüft. Die Beta-Kennzeichnung sagte
bisher über alle Boards dasselbe, obwohl der Prüfstand je Board verschieden ist. Er steht weiter je Board in der
Gerätetabelle (README, `docs/GERAETE.md`, Installationsseite).

**Folgen:**

- `MS_FW_VERSION` 1.0.0, Release ohne „Pre-release“, `update.json` mit `"prerelease": false`. Geräte mit beta.7
  erkennen 1.0.0 als neuer (eine Version ohne Zusatz ist neuer als ihre Vorabversionen).
- Auf 1.0.0 ist „Auch Beta-Versionen“ standardmäßig aus; wer die Einstellung auf einer Beta gespeichert hat, behält
  sie.
- Geräte mit beta.1 bis beta.6 aktualisieren einmal per USB (Installationsseite), weil Update über das Netz erst ab
  der Firmware mit Kennung geht.
- Was nicht auf Hardware geprüft ist, bleibt so gekennzeichnet: T-Beam, T3-S3, Heltec V1 bis V3, TTGO-Varianten,
  T1 mit dem CC1101, Diehl IZAR mit echtem Zähler, Wechsel des Zugangspunkts in einem echten Mesh. Ein 24-h-Test unter
  Last nach Abschnitt 14 der Spezifikation steht weiter aus.

## D64 – Kosten im Gerät, per MQTT und in den E-Mail-Berichten (2026-12-10, Nutzerwunsch)

**Anlass:** Der Nutzer möchte, dass alles zu den Kosten auch über MQTT und per E-Mail läuft, und zwar vor der
Veröffentlichung von 1.0.0.

**Entscheidung:** Die Firmware rechnet die Kosten selbst (`costs::summarize`). Weboberfläche (`GET /costs`, Feld
`summary`), MQTT und E-Mail nutzen dieselbe Rechnung und zeigen dieselben Zahlen. Der Browser rechnet nur noch die
Diagramme (30 Tage, 12 Monate) und die Vergleiche mit Vormonat und Vorjahr.

**Rechnung:**

- Einmal durch die Tagesdatei des Zählers (`storage::forEachDay`, unter der Sperre der Aufzeichnung, keine
  Speicheranforderung im Funkpfad). Jeder Tag kostet Verbrauch × Umrechnung × (Preis + Zusatz) zu dem Preis, der an
  diesem Tag galt; die Grundgebühr zählt mit Monatsbetrag × 12 / 365 je Tag.
- Heute, laufender Monat (Grundgebühr anteilig), Vormonat (nur wenn vollständig aufgezeichnet), Ø pro Tag über die
  letzten 30 vollen Tage.
- Abrechnungsjahr: aus den Tageswerten, wenn sie bis zum Beginn zurückreichen (`days`), sonst Zählerstand jetzt minus
  Anfangsstand zum heutigen Preis (`reading`), sonst nur die aufgezeichneten Tage (`partial`). Prognose: Kosten bisher
  plus Durchschnittsverbrauch für die restlichen und die nicht aufgezeichneten Tage zum heutigen Preis plus Grundgebühr.
  Abschläge bisher und voraussichtliche Erstattung (+) oder Nachzahlung (−).
- Anders als der Browser vorher (62 Tage, Monate zum Preis zur Monatsmitte) liest das Gerät den ganzen Verlauf und
  rechnet jeden Tag zu seinem Preis.

**MQTT:** Retained JSON `<base>/meter/<id>/costs`, Discovery-Entitäten nur für Zähler mit Tarif: Preis
(`<Währung>/<Einheit>`, `state_class: measurement`, als Preis-Entität im Energie Dashboard nutzbar), Kosten heute,
Monat, Vormonat, Ø pro Tag, Abrechnungsjahr, Prognose, Erstattung/Nachzahlung (`device_class: monetary`, ohne
`state_class`, weil die Werte täglich, monatlich oder jährlich neu beginnen und HA den Rückgang sonst als negative
Kosten zählen würde). Neu gerechnet höchstens alle 5 Minuten, nach einem Telegramm frühestens nach einer Minute, sofort
nach einer Tarifänderung. Wird der Tarif entfernt, verschwinden die Entitäten.

**E-Mail:** Kosten seit dem letzten Bericht (Verbrauch aus den Zählerständen, verteilt gleichmäßig auf die Tage
dazwischen, jeder zu seinem Preis, Grundgebühr nach Dauer), im Monatsbericht der Vormonat, dazu Abrechnungsjahr,
Prognose und Erstattung oder Nachzahlung. Neue Inhaltsoption `content_costs` (Standard an). Gespeichert als
umgekehrtes Bit (`kNoCosts`), damit bestehende Einstellungen die Kosten ohne Umstellung bekommen. Die Rechnung läuft
vor der SMTP-Verbindung, damit während des Sendens keine Datei gelesen wird.

**Grenzen:** wie D62 eine Schätzung aus Funkdaten. Ohne Uhrzeit (NTP) gibt es keine Kosten je Tag, Monat und Jahr,
nur den Preis. Ohne Aufzeichnung gibt es nur das Abrechnungsjahr aus dem Anfangsstand.

**Aufbau:** Die reine Rechnung steht in `src/costs/cost_calc.{h,cpp}` (ohne NVS, Dateien und Uhr), `costs.cpp` lädt
den Tarif, holt das Datum und liest die Tageswerte. So prüft der Gerätetest `test/test_costs` die Rechnung mit
erzeugten Daten.

**Status:** `test_costs` auf dem Heltec V4: 6 von 6 Tests bestanden, Ergebnisse gleich der bisherigen
Browser-Rechnung. MQTT-Entitäten und E-Mail gegen Mitschnitt-Server auf dem PC geprüft (siehe `docs/dev/TEST_REPORT.md`).

## D65 – Konfigurationssicherung und Wiederherstellung, auch auf ein anderes Board (2026-12-10, Nutzerwunsch)

**Wunsch:** Eigene Zähler mit Bezeichnungen, AES-Schlüssel (nur verschlüsselt), WLAN, MQTT, E-Mail, Tarife und
Abrechnungszeiträume, Display, Funkprofil und Hardware sowie optional die Verbrauchshistorie sichern und
wiederherstellen, auch beim Wechsel von einem LILYGO T3 auf einen Heltec V4. Hardwarespezifisches getrennt behandeln.
Jede neue Einstellung muss künftig in die Sicherung.

**Format:** JSON Lines, eine Zeile je Bereich (`{"s":"header"|"meters"|"currency"|"tariff"|"radio"|"discovery"|
"display"|"led"|"storage"|"update"|"mqtt"|"mail"|"hardware"|"network"|"day"|"end", …}`), am Ende `end` mit der
Zeilenzahl. Zeilenweise, damit Gerät und Browser große Dateien (Historie) ohne ganzes Dokument im RAM verarbeiten;
unbekannte Zeilen späterer Versionen werden übersprungen, ein höheres `schema` im Kopf wird abgelehnt. Die
Verbrauchshistorie steht als CSV-Tageszeilen (bis 40 je JSON-Zeile) wie in `/meterscope/daily/<id>.csv`.

**Verschlüsselung:** Container `WMBSENC1`, kdf 1 = PBKDF2-HMAC-SHA256 mit 20 000 Iterationen und 16 Byte Salz →
64 Byte (AES-256-Schlüssel, HMAC-Schlüssel), AES-256-CTR mit 16 Byte Nonce, HMAC-SHA256 über Kopf und Geheimtext
(Encrypt-then-MAC). mbedTLS aus ESP-IDF, keine neue Bibliothek. Passphrase 8–64 druckbare ASCII-Zeichen, nie
gespeichert und nie im Log. Nur die verschlüsselte Sicherung enthält AES-Schlüssel und die Passwörter von WLAN,
Geräte-WLAN, MQTT und E-Mail; die einfache Datei nur `password_set`. Die Iterationszahl ist ein Kompromiss: auf dem
ESP32-S3 dauert die Ableitung rund 4 s (gemessen), mehr würde jede Prüfung und Wiederherstellung spürbar verlängern.
Das CLI entschlüsselt lokal mit `cryptography` (`backup decrypt`).

**Ablauf:** Export, Prüfen und Wiederherstellen laufen als Job in einer eigenen Task niedriger Priorität (Core 0,
nicht im Funkpfad). Ohne Speichermedium bleibt die Datei im RAM (höchstens 32 KB, ohne Historie), sonst unter
`/meterscope/backup/` auf SD oder Flash, 30 Minuten lang. Auf der SD-Karte gibt es nur einen FatFs-Dateiplatz, daher
wird nie mehr als eine Datei gleichzeitig geöffnet. Wiederherstellen in zwei Durchgängen: erst die ganze Datei prüfen
(bei Verschlüsselung zuerst nur die Prüfsumme, damit eine falsche Passphrase als solche gemeldet wird, dann jede Zeile
und die Endzeile), erst danach anwenden. Nichts wird übernommen, wenn die Datei beschädigt ist.

**Regeln beim Anwenden:**
- Zähler werden ergänzt oder umbenannt, vorhandene Zähler ohne Eintrag bleiben (kein stilles Löschen).
- Tarife nur für eigene Zähler.
- Funkprofil nur, wenn der Funkchip es kann (sonst Hinweis, bisheriges Profil bleibt).
- Hardware (Pins von Display, LED und Taste, Verdrahtung von Eigenbau-Hardware, SD-Pins) nur bei gleicher Board-ID;
  beim Wechsel T3 → V4 bleibt sie wie auf dem neuen Gerät. Das ist die getrennte Behandlung des Hardwarespezifischen.
- Netzwerk zuletzt, über denselben Kandidaten-/Bestätigungsweg wie die Seite Netzwerk (ohne Heim-WLAN sofort
  bestätigt). Gerätename und AP-Name, die das alte Gerät aus seiner MAC-Endung gebildet hatte, werden auf einem
  anderen Gerät nicht übernommen. Ohne Passwort (einfache Sicherung) wird das Heim-WLAN nur übernommen, wenn die SSID
  gleich ist.
- MQTT/E-Mail aus einer einfachen Sicherung behalten ein vorhandenes Passwort; fehlt eins, gibt es einen Hinweis.
- Historie: nur Tage vor dem ältesten eigenen Tag dieses Geräts (keine doppelten oder überschriebenen Tage), über
  temporäre Dateien und Umbenennen.
- Nicht gesichert: Laufzeitwerte (letzte Zählerstände `ms_mval`, MQTT-Ankündigungen, Mail-Status, OTA-Zustand),
  Gerätegeheimnisse (`ms_auth`), Telegrammdateien.

**API:** `GET /backup`, `POST /backup/export`, `GET /backup/download?id=`, `POST|DELETE /backup/upload`,
`POST /backup/inspect`, `POST /backup/restore` (`confirm: "RESTORE"`, `sections`). Export und Wiederherstellung
gehören zu den geschützten Aktionen wie Neustart. Ergebnis je Bereich: `applied`, `unchanged`, `skipped`, `partial`,
`error` mit Hinweisen.

**Pflege:** Wer eine Einstellung hinzufügt oder ändert, ergänzt Export (`runExport` in `src/core/backup.cpp`) und
Wiederherstellung (`applyLine`) und hebt bei einer inkompatiblen Formatänderung `kSchema` an.

**Status:** auf Heltec V4 (Testgerät) und T3 V1.6 geprüft, siehe `docs/dev/TEST_REPORT.md`. Echter Umzug T3 → V4,
Netzwerk auf ein Gerät ohne WLAN und die Verbrauchshistorie sind noch nicht auf Hardware geprüft.

**Boards mit wenig Speicher (Nutzerentscheidung 10.12.):** Boards ohne PSRAM bleiben unterstützt. Reicht der Speicher
für eine Funktion nicht, wird nur diese Funktion dort abgeschaltet oder abgestuft, sichtbar unter „Funktionen dieser
Firmware“ und in der Tabelle „Was geht auf welchem Board“ der README. Für neue Funktionen gilt: keine großen Blöcke am
Stück reservieren, Puffer nach Bedarf wachsen lassen (wie hier der Exportpuffer).

## D66 – Wenig Speicher: Funktionen statt Boards streichen; Eigenbau-ESP32 ohne TLS (2026-12-10, Nutzerentscheidung)

**Anlass:** Mit der Sicherung (D65) war die Firmware `custom_esp32` 981 Byte größer als ihr Programmbereich
(`partitions/wmbusscope_custom_4MB.csv`, 2 × 1,81 MB). Der Bereich lässt sich auf installierten Geräten nicht per
Update ändern (Partitionstabelle nur per USB).

**Entscheidung des Nutzers:** Boards mit wenig Speicher (ohne PSRAM, 4 MB Flash) bleiben unterstützt. Passt eine
Funktion nicht, fällt sie nur auf diesem Board weg. Die README stellt in „Was geht auf welchem Board“ gegenüber, was
wo geht; neue Funktionen werden darauf geprüft.

**Umsetzung:** `include/fw_features.h` mit `MS_FEATURE_TLS` (0 für `MS_BOARD_CUSTOM` auf ESP32, sonst 1), bewusst
nicht in `platformio.ini`. Ohne TLS: `tls::Conn::startTls` liefert `not_built` ohne mbedTLS-SSL-Code, die
CA-Liste wird nicht gelinkt, E-Mail nur `security: none` (Standard Port 25, andere Werte `not_supported`),
Online-Update lädt immer der Browser (`device_fetch: false`, `tls_built: false`), Funktionsanzeige `email_tls:
not_built`. Die Weboberfläche sperrt STARTTLS/SSL und sagt warum. Die Sicherung bleibt (AES/PBKDF2/HMAC aus mbedTLS
sind kein TLS).

**Abgewogen:** OpenAPI-Beschreibung (14 KB) oder die Historie in der Sicherung wegzulassen hätte nur wenige KB
gebracht. TLS spart den Großteil und war auf einem klassischen ESP32 ohne PSRAM ohnehin selten nutzbar (Handshake
braucht rund 60 KB freien RAM).

## D67 – Messstelle, Zählerwechsel und Verbrauchskorrektur (2026-12-10, Nutzeranforderung)

**Anlass:** Wird ein Zähler getauscht, beginnt der neue oft bei null. Die Verbrauchshistorie darf nicht verloren
gehen; wMBusScope soll zwischen physischem Zähler und logischer Messstelle unterscheiden (Beispiel des Nutzers:
alter Zähler Endstand 128,450 m³, Wechsel am 10.12.2026, neuer Zähler ab 0,000 m³, jetzt 2,350 m³ → fortlaufend
130,800 m³). Relevant auch für Abrechnungszeiträume, Referenzablesungen und Langzeitstatistik.

**Entscheidung:** Jeder Eintrag der Whitelist ist eine Messstelle. Ihre Kennung (`point.id`) ist die Zählernummer bei
der Anlage und bleibt bei jedem Wechsel gleich. Damit brauchen bestehende Installationen keine Migration: Ohne Wechsel
sind Kennung und Zählernummer gleich, der Versatz ist 0.

* Stand der Messstelle = Anzeige des aktuellen Zählers + Versatz. Ein Wechsel setzt Versatz_neu = Versatz_alt +
  Endstand_alt − Anfangsstand_neu. Gerechnet wird exakt in ganzen Millionstel (int64, `src/scanner/point_math.h`),
  nie in float, damit 128,450 + 2,350 genau 130,800 ergibt.
* Korrektur: gleicher Zähler, gleiche Rechnung (z. B. nach einem Rücksetzen oder einer falschen Erstanzeige).
* Unter der Kennung der Messstelle laufen: Tageswerte (`daily/<kennung>.csv`, Werte der Messstelle), Tarif und
  Kosten, MQTT-Themen und Home-Assistant-`unique_id`, E-Mail-Berichte, OLED-Monatswert. Telegramme und
  Rohaufzeichnungen bleiben je physischem Zähler (das ist, was empfangen wurde). Statistik, Zusatzwerte und der
  AES-Schlüssel gehören zum physischen Zähler und werden beim Wechsel verworfen.
* Nur der letzte Wechsel lässt sich bearbeiten oder rückgängig machen. Dabei verschiebt `storage::shiftDays` die schon
  aufgezeichneten Tageswerte um die Differenz (Tage danach ganz, der erste Tag nur sein letzter Wert), damit keine
  Sprünge entstehen: beim Wechsel auf einen neuen Zähler ab dem Tag der Eingabe (vorher wurde der neue Zähler nicht
  aufgezeichnet), bei einer Korrektur desselben Zählers ab ihrem Datum, auch schon beim Anlegen. Ältere Wechsel bleiben
  fest.
* Bis zu 8 Wechsel und 8 Referenzablesungen je Messstelle in NVS (`ms_point`, Schlüssel = aktuelle Zählernummer),
  gespeichert nur bei Abweichung vom Normalfall. Referenzablesung = Datum, Zählernummer, Wert vom Display; angezeigt
  mit Stand der Messstelle und dem letzten aufgezeichneten Tageswert.
* Sicherung: Messstelle als Feld `point` am Zähler, Tarife und Historie unter der Kennung der Messstelle.

**Abgewogen:** Eigene Messstellen-Liste getrennt von der Zählerliste (mehr NVS, Migration aller Installationen, neue
Seite) – verworfen; Neuschreiben aller Tageswerte bei jedem Wechsel – unnötig, weil die Werte vor dem Wechsel schon
stimmen. Versatz in Home Assistant über `total_increasing` mit Rücksprung – verworfen, weil HA einen Rücksprung als
Zählerreset und damit als neuen Verbrauch wertet.


## D68 – Modbus TCP für Gebäudeleittechnik, nur lesend (2026-12-10, Nutzeranforderung)

**Anlass:** Die Werte der eigenen Zähler sollen auch in Gebäudeleittechnik ohne MQTT ankommen (DDC-Regler, SPS,
z. B. Siemens Desigo PXC7). Vorgabe des Nutzers war ein beispielhafter Registerplan: Zählerstand, Tagesverbrauch,
Momentanleistung, Vor- und Rücklauftemperatur als Float32 ab 30001, RSSI, Gerätestatus und Alter des Messwerts.
BACnet/IP vielleicht später.

**Entscheidung:**

* **Ein Block je Messstelle.** Das Beispiel beschreibt einen Zähler, das Gerät hat bis zu 8. Jede Messstelle bekommt
  einen Block aus 100 Registern, Messstelle 1 genau nach dem Beispiel (30001–30014), danach Erweiterungen ab 30015.
  Die Zuordnung Block → Messstelle steht in NVS `ms_mb` unter der festen Kennung der Messstelle (D67). Löschen eines
  anderen Zählers oder ein Zählerwechsel verschiebt nichts; die Leittechnik muss nie umkonfiguriert werden. Neue
  Messstellen nehmen den ersten freien Block, von Hand umsortierbar. 16 Blöcke, damit Lücken nach dem Löschen nicht
  stören. Unit-ID je Messstelle wurde verworfen: nicht jeder Client kann mehrere Unit-IDs an einer Adresse, Blöcke
  kann jeder.
* **Nur lesen.** Funktion 04 und 03 liefern dieselben Werte (viele Clients können nur 03). Schreiben, Coils und alles
  andere: Ausnahme 01. Das passt zu „Funk nur RX“ und zu einem Protokoll ohne Anmeldung.
* **Feste Einheiten in den Float-Registern** (kWh, kW, m³/h, °C, K, Volumen m³), damit die Leittechnik nicht je Zähler
  umrechnen muss. MJ/GJ werden zu kWh. Die Einheit des Zählerstands steht in 30016.
* **Zählerstand zusätzlich exakt** als Int32 mit Zehnerexponent: Float32 hat nur 24 Bit Mantisse, ein Wärmezähler mit
  123.456,789 kWh verliert sonst Stellen.
* **Keine 0 für fehlende Werte** (CLAUDE.md §11): Float32 NaN, Int16 −32768, UInt32 0xFFFFFFFF. Ein Wasserzähler hat
  keine Temperatur, ein Zähler ohne Empfang keinen frischen Wert. Status-Bits sagen warum (aus Speicher, veraltet,
  Schlüssel fehlt, nicht dekodierbar, Batterie, Zählerfehler, Tageswert unvollständig, Zählerwechsel).
* **Tagesverbrauch** aus den aufgezeichneten Tageswerten, mit derselben Rechnung wie die Seite „Verbrauch“ (letzter
  Stand des Vortags bis neuester Stand). Ohne Aufzeichnung oder Uhrzeit NaN. Eine eigene Mitternachtsrechnung im RAM
  wurde verworfen: nach jedem Neustart falsch.
* **Wortfolge einstellbar**, Standard höherwertiges Register zuerst. Ein Testwert 1234,5 im Systemblock (39017)
  macht die Einstellung in der Leittechnik prüfbar.
* **Sicherheit:** ab Werk aus; Liste erlaubter Clients (bis 4 Adressen/Netze); keine Verbindung über das offene
  Einrichtungs-WLAN (wie die Weboberfläche); bis 4 Verbindungen, Trennen nach 120 s ohne Anfrage; nur eigene
  Zähler (D10).
* **Umsetzung:** eigene Implementierung (`src/modbus/`, rund 1.400 Zeilen mit Registerplan) statt einer Bibliothek: es braucht nur
  drei Funktionen, und das Protokoll liegt so header-only und auf dem Gerät testbar vor (`test/test_modbus`).
  lwIP-Sockets mit `select()` in einem Task auf Core 0, Priorität 1, Stack 6 KB (Dateizugriff für die Tageswerte). Der Task und seine Puffer (~5 KB
  Heap) entstehen erst beim ersten Einschalten, ausgeschaltet kostet Modbus nur ~0,3 KB statischen RAM. Werte
  werden einmal pro Sekunde aus dem Zähler-Snapshot berechnet, Tageswerte höchstens einmal pro Minute aus der
  Aufzeichnung gelesen. Funk- und Prozessor-Task rufen das Modul nie auf.
* **Für BACnet vorbereitet:** Die Werte einer Messstelle liegen normalisiert in `modbus::PointValues`, getrennt von der
  Kodierung in Register. Ein späterer BACnet/IP-Server kann dieselben Werte als Objekte ausliefern.

**Abgewogen:** eModbus/ModbusIP-Bibliotheken (mehr Code, eigener Task-/Speicherbedarf, Schreibfunktionen, die wir
nicht wollen); ein Block für alle Zähler ohne Lücken (Adressen verschieben sich beim Löschen); Modbus RTU (keine
RS-485-Hardware auf den Boards).

## D69 – Geräte in Reichweite nur per Suchlauf (2026-12-11, Nutzeranforderung)

**Anlass:** Das Hauptgerät stürzte nach 16 h beim Öffnen der Kostenseite ab (Stacküberlauf im Webserver, behoben im
selben Stand). Der Nutzer fragte, ob die dauerhafte Auswertung aller Geräte in Reichweite nötig ist, und schlug vor,
im Normalbetrieb nur eigene Zähler auszuwerten und alle anderen nur in einem Suchlauf auf Anforderung, mit dem
stärksten Empfang oben und Filtern nach Typ und Hersteller.

**Messung vorher:** Die dauerhafte Liste war nicht der Grund für den Absturz und kein Geschwindigkeitsproblem. Am
Hauptgerät liefen etwa 3 Telegramme pro Sekunde, 145 Geräte in der Liste, Warteschlange höchstens 1 tief, keine
Verluste, IRQ-Latenz höchstens 17 µs. Die Seite lud 145 Geräte in 19 Anfragen in 0,7 s.

**Entscheidung:**

* Drei Betriebsarten: aus (Standard), Suchlauf (1 bis 240 Minuten, Standard 30, nicht gespeichert) und dauerhaft
  (Expertenschalter, NVS `ms_disc/mode`). Ein Suchlauf beginnt mit leerer Liste. Nach dem Ende bleibt das Ergebnis bis
  zum Neustart oder „Liste leeren“ sichtbar, wird aber nicht mehr ergänzt.
* Außerhalb eines Suchlaufs prüft der Prozessor-Task nur noch die Kopfdaten. Telegramme fremder Geräte werden gezählt
  (`foreign_frames`) und nicht mehr dekodiert. Bisher wurden ihre Werte auch bei ausgeschalteter Liste dekodiert.
* Der Speicher der Liste (112 B je Gerät, 1000 Geräte im PSRAM oder 160 im internen RAM) wird beim Start der Suche
  belegt und bei „Liste leeren“ außerhalb einer Suche freigegeben. Auf Boards ohne PSRAM sind das 18 KB internes RAM,
  die im Normalbetrieb frei bleiben.
* Die Seite sortiert nach RSSI absteigend, neue Filter „nur Zähler“ (ohne Rauchmelder, Repeater, Raumsensoren) und
  Mindestempfang. Sie lädt in Blöcken bis zur Seitengröße des Speicherplans: 50 mit PSRAM, 4 ohne (vorher 8: eine Seite
  belegte kurz rund 20 KB Heap, auf dem T3 blieben im Suchlauf nur 2,7 KB frei). Ohne PSRAM lädt die Seite während
  eines Suchlaufs alle 20 s neu, sonst alle 10 s.
* Der alte Schalter (`ms_disc/on`, ab Werk an) wird nicht übernommen: Nach dem Update ist die dauerhafte Liste aus. Aus
  älteren Sicherungen wird `enabled` ignoriert, weil es bei fast allen nur der Werkszustand war.

**Abgewogen:** Liste weiter dauerhaft, nur mit RSSI-Sortierung (kein Gewinn für Datensparsamkeit und RAM);
Suchlauf ohne Zeitgrenze (bleibt leicht versehentlich an); den Suchlauf über einen Neustart retten (unnötig, ein
Suchlauf ist eine kurze Aktion am Bildschirm).

## D70 – FIFO-Überläufe nach Zeit und Anteil bewerten (2026-12-11, Nutzerwunsch)

**Anlass:** Das Hauptgerät (Heltec V4) zeigte auf dem Dashboard dauerhaft „FIFO-Überläufe im Funkchip aufgetreten“.
Die Diagnose ergab einen einzigen Überlauf in gut 5 Stunden bei 51.447 vollständigen Frames (0,002 %), keine
Queue-Verluste, keine Neuinitialisierung. Test-V4 und T3 hatten im selben Zeitraum keinen. Beim SX1262 zählt ein
Überlauf, wenn die Funk-Task länger als 200 Bytezeiten (16 ms bei C1) nicht liest; der Puffer von 256 Byte könnte dann
übergelaufen sein, das Telegramm wird verworfen. Wahrscheinliche Ursache ist ein Flash-Schreibvorgang (das Hauptgerät
hat als einziges das Flash-Log aktiv), nachweisen ließ es sich nicht, weil der Zähler keinen Zeitpunkt hatte.

**Entscheidung:** Die Funk-Task merkt sich die Laufzeit des letzten Überlaufs. Der Health-Status meldet
`fifo_overruns` als Warnung, wenn der letzte Überlauf weniger als eine Stunde zurückliegt oder mehr als 0,1 % der
vollständigen Frames betroffen sind, sonst als `info` (Status bleibt „ok“). Anzahl, Anteil und Zeitpunkt stehen im
Warntext und unter „Empfangsanalyse“. MQTT (`losses`) und OLED zählen weiter jeden Überlauf.

**Abgewogen:** Warnung ganz streichen (verdeckt echte Timingprobleme, die genau so sichtbar werden sollen); Zähler
nach einer Stunde zurücksetzen (Verlust ist nicht mehr nachvollziehbar); gleiche Regel für Queue-Verluste (die sind
bisher nie aufgetreten und deuten auf eine überlastete Verarbeitung, bleiben daher sofort eine Warnung).

## D71 – Projektwebsite aus Doku und Gerätekatalog (2026-12-13, Nutzerwunsch)

**Anlass:** Wer nach „Funkwasserzähler auslesen“ oder einem Zählermodell sucht, soll das Projekt finden. Bisher gab es
nur die Installationsseite und die Texte auf GitHub.

**Entscheidung:** `tools/make_site.py` baut aus README, `docs/` und `docs/compat/catalog.json` eine statische Website,
Aufbau und Pflege stehen in [WEBSITE.md](WEBSITE.md).

* Die Startseite liegt in der Wurzel, der Installer unter `/installation/`. `update.json`, Manifeste und Firmware
  bleiben in der Wurzel, weil Geräte im Feld sie dort abholen.
* Eigene Seiten nur für Zähler mit Modellname und Decoder (69 von 140). Fast leere Seiten für den Rest wären für Leser
  nutzlos und fallen bei Google unter massenhaft erzeugte Inhalte.
* Der Workflow läuft zusätzlich bei Pushes auf `main`, sonst käme geänderte Doku erst mit dem nächsten Release online.
  Firmware kommt dann aus dem neuesten Release einschließlich Vorabversionen, damit `update.json` nie zurückfällt.
* Keine fremden Schriften, Skripte, Zählpixel oder Cookies. Einzige Pakete beim Bauen sind markdown-it-py und Pillow,
  beide mit Prüfsumme festgelegt.
* Strukturierte Daten nur, wo sie stimmen: keine Bewertungen und kein `Product` für Zähler anderer Hersteller.

**Abgewogen:** Jekyll oder Hugo (zusätzliches Werkzeug, der Katalog bräuchte trotzdem ein Skript davor); Website in einem
eigenen Repository (zweite Quelle für dieselben Texte); Installer in der Wurzel lassen (dann hätte die stärkste Adresse
keinen Inhalt für Suchende).

## D72 – Bis zu 16 eigene Zähler auf Boards mit PSRAM (2026-12-14, Nutzerwunsch)

**Anlass:** Ein Nutzer hat 9 Heizkostenverteiler, bei 8 eigenen Zählern war Schluss („whitelist full“). Zähler,
Schlüssel, Tarife und Statistik vorhandener Geräte müssen das Update überstehen.

**Entscheidung:**

* 16 Zähler mit PSRAM, 8 ohne (`max_meters` im Speicherplan, `GET /meters` meldet `capacity`). Ein Zähler kostet über
  alle Module rund 2,4 KB RAM, auf Boards ohne PSRAM fehlt der Platz. Die Puffer werden beim Start in der Größe des
  Speicherplans angelegt, Boards mit 8 Zählern brauchen also nicht mehr als vorher.
* Keine Umwandlung gespeicherter Daten. Die ersten 8 Einträge bleiben Byte für Byte im Format von 1.1.0, Nr. 9 bis 16
  stehen in einem zweiten Block gleicher Bauart (`list2`, `v2`, `st2`). Eine ältere Firmware findet die ersten 8 weiter,
  wichtig auch für den automatischen Rückfall nach einem misslungenen Update.
* Zweiter Einstellungsbereich. Der NVS-Bereich (20 KB) war im Test mit 12 Zählern samt Schlüssel und Tarif voll, danach
  ließ sich nichts mehr speichern, auch kein WLAN. Neue Datensätze je Zähler gehen deshalb in 32 KB der Partition
  `spiffs`, sobald im ersten Bereich weniger als 130 Einträge frei wären. Die Partition gibt es in jeder
  Partitionstabelle, benutzt hat sie bisher nichts. Beim Hinzufügen eines Zählers ziehen vorhandene Datensätze um, falls
  der erste Bereich schon knapp ist. Das hilft auch Boards mit 8 Zählern und vielen Ablesungen.
* Der zweite Bereich wird erst angelegt, wenn er gebraucht wird. Er gilt nur mit dem Merker `ms_ext/v`. Fehlt der, etwa
  nach dem Löschen der Einstellungen über USB, wird der Bereich neu angelegt, alte Schlüssel tauchen also nicht wieder auf.
* In der Sicherung kann die Zählerliste über mehrere Zeilen gehen, weil eine Zeile höchstens 8 KB lang sein darf.

**Grenzen:** Nach einem Wechsel zurück auf 1.1.0 fehlen dort Tarife, Schlüssel und Ablesungen, die schon im zweiten
Bereich liegen, bis wieder eine neue Firmware läuft. 1.1.0 liest aus einer Sicherung mit mehr als 8 Zählern nur die, die noch
Platz haben.

**Abgewogen:** 32 Zähler (Modbus hat 16 feste Registerblöcke, und gebraucht hat das bisher niemand); NVS vergrößern (geht nur mit neuer Partitionstabelle, also nicht per Update); Telegrammspeicher je nach
Zählerzahl verkleinern (spart im PSRAM nichts, was fehlt, und der Verlauf im Flash wird ohnehin geteilt).

## D73 – OMS Security Mode 7 als Beta (2026-12-18, Issue #8)

**Anlass:** Ein Nutzer mit SX1262-Eigenbau hat Techem-Heizkostenverteiler (FHKV data IV) und einen Diehl Sharky 775,
beide senden mit Mode 7. Bisher stand dort „Verfahren nicht unterstützt“, obwohl er die Schlüssel hat.

**Entscheidung:**

* Mode 7 (OMS Security Profile B) wird mit dem vorhandenen Zählerschlüssel entschlüsselt. Aus ihm werden per AES-CMAC
  zwei Schlüssel abgeleitet (Kenc mit 00, Kmac mit 01, dazu Nachrichtenzähler aus der AFL und Geräte-ID). Unterstützt
  ist nur die Ableitung über CMAC (KDF 1 im CFG-Zusatzbyte), alles andere bleibt `method_not_supported`.
* Steht eine MAC in der AFL, wird sie vor dem Entschlüsseln geprüft. Passt sie nicht, gilt der Schlüssel als falsch und
  das Telegramm bleibt unangetastet. Danach AES-CBC mit IV 0 und die übliche 2F-2F-Prüfung.
* Die Lage der AFL-Felder merkt sich der Header beim Parsen in sechs einzelnen Bytes. Der Header steckt in jedem
  gespeicherten Telegramm, deshalb keine 16-Bit-Felder; AFL über 255 Bytes hinaus wird nicht ausgewertet.
* Kein eigenes Versionsetikett. Mode 7 kommt mit der normalen Version 1.3.0 und trägt in der Oberfläche und in der Doku
  den Hinweis „Beta“, bis Rückmeldungen mit echten Geräten da sind.

**Geprüft:** RFC-4493-Testvektoren für CMAC, das XEE-Beispieltelegramm aus der wmbusmeters-Doku (falscher Schlüssel wird
an der MAC erkannt, richtiger liefert 2F 2F und Werte) und der Aufbau eines Techem-Telegramms (ELL 8C, AFL, Mode 7).
Ein echtes verschlüsseltes Mode-7-Telegramm eines Nutzers fehlt noch.

**Abgewogen:** Mode 7 ohne MAC-Prüfung (spart Rechenzeit, zeigt bei falschem Schlüssel aber Unsinn an); eigene
Vorabversion 1.3.0-beta (der Nutzer wollte nur den Modus als Beta kennzeichnen, nicht die ganze Version).
