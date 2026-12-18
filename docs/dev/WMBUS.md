# Wireless M-Bus – umgesetzte Fakten und Quellen

Recherchestand: 2026-12-01, ergänzt bis 2026-12-05. Bei den Quellen steht der jeweils geprüfte Commit.
EN 13757-4 selbst ist kostenpflichtig und wurde nicht eingesehen. Die Werte
stammen aus übereinstimmenden Implementierungen; Abweichungen sind markiert.

Quellen:

| Kürzel | Repository | Commit / Version |
|---|---|---|
| SZ | SzczepanLeon/esphome-components | `76dda80` |
| KU | Kustonium/esphome-wmbus-bridge-rawonly | `1e3aacd` |
| WM | wmbusmeters | `1198e37` (Frames, CRC, Header), `f502bf0fca` (Gerätekatalog, Referenztelegramme) |
| KU2 | Kustonium/esphome-wmbus-bridge-rawonly | `e5d4d84` (CC1101) |
| SZ2 | SzczepanLeon/esphome-components | `2197330` (CC1101, nur zum Vergleich) |
| TI | Texas Instruments | CC1101-Datenblatt SWRS061I, Errata SWRZ020E, Application Note AN067 (SWRA234) |
| RL | RadioLib | 8.0.0 (Befehle und Register des SX1262, gegengeprüft mit dem Semtech-Datenblatt) |

Aus diesen Projekten stammen nur Werte und Erkenntnisse, kein Code (siehe DECISIONS D1 und D21).

## Funkprofile (SX1276, FXOSC 32 MHz)

| Profil | Frequenz | Bitrate | Fdev | RxBw/AfcBw | Sync | Kodierung | Status |
|---|---|---|---|---|---|---|---|
| C1+T1 | 868,95 MHz | 100 kbps | 50 kHz (KU: 45 kHz für reines C1) | 0x09/0x10 (SZ), 0x02/0x02 (KU) | 0x54 0x3D | C: NRZ; T: 3-aus-6 | umgesetzt, im Alltag in Betrieb |
| S1 | 868,30 MHz | 32,768 kbps | 50 kHz | 0x02/0x02 (KU) | 0x54 0x76 0x96 | Manchester (Software) | nicht umgesetzt (nur KU als Quelle) |

Gemeinsame Einstellungen:

* Paketmodus fixed mit PayloadLength 0, also unlimited
* keine Hardware-CRC, kein DC-free
* PreambleDetect an (0xAA)
* RxConfig 0x1E (AFC, AGC, Trigger auf PreambleDetect)
* RssiConfig 0x07
* AfcFei 0x01, dazu AfcClear vor jedem Warten auf eine Präambel (eigene Ergänzung seit 1.0.0-beta.6, D54; über 5 h
  gleich guter Empfang wie ohne, TEST_REPORT 2026-12-09)

Die RxBw-Werte von SZ und KU weichen voneinander ab. Beide sind als Profil
wählbar: C1T1 (KU, Standard) und C1T1_WIDE (SZ). Gemessen am T3 über 5 Stunden
(TEST_REPORT 2026-12-09): Bei starken Signalen (besser als −80 dBm) empfängt
C1T1_WIDE deutlich mehr (92 statt 71 %), bei schwächeren viel weniger (37 statt
72 %), bei T1 weniger (69 statt 81 %). Insgesamt bleibt C1T1 der Standard. Beim
SX1262 haben breitere Filter 6 bis 8 % verloren (04.12.), beim CC1101 mit
Frequenzausgleich C1T1_WIDE 8,6 Prozentpunkte. Die Hilfe der Weboberfläche gibt
dazu Empfehlungen je Chip.

## CC1101 (Quarz 26 MHz)

Grundlage sind die Registerwerte von TI für den T-Mode („Radio Link B“, AN067 Anhang D). SZ2 und KU2 verwenden
dieselben Werte. Abweichungen:

| Register | AN067 | hier | Grund |
|---|---|---|---|
| IOCFG2, IOCFG0 | 0x06, 0x00 | 0x00, 0x00 | beide GDO-Leitungen melden den FIFO-Füllstand, eine davon genügt |
| FIFOTHR | 0x07 | 0x00, beim Lesen höher | Länge schon nach 4 Byte auswerten (Ablauf aus AN067 9.3) |
| PKTCTRL1 | 0x04 | 0x00 | keine angehängten Statusbytes |
| PKTCTRL0 | 0x00 | 0x02, am Ende 0x00 | unbegrenzte Länge, bis weniger als 256 Byte fehlen (AN067 7.4) |
| MDMCFG2 | 0x05 | 0x06 | Sync-Wort muss vollständig stimmen (SZ2, KU2) |
| MDMCFG4 | 0x5C (325 kHz) | C1T1: 0x7C (232 kHz), C1T1_WIDE: 0x5C | KU2 hat mit 232 kHz besser empfangen |

Der Empfänger ist nach TI auf 103 statt 100 kBaud und 38 kHz Hub eingestellt. So verträgt er die Abweichungen der
Sender im T-Mode am besten.

Getestet ist seit 1.0.0-beta.6 ein Modul an einem ESP32 (TEST_REPORT, 09.12.2026). Es lag rund 76 kHz neben der
Sollfrequenz. Der Chip gleicht selbst nur ein Viertel der Filterbreite aus, im Profil `C1T1` also etwa 58 kHz. Deshalb lernt
der Treiber die Abweichung des Moduls aus Telegrammen mit gültiger CRC (`FSCTRL0` + `FREQEST`, Median der letzten 9) und
stellt `FSCTRL0` darauf ein (D55). Im Test brachte das im Profil `C1T1` rund 10 Prozentpunkte mehr Telegramme, im breiten
Profil nichts. Nach einem Neustart lernt er neu, meist reichen dafür wenige Minuten.

## Moduserkennung nach dem Sync-Wort 0x543D
| Erste Bytes | Modus | Rohlänge (ab dem ersten Byte nach Sync) |
|---|---|---|
| `54 CD` | C1 Frame A | 2 + rawLengthFrameA(L), L = Byte 2 |
| `54 3D` | C1 Frame B | 2 + L + 1 |
| sonst | T1 (3-aus-6) | encoded3of6Len(rawLengthFrameA(L)), L = erstes dekodiertes Byte |

Seit 0.9.12 wird das Frame-Typ-Byte nach `54` mit höchstens einem Bitfehler angenommen (`CD` und `3D`
unterscheiden sich in 4 Bit, die Zuordnung bleibt eindeutig). Das Byte gehört zu keinem CRC-Block; gültig ist
ein Frame weiterhin nur mit korrekten Block-CRCs. Begründung und Messung: DECISIONS D26, TEST_REPORT 0.9.12.

## CRC
Algorithmus:

* Polynom 0x3D65, MSB-first, Startwert 0x0000, Ergebnis invertiert
* Im Frame big-endian abgelegt
* Prüfwert für „123456789“: 0xC2B7

Blockaufbau:

| Frame | Aufbau |
|---|---|
| A | Block 1 mit 10 Bytes + CRC, dann Blöcke zu 16 Bytes + CRC, Restblock + CRC |
| B, Gesamtlänge ≤ 128 | eine CRC über alle Bytes außer den letzten beiden |
| B, Gesamtlänge > 128 | CRC über die Bytes 0–125 (abgelegt bei 126/127), Block 3 ab Byte 128 mit eigener CRC |

## Header
DLL-Header:

```
L C M(2, LE) ID(4, BCD LE) VER TYPE
```

* Die ID-Zeichenkette sind die ID-Bytes in umgekehrter Reihenfolge.
* Erwartete Werte für den eigenen Zähler laut Typenschild: Hersteller QDS =
  0x4493, auf dem Funkweg `93 44`; ID `12345678` = `78 56 34 12`. Durch den
  Empfang am 01.12.2026 bestätigt (docs/dev/ANALYSIS.md).
* Gültige C-Felder laut WM: 0x44 und 0x46.

CI-Werte:

| CI | Bedeutung |
|---|---|
| 0x78 | kein TPL-Header |
| 0x7A | kurzer TPL-Header: ACC STS CFG(2, LE) |
| 0x72 | langer TPL-Header: ID M VER TYPE ACC STS CFG |
| 0x8C | ELL I (2 Bytes) |
| 0x8D | ELL II (8 Bytes; mit SN, Nutzdaten ggf. verschlüsselt) |
| 0x8E | ELL III (10 Bytes) |
| 0x8F | ELL IV (16 Bytes) |

Security Mode aus dem CFG-Feld:

* Mode = `(cfg >> 8) & 0x1F`
* Bei Mode 5 und 7 gilt N (Anzahl verschlüsselter Blöcke) = `(cfg >> 4) & 0x0F`
* Bekannte Modes: 0 keine, 5 AES-CBC mit IV, 7 AES-CBC ohne IV, 8 CTR/CMAC, 10 CCM

Ist ein Frame verschlüsselt und kein Schlüssel vorhanden, lautet der
Decoderstatus `key_required`. Eine Schlüsselsuche findet nicht statt.

Mode 7 (OMS Security Profile B, D73): Hinter CFG steht ein weiteres Byte
(CFG-Erweiterung), Bits 5..4 wählen die Schlüsselableitung, 1 = AES-CMAC.
Die Nutzdaten beginnen also ein Byte später als bei Mode 5. Den
Nachrichtenzähler liefert der AFL-Block davor (CI 0x90, AFL.L, FCL(2), MCL
wenn FCL Bit 13, KI(2) wenn Bit 9, MCR(4) wenn Bit 11, MAC wenn Bit 10 mit
Länge aus MCL Bits 3..0, ML(2) wenn Bit 12). Telegrammschlüssel:
`Kenc = CMAC(Schlüssel, 00 || MCR || ID || 07 × 7)`, `Kmac` ebenso mit 01.
ID ist die aus dem langen Transportkopf, sonst die aus dem Link Layer, je
4 Byte wie auf dem Funkweg. Der MAC geht über `MCL || MCR || [ML] || TPL-CI
bis Telegrammende` und wird mit Kmac geprüft (CMAC-Typen 3 bis 7, GMAC nicht).
Danach AES-128-CBC mit IV 0 über N Blöcke, Prüfung auf `2F 2F`. Stimmt der
MAC nicht, bleibt das Telegramm unverändert. Beispiel mit Schlüssel: Test
`xeeny` in wmbusmeters (aus der XEE-Dokumentation), in `test_catalog`.

ELL mit Sitzungsnummer (CI 0x8D/0x8F): Die oberen 3 Bit der Sitzungsnummer
(ENC) geben das Verfahren an, 1 = AES-128-CTR. Verschlüsselt sind Payload-CRC
und Nutzdaten. Zählerblock: M (2) A (6) CC (ohne die Bits 0x10 und 0x02)
SN (4) FN (2, 0) BC (1, 0), hochgezählt als große Zahl. Ob der Schlüssel
stimmt, zeigt die Payload-CRC (EN 13757-4, über die Bytes nach der CRC). Bei
falschem Schlüssel stellt wMBusScope die Originalbytes wieder her. Kamstrup
(Multical 21, flowIQ, Multical 403/603) nutzt dieses Verfahren im C1-Modus.

Kompakte Telegramme (CI 0x79, 0x7B, 0x73: Formatsignatur und Daten ohne
DIF/VIF) wertet wMBusScope noch nicht aus.

Funkaufsätze: Sitzt ein Zähler hinter einem Funkmodul (Gerätetyp 0x37, bei
GWF und Diehl auch 0x0E), trägt der Link-Layer-Kopf die Kennung des Moduls.
Die Kennung des Zählers steht im langen Transportkopf (CI 0x72). Wie
wmbusmeters (`pickMeterDriver`) nimmt wMBusScope für Modell, Geräteklasse und
Statusflags die Link-Layer-Kennung, wenn sie im Katalog steht, sonst die aus
dem Transportkopf. Adresse, Zählerfilter und Entschlüsselung bleiben bei den
Link-Layer-Feldern (der IV für Mode 5 kommt beim langen Kopf ohnehin aus dem
Transportkopf).

Herstellerkennung mit gesetztem Bit 15: wmbusmeters blendet das Bit aus
(einige Geräte senden den ersten Buchstaben „klein“, z. B. Sanxing als KPL mit
0xAE0C). wMBusScope macht das seit 1.0.0-beta.2 genauso. Im Telegramm und in
`manufacturer_code` bleibt das Feld unverändert.

Werte mit einer einzelnen kombinierbaren VIFE, die die Bedeutung nicht
ändert, zählen als normaler Wert: 0x00 („kein Fehler“, ABB B23), 0x3A
(unkorrigierter Zählerstand) und 0x3E (Wert im Normzustand, beides bei
Gaszählern).

Sanxing S34U28 (KPL 01 02) setzt nach der Mode-5-Entschlüsselung statt
`2F 2F` fest `60 9B` an den Anfang; wie in wmbusmeters bestätigt dann das
`2F 2F` am Telegrammende den Schlüssel.

## QUNDIS
wmbusmeters führt QDS-Wasserzähler als `qwaterv2` (`driver_qwater.cc` gilt als
veraltet und nennt S1). Ob Version und Typ des eigenen Zählers dort erfasst
sind, ist ungeprüft. Den tatsächlichen Funkmodus muss der Empfang zeigen.

## Decoder und Geräteerkennung (ab 0.9.0)

Welche Hersteller, Geräte und Formate wMBusScope erkennt und dekodiert, steht
in [COMPATIBILITY.md](../COMPATIBILITY.md) (erzeugt aus `tools/gen_catalog.py`).
Architektur und Quellen: [D21](DECISIONS.md), Schlüssel: [D22](DECISIONS.md).

* Medium 0x31 ist ein Kommunikationsgerät, 0x36/0x37 sind Funkkonverter
  (System-/Zählerseite). Bis 0.8.0 waren 0x31 und 0x37 falsch benannt.
* Techem nutzt eigene Mediumcodes: 0x62 Warmwasser, 0x72 Kaltwasser,
  0x80 Heizkostenverteiler, 0x43/0xC3 Wärme, 0xF0 Rauchwarnmelder.
* QUNDIS-Kurztelegramm: Byte 9 des Blocks ist der VIF der Werte (0x13 Liter,
  0x05/0x06 Energie 0,1/1 kWh, 0x0D/0x0E 0,1/1 MJ, 0x6E HKV-Einheiten).
