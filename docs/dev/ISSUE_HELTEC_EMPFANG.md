# Offenes Problem: Heltec V4 (SX1262) empfängt weniger als der T3 (SX1276)

Stand 2026-12-04, Firmware 0.9.10 (Nachträge bis 0.9.12 in den Tabellen). Diese Datei ist der Einstieg für die weitere Arbeit am Empfang der
Heltec-Boards. Messdetails stehen im [Testbericht](TEST_REPORT.md), Hardwaredetails in [HARDWARE.md](../HARDWARE.md).

## Problem

Das Heltec WiFi LoRa 32 V4.3 (SX1262 mit KCT8103L-Frontend) empfängt nebeneinander mit dem T3 (SX1276)
nur **77–84 % der gültigen Frames** des T3, obwohl sein RSSI etwa 15–20 dB höher ist (LNA im Frontend).
Gleichzeitig hat es etwa **doppelt so viele Fehlstarts** (`header_invalid`). Der Pegel ist also nicht der
Engpass, sondern die Empfangsstrecke des SX1262 oder ihre Einstellung. Intern gehen keine Frames verloren
(FIFO-Überläufe, Timeouts, Queue-Verluste, Reinits, Radio-Fehler in allen Messungen 0).

**Neubewertung 04.12. mittags:** Seit der T3 direkt neben den Heltecs steht (~10:35), empfängt der V4.3 in
allen Läufen 130–150 % der gültigen Frames des T3. Der Rückstand oben kam überwiegend vom günstigeren Standort
des T3. Die doppelte Fehlstartrate des SX1262 bleibt; offen ist jetzt vor allem, ob sich der SX1262 noch
verbessern lässt (Kandidaten unten) und warum der T3 eigene Telegramme verpasst (4–11 statt 12–15 je 10 min).

Für die eigenen Zähler (12345678, 12345679, QDS, C1) reichen alle Boards: Auch das schwächste Board empfängt
jedes Telegramm. Es geht um die Reserve bei schwächeren Sendern und um den Abstand zum T3.

## Boards und Stand

| Board | USB | WLAN | Firmware | Antenne (Stand 04.12. 10 Uhr) | Bemerkung |
|---|---|---|---|---|---|
| T3 V1.6 (SX1276) | COM7 (CP210x) | 192.168.1.50 | 0.9.11 | kleinere 868-MHz-Antenne (seit 04.12. ~09:50), seit ~10:35 direkt neben den Heltecs | Referenz, Produktivgerät mit SD. **COM7 nicht öffnen** – das startet den T3 neu; nur HTTP |
| Heltec V4.3, KCT8103L, MAC xx:xx:xx:xx:xx:xx | COM8 (natives USB) | 192.168.1.51, meterscope1 | 0.9.12 | lange 868-MHz-Antenne | Hauptkandidat für die Verbesserung. WLAN nur −82 dBm |
| Heltec V4.2, GC1109, MAC xx:xx:xx:xx:xx:xx | COM9 (natives USB) | 192.168.1.52 | 0.9.12 | kleine Spiralantenne | ~35 dB weniger Pegel als V4.3, vermutlich Hardwaredefekt (siehe unten) |

## Bisherige Messungen (gültige Frames, Anteil am T3)

| Datum / Firmware | Änderung | Ergebnis |
|---|---|---|
| 03.12. 0.9.5 | SX1262-Treiber neu, mitgelieferte Antenne, ohne WLAN | 77–80 % des T3, `header_invalid` 2,5× |
| 03.12. 0.9.6/0.9.7 | WLAN-Client mit −82 dBm | 64 % des T3 → schwaches WLAN kostet ~15 % |
| 03.12. 0.9.7 | Empfangspuffer seltener lesen (SPI-Polling 12 ms statt 1 ms) | kein messbarer Unterschied, behalten |
| 03.12. 0.9.7 | WLAN-Antenne am V4.3 montiert | 82 % des T3 |
| 04.12. 0.9.8 | Präambeldetektor 16 statt 8 Bit | **+6 %** gültige Frames, 30–75 % weniger Fehlstarts, Standard |
| 04.12. | Gauß-Filter BT 0,5 | kein Effekt (+1 %), bleibt aus |
| 04.12. | V4.2: vier Ansteuerungen des GC1109 | alle ~−36 dB gegen V4.3 → Frontend ohne Einfluss |
| 04.12. 10:00 | V4.3 mit langer Antenne, T3 mit kleinerer Antenne | V4.3 84 % des T3, V4.2 44 % |
| 04.12. 10:31–11:32 | RX-Filter 312 / 373,6 kHz statt 234 kHz (6 Läufe) | **−6 % / −8 %** auf beiden Heltecs, verworfen |
| 04.12. 11:34–12:04 | RX-Filter 187 / 156 kHz (3 Läufe) | V4.3 +7 % / +6 %, V4.2 ±0 – je ein Lauf |
| 04.12. 12:06–12:36 | Mittenfrequenz −20 / +20 kHz (3 Läufe) | −2 bis −4 %, symmetrisch → kein Versatz, verworfen |
| 04.12. 12:37–13:17 | Wiederholung 187 gegen 234 kHz (4 Läufe) | **V4.3 +4–5 %** (jeder Lauf), V4.2 +3 % / ±0 → Standard ab 0.9.11 |
| 04.12. 15:00 0.9.11 | Fehlstarts nach Ursache | ~45 % am V4.3 sind echte C-Frames mit 1 Bitfehler im Frame-Typ-Byte, Rest Rauschen |
| 04.12. 15:20 0.9.12 | Frame-Typ mit 1 Bitfehler zulassen | **+2,6 % (V4.3) / +2,8 % (V4.2)** gültige Frames, direkt gezählt |
| 04.12. | RadioLib `fixGFSK` | bei 100 kcps ohne Wirkung (Register schon auf den Werten), verworfen |
| 04.12. 15:35–15:56 | KCT8103L-LNA im Bypass (2 × 10 min) | **−13 %**, LNA bleibt an |
| 04.12. 15:58–16:21 | V4.3 ohne WLAN (4 × 5 min) | **+7 %** gültige Frames, weniger CRC-Fehler |
| 04.12. 16:32–16:48 | WLAN-Sendeleistung 8,5 statt 20 dBm (3 × 5 min) | V4.3 **+5,5 %**, V4.2 ±0; bei −80 dBm WLAN kaum erreichbar |

## Schon geprüft bzw. festgelegt (nicht wiederholen)

* RX-Gain steht auf „boosted“ (Register 0x08AC = 0x96).
* Präambeldetektor 16 Bit (Build-Flag `MS_SX1262_PREAMBLE_DET`), Pulsform ohne Filter
  (Build-Flag `MS_SX1262_PULSE_SHAPE`).
* Long-Packet-Methode, kein 255-Byte-Limit; Puffer wird alle 12 ms gelesen.
* Frontend-Steuerung entspricht Datenblatt, Meshtastic und MeshCore (`src/board/frontend.cpp`).

## Kandidaten, in empfohlener Reihenfolge

1. ~~**RX-Bandbreite.**~~ Erledigt 04.12.: breiter ist schlechter; 187 kHz bringt am V4.3 +4–5 %, am V4.2
   0 bis +3 % → Standard seit 0.9.11. Ursprüngliche Beschreibung: C1T1 nutzt am SX1262 0x0A = 234 kHz (Doppelseitenband). Der SX1276 hat 250 kHz plus
   eigenen AFC-Filter, der SX1262 keine AFC. Bei ±50 kHz Hub bleibt kaum Platz für den Frequenzversatz der
   Zähler. Testen: Profil `C1T1_WIDE` (373,6 kHz, ohne Neubau umschaltbar) und 0x19 = 312 kHz (Tabelle `kBw`
   in `src/radio/sx1262.cpp`, Feld `sx126x_bw` in `src/radio/radio_profiles.cpp`).
2. ~~**Frequenzversatz.**~~ Erledigt 04.12.: ±20 kHz kosten symmetrisch 2–4 %, kein Versatz. Ursprünglich: Mittenfrequenz in Schritten von ±10–20 kHz verschieben (Expertenparameter), um zu
   sehen, ob Zähler mit Versatz senden.
3. ~~**Fehlstarts untersuchen.**~~ Erledigt 04.12. (0.9.11/0.9.12): Fehlstarts sind am V4.3 zu ~45 % echte
   C-Frames mit einem Bitfehler im Frame-Typ-Byte (jetzt toleriert, +2,6 %), der Rest Rauschen beim Grundpegel
   (kostet ~0,2 % Empfangszeit). Offen: T3 auf 0.9.12 (Nutzerfreigabe). Ursprünglich: Lokal und nur als Aggregat auswerten, wie `header_invalid`-Frames aussehen
   (falsche Synchronisation auf Rauschen oder abgeschnittene echte Frames). Davon hängt ab, ob Sync-Wort,
   Präambel oder Längenauswertung der Hebel ist.
4. ~~**RadioLib `fixGFSK`**~~ Erledigt 04.12.: wirkt nur bei 0,6/1,2 kbps, bei 100 kcps schreibt sie die
   Rücksetzwerte, die am Chip schon stehen (Registerabfrage). Ursprünglich: (undokumentierte Registerkorrektur für GFSK): zuerst im RadioLib-Quelltext nachsehen,
   welche Register sie setzt und für welche Bitraten, dann als Build-Flag testen.
5. ~~**LNA-Übersteuerung.**~~ Erledigt 04.12.: Bypass kostet 13 % gültige Frames (≈ 24 dB weniger Pegel),
   LNA bleibt an. Ursprünglich: Der eigene Zähler kommt am V4.3 mit −22 dBm an. Test: KCT8103L im Bypass
   (CTX = GPIO5 HIGH) gegen LNA an, Kreuzvergleich.
6. ~~**WLAN-Einfluss**~~ Erledigt 04.12.: Ohne WLAN +7 % gültige Frames (auch bei −50 dBm WLAN-Pegel),
   Ursache Bitfehler, nicht Rechenzeit. Folgekandidat 7.
7. ~~**WLAN-Sendeleistung senken**~~ Gemessen 04.12.: 8,5 dBm bringt am V4.3 +5,5 % (V4.2 ±0), macht das
   Board bei schwachem WLAN aber schwer erreichbar. Umgesetzt in 0.9.13 als pegelabhängige Absenkung (D27).
   Ursprünglicher Text zu 6: WLAN-Einfluss am V4.3: einmal ohne WLAN-Verbindung bzw. mit besserem WLAN-Pegel messen, da
   −82 dBm nachweislich Empfang kostet.

## Messmethode

* Kurze Läufe (10 min), **tagsüber** (nachts fällt die Funklast auf ~1/3), alle Boards nebeneinander.
* Werkzeug: `python tools/compare_boards.py --board T3=192.168.1.50 --board V4.3=192.168.1.51
  --board V4.2=192.168.1.52 --minutes 10` (nur HTTP, nur Aggregate, keine fremden Kennungen).
* **Kreuzvergleich** für Treiberänderungen: Variante A auf V4.3 und B auf V4.2 messen, dann tauschen und
  das Verhältnis V4.2/V4.3 der beiden Läufe vergleichen. Das gleicht Schwankungen der Funklast aus und
  funktioniert auch mit dem schwächeren V4.2. Effekte unter ~5 % sind bei ~500 Frames je Lauf nicht belastbar.
* Testvarianten als Build-Flags (`PLATFORMIO_BUILD_FLAGS`), danach wieder ohne Flag bauen.
* Weitere Test-Flags: `MS_KCT_LNA_BYPASS` (V4.3 ohne LNA), `MS_TEST_NO_WIFI` (WLAN aus, Messung über USB),
  `MS_STRICT_C_PREFIX` (Frame-Typ-Byte exakt wie bis 0.9.11).
* `-DMS_TEST_BW_PROFILES` fügt Testprofile hinzu, die zur Laufzeit per `PUT /radio` umschaltbar sind (nicht
  gespeichert): `C1T1_BW312`, `C1T1_BW187`, `C1T1_BW156` (Filter), `C1T1_FM20` / `C1T1_FP20` (Mitte ±20 kHz).
  Damit lassen sich mehrere Varianten ohne erneutes Flashen im Latin Square über beide Heltecs rotieren.
* Wenn die Funklast stabil ist (Heltec-Zahlen gleicher Variante innerhalb ±2 %), die absoluten Zahlen je
  Board vergleichen; das Verhältnis zum T3 nur, solange der T3 nicht bewegt wird.
* RSSI-Abstände aus der Geräteliste schwanken je nach Fenster um mehrere dB (+15 bis +20 dB V4.3 gegen T3);
  für Aussagen die Zahl gültiger Frames verwenden.

## V4.2: vermutlich Hardwaredefekt (eigener Strang)

Das V4.2 liegt mit drei verschiedenen Antennen und vier Frontend-Ansteuerungen gleichbleibend ~35 dB unter
dem V4.3. Letzter Nachweis: die lange Antenne des V4.3 für 10 min ans V4.2. Bleibt der Abstand, ist das Board
defekt → Reklamation (gekauft am 02.12.2026). Für Kreuzvergleiche bleibt es nutzbar.

## Randbedingungen

Nur Empfang (RX), keine Sendefunktion. Kurze Messungen, Verkürzung im Testbericht nennen. Fremde Geräte nur
aggregiert. Nichts an der Nutzerkonfiguration ändern, ohne zu fragen. Push und Merge nur auf Wunsch.
Branch `firmware-0.9.0`.
