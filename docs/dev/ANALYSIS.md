# Live-Analyse

Diese Datei enthält echte Messergebnisse. Konkrete Verbrauchswerte und
Rohtelegramme des eigenen Zählers stehen bewusst **nicht** im Repository. Sie
liegen lokal in `captures/` (gitignored).

## Messung 1 – C1+T1, 868,95 MHz, 2026-12-01 20:53–21:23 (Abend)

| Parameter | Wert |
|---|---|
| Hardware | LILYGO T3 V1.6.x (ESP32-PICO-D4, SX1276), mitgelieferte Antenne, Innenraum in derselben Wohnung wie der Zähler |
| Firmware | 0.1.0+ (Commit `bcbed30`), Profil `C1T1` (RxBw/AfcBw 125/125 kHz) |
| Last | nur USB-Polling alle 5 s durch `tools/meterscope.py capture`; kein WLAN, kein Webclient |
| Messdauer | 1801,8 s (aus Statistik-Snapshots) |
| Aufzeichnung | `captures/c1t1_2026-12-01_live1.jsonl` (lokal) |

### Eigener Zähler 12345678 – Empfang nachgewiesen

Der erste gültige eigene Frame kam bei Uptime 243,9 s.

| Feld | Beobachtung (aus 4 Telegrammen, alle identisch) |
|---|---|
| Modus / Frameformat | **C1 Frame A** |
| CRC | 4/4 `valid` |
| Hersteller (M-Feld) | **QDS** (0x4493, auf Funk `93 44`), deckt sich mit der Hypothese |
| ID (A-Feld) | **12345678** (auf Funk `78 56 34 12`), deckt sich mit dem Typenschild |
| Version / Medium | **0x1A** (dezimal 26) / **0x07 (Wasser)** |
| C-Feld | 0x44 (SND_NR) |
| L-Feld / Länge inkl. CRC | 57 / 66 Bytes |
| CI | **0x7A** (kurzer TPL-Header) |
| Konfigurationsfeld | 0x2000, daraus **Security Mode 0** (unverschlüsselt); Bit 13 („synchron“) gesetzt |
| Access-Nummer | steigt um 1 pro Telegramm |
| Decoderstatus | `unencrypted_not_decoded` (die Firmware dekodiert keine Nutzdaten) |
| RSSI | −47,5 … −45,0 dBm (Median −45,75 dBm) |
| Sendeintervall | **440,1 s** Median (min 439,9 s, max 440,3 s; 3 Intervalle) |

Folgerungen und Unsicherheiten:

* Der Zähler sendet C-Mode-AMR auch abends. Das gemessene Intervall von etwa
  440 s weicht vom Datenblattwert 450 s ab. Mit 3 Intervallen ist die
  Stichprobe klein. Die Uptime-Uhr des ESP32 (Quarz, Größenordnung ppm) kann
  10 s Abweichung nicht erklären.
* Die Versionskennung 0x1A = 26 fällt zahlenmäßig mit dem Aufdruck „26“ auf
  dem Typenschild zusammen. Laut Spezifikation wird das **nicht**
  gleichgesetzt.
* Walk-by-Telegramme (112 s, 08–18 Uhr) waren zur Messzeit nicht zu
  erwarten. Ob der Zähler zusätzlich S1 sendet, ist **ungeprüft**.
* Die Telegramme sind unverschlüsselt. Für die Verbrauchsdekodierung ist kein
  Schlüssel nötig.

### Nutzdaten (Struktur, manuell nach EN 13757-3 DIF/VIF interpretiert)

Die Interpretation ist noch nicht durch wmbusmeters gegengeprüft.

| DIF/VIF | Bedeutung (Interpretation) |
|---|---|
| `0C 13` | aktuelles Volumen, BCD 8-stellig, Liter |
| `4C 13` | Volumen Speicher 1 (vermutlich Stichtagswert) |
| `42 6C` | Datum Speicher 1 (Typ G), aktuell `FFFF` = nicht gesetzt |
| `CC 08 13` | Volumen Speicher 17 |
| `C2 08 6C` | Datum Speicher 17 (Typ G), plausibel ein Monatsende |
| `02 BB 56` | VIF 0x3B (Durchfluss l/h) mit VIFE 0x56, Bedeutung der VIFE ungeprüft |
| `32 6C` | Funktionsfeld 3 (Wert im Fehlerzustand), Datum, `FFFF` |
| `04 6D` | Datum/Uhrzeit des Zählers (Typ F), plausibel zur Messzeit |

Das aktuelle Volumen lag in derselben Größenordnung wie die Display-Ablesung
auf dem Foto und stieg während der Messung leicht an. Ein **zeitnaher Abgleich
mit dem Display steht noch aus.**

### Empfängerverhalten (alle Frames, eigene und fremde)

| Zähler (Delta über 1801,8 s) | Wert |
|---|---|
| IRQs (FifoLevel) | 36 486 |
| Sync-Erkennungen / vollständige Frames | 5 472 / 5 169 |
| ungültiger Frameanfang (kein C/T) | 303 |
| CRC gültig / ungültig | 4 431 / 715 (**86,1 %** gültig) |
| Decodierfehler nach vollständigem Lesen | 23 |
| C1 / T1 | 5 136 / 10 |
| Frame A / B | 5 146 / 0 |
| fremde Frames, nur gezählt (davon Herstellercode QDS) | 4 427 (61) |
| eigene Frames | 4 (CRC-Fehler: 0) |
| **FIFO-Overruns / Queue-Verluste / Timeouts / Reinits** | **0 / 0 / 0 / 0** |
| Präambel-ohne-Sync-Restarts | 1 929 |

| Maximalwerte seit Boot | Wert |
|---|---|
| IRQ bis Radio-Task | **45 µs** |
| Frame lesen (dominiert von der Sendedauer) | 19,5 ms |
| RX wieder scharf nach Frame | 199 µs |
| RX-Befehl bis PLL-Lock | 96 µs |
| Queue-Tiefe | 1 von 6 |

Bewertung:

* Unter dieser Last (nur USB) gab es keine intern verursachten Verluste.
* Die CRC-Quote von 86 % bezieht sich auf alle Sender in der Umgebung,
  darunter weit entfernte und schwache. Sie ist **keine** Empfangsquote des
  eigenen Zählers. Für den eigenen Zähler gilt: 4 von 4 empfangenen Frames
  waren gültig. Wie viele er tatsächlich gesendet hat, ist unbekannt. Bei
  440 s Intervall und 1 558 s zwischen dem ersten und letzten Empfang passt das
  zu lückenlosem Empfang (3 Intervalle). Vor dem ersten Telegramm ist ein
  verpasstes Intervall nicht ausgeschlossen.

### Nächste Schritte
1. Display ablesen und mit dem zuletzt empfangenen Volumen vergleichen (Einheit/Skalierung).
2. Nutzdaten mit wmbusmeters (`qwaterv2`) gegenprüfen. Lokal fehlt WSL/Linux;
   alternativ LXC.
3. Profilvergleich `C1T1` gegen `C1T1_WIDE` anhand des RSSI und der CRC am eigenen Zähler. Erledigt am 09.12.2026
   über alle Telegramme in Reichweite (TEST_REPORT): C1T1 bleibt Standard, WIDE nur bei starken Signalen.
4. Dieselbe Messung unter WLAN-/HTTP-/WebSocket-Last, sobald diese implementiert sind.
5. Ein Walk-by-Fenster tagsüber (08–18 Uhr) messen.

## Messung 2 – dieselbe Empfängerkonfiguration unter Netzwerklast, 2026-12-01 abends

Die Details stehen in `docs/dev/TEST_REPORT.md` (Lasttest). Kurzfassung:

* Unter 5–6 HTTP-Anfragen/s und 3 WebSocket-Clients traten keine FIFO-Overruns, Queue-Verluste oder Timeouts auf.
  Die IRQ-Latenz lag nach dem Fix bei max. 58 µs, bei einem Budget von etwa 5 ms bis zum FIFO-Überlauf.
* Eigener Zähler: 1 Telegramm in 10 min Last. Es erreichte beide lesenden WebSocket-Clients.
  Bei 440 s Intervall ist das plausibel. Stichprobe zu klein für eine Quote.
* Eine Lastabhängigkeit der CRC-Quote ist mit diesen Daten weder belegt noch ausgeschlossen (siehe Bewertung dort).

## Messung 3 – Verbrauchsdekodierung eigener Zähler, 2026-12-01 ~23:35

* Firmware 0.4.0 dekodiert das C1-Telegramm (Mode 0) des Zählers 12345678
  vollständig. Hauptwert: Volumen, BCD8, VIF 0x13 (Liter), angezeigt in m³.
  Dazu kommen Stichtagswert und -datum (Speicher 17), Durchfluss
  (VIF 0x3B mit VIFE, Bedeutung der VIFE nicht ausgewertet) und Zähleruhr
  (Typ F).
* **Abgleich mit dem Display: bestätigt** durch den Nutzer (Stand passt). Der
  konkrete Wert wird bewusst nicht im Repository abgelegt.
* Folge für Home Assistant: Der Wert ist als kumulativer Zählerstand in m³
  geeignet (`device_class: water`, `state_class: total_increasing`).
