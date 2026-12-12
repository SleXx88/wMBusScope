# Quellen und Herkunft der Maße

Jeder Wert in [`src/params.py`](src/params.py) trägt eine Herkunftsmarke:

| Marke | Bedeutung |
|---|---|
| **[STEP]** | aus dem offiziellen Heltec-3D-Modell gemessen (Bounding Boxes der Einzelteile) |
| **[DWG]** | aus der Maßzeichnung in den Heltec-Datenblättern |
| **[SCH]** | aus den Heltec-Schaltplänen (Bauteilfunktion, Bestückung) |
| **[CALC]** | berechnet (Biegebalken, Dehnung, Kräfte – siehe `checks/mechanics.py`) |
| **[ASM]** | Annahme / Konstruktionsentscheidung, **nicht** durch eine Quelle belegt |
| **[EST]** | Schätzung, muss am echten Teil nachgemessen werden |

## 1. Primärquellen (Hersteller)

| Quelle | Inhalt | lokale Kopie |
|---|---|---|
| https://heltec.org/project/wifi-lora-32-v4 | Produktseite, Revisionen, Ressourcen-Links | – |
| https://docs.heltec.org/ | Dokumentation | – |
| https://resource.heltec.cn/download/WiFi_LoRa_32_V4/datasheet/WiFi_LoRa_32_V4.2.0.pdf | Datenblatt V4.2 inkl. Maßzeichnung | `docs/datasheets/v42.pdf` |
| https://s.heltec.cn/download/WiFi_LoRa_32_V4/datasheet/WiFi_LoRa_32_V4.3.1_Datasheet.pdf | Datenblatt V4.3.1 inkl. Maßzeichnung | `docs/datasheets/v431.pdf` |
| https://resource.heltec.cn/download/WiFi_LoRa_32_V4/ | Schaltpläne V4.2 / V4.3, Pinbelegung, 3D-Modell | `docs/datasheets/sch_V4.2.pdf`, `sch_V4.3.pdf`, `V4_pinmap.png`, `vendor/HTIT-WB32LAF_V4.3.1.step` |

### Buchse und Antennen (`src/rf_parts.py`)

Eigene Geometrie nach den veröffentlichten Maßen, keine Hersteller-CAD-Dateien. Nicht bemaßte Details sind aus der Zeichnung abgegriffen ([SCL], etwa ±0,3 mm). Das Gewinde ist als Rillen ohne Steigung dargestellt.

| Teil | Vorbild | Wichtige Maße | Datenblatt |
|---|---|---|---|
| SMA-Einbaubuchse mit U.FL-Pigtail | TE/Linx CSH-SGFB-100-UFFR | 1/4"-36 UNS, 11,4 mm ab Flansch, Flansch 2,6 mm, SW 8, Abflachung 5,9 mm | https://docs.rs-online.com/d548/A700000010108426.pdf |
| Antenne 868 MHz | Taoglas TI.85.2113 | 198 mm, Ø 13, 22,5 g, knickbar, SMA male | https://www.taoglas.com/datasheets/TI.85.2113.pdf |
| Antenne 2,4 GHz | Pulse W1027 | 136,8 mm, Ø 10 / Ø 6, 13 g, knickbar, Standard RP-SMA, SMA male auf Anfrage | https://www.mouser.com/datasheet/2/336/W1027-1527084.pdf |

Angenommen [ASM]: Die Überwurfmutter greift 4,9 mm über die Buchse.

## 2. Projektquellen

| Quelle | Verwendung |
|---|---|
| https://github.com/SleXx88/wMBusScope (`docs/logo/`) | Original-Logo `wmbusscope.svg`, Schriftzug `wmbusscope-text.svg` – unverändert in `assets/logo/original/` |
| https://makerworld.com/de/models/2418807-heltec-v4-desktop-case | nur als Anregung angesehen; **keine Geometrie übernommen** – das Gehäuse ist eine eigene Konstruktion |

## 3. Verifiziert (Quelle + Geometrie stimmen überein)

| Größe | Wert | Quelle |
|---|---|---|
| Platinenumriss inkl. Nase und Fasen | 51,69 × 25,40 mm, Nase 17,78 / 10,16 breit | [STEP] = [DWG] |
| Gesamthöhe Platine + Display | 10,7 mm | [STEP] = [DWG] |
| USB-C-Überstand über die Platinenkante | 0,97 mm | [STEP] |
| PRG/RST-Taster | X 2,159, Y ±7,906, Oberkante 2,52 mm | [STEP] = [DWG] (3,43 vom USB-Rand, 15,81 Abstand) |
| Zuordnung PRG = GPIO0 (+Y), RST = EN (−Y) | im Gehäuse beschriftet als FN (Funktionstaste in wMBusScope) und RST | [SCH] |
| Status-LED LED3 weiß, GPIO35, bei (7,351 / −8,600) | | [STEP] + [SCH] |
| Lade-LED LED2 bei (7,351 / −7,212) – wird bewusst **nicht** sichtbar gemacht | | [STEP] + [SCH] |
| Display-Halter (Kunststoff) X 13,61…46,61, ±9,30, Höhe 5,5 | | [STEP] + [DWG] |
| U.FL-Positionen LoRa (Nase) und Wi-Fi (Unterseite) | | [STEP] + [SCH] |
| Tiefstes bestücktes Unterseiten-Bauteil (GNSS-Stecker) −5,16 mm | | [STEP] |

**Revisionen:** V4.2 und V4.3.1 haben dieselbe Maßzeichnung (Umriss, Taster, Display, USB).
V4.3 hat das HF-Frontend getauscht (GC1109 → KCT8103L), mechanisch ohne Auswirkung.
Das Gehäuse ist daher für V4.2, V4.3 und V4.3.1 ausgelegt; geprüft wurde gegen das V4.3.1-STEP.

**Wi-Fi-Antenne:** ab Werk ist die 2,4-GHz-Leiterplattenantenne aktiv. Der IPEX-Anschluss für
eine externe Wi-Fi-Antenne erfordert eine Bestückungsänderung (V4.2: L1 entfernen und 0 Ω auf
L2; V4.3/4.3.1: den 0-Ω-Widerstand von R43 auf R44 umsetzen) [SCH]. Deshalb ist die zweite SMA-Buchse
(Variante B) optional.

## 4. Geometrisch geprüft (am CAD gemessen, nicht am realen Teil)

Siehe [VALIDATION.md](VALIDATION.md): Kollisionen, Spiel von Stößel und LED-Röhre,
Einsetzwege von Platine und Deckel, Abstand zum FPC-Antennenstreifen.

## 5. Berechnet

Federn, Rastkräfte, Tastenkraft, USB-Steck-/Zugkraft, Lochleibung der SMA-Scheibe:
`checks/mechanics.py` (Biegebalken-Näherung, Werkstoffwerte für **gedrucktes** ASA, konservativ).

## 6. Annahmen – vor dem ersten Druck bzw. am Muster prüfen

| Annahme | Wert | Warum offen |
|---|---|---|
| Stiftleisten **nicht** eingelötet | – | werden lose geliefert; mit Leisten passt die Platine nicht |
| Lage/Größe des aktiven OLED-Bereichs im Fenster des Halters | 22,0 × 11,4 mm | Fenster aus [DWG]; Glasposition [EST] |
| Glas-Tiefe unter Halteroberkante | 1,3 mm | [EST], nicht im STEP enthalten |
| Tasterhub | 0,25 mm | typisch für 3×4-mm-SMD-Taster, nicht spezifiziert |
| Betätigungskraft Taster | ≈ 1,6 N | typisch |
| SMA-Buchse: Gewinde 11,4 mm, Innensechskant 8,0 SW, Mutter 8 SW × 1,6 mm | | Datenblatt CSH-SGFB; andere Fabrikate weichen ab – **eigene Buchse messen** |
| Ausdehnung des FPC-Wi-Fi-Streifens auf dem Displayhalter | | [EST] aus Fotos |
| USB-C-Kabel-Umspritzung | bis 12,4 × 6,5 mm, Eckradius ≤ 1,5 | größere Stecker passen nicht |
| Werkstoffwerte PLA / PETG / ASA für den Vergleich | Bambu-Datenblätter (PLA Basic, PETG Basic, PETG HF, ASA), dazu ein Fremd-PLA | https://wiki.bambulab.com/filament-acc/abs-asa-pc/bambu_pla_basic_technical_data_sheet.pdf u. a. |
| Werkstoffwerte gedrucktes ASA | E = 1,8 GPa, zul. Dehnung 1,2 % (Z) / 2,0 % (XY) | Filament-abhängig |
| Schrumpf ASA | ≈ 0,4–0,7 % | im Slicer meist nicht kompensiert; Toleranzen darauf ausgelegt |
