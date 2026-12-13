# Gehäuse für das Heltec WiFi LoRa 32 V4

[← zurück zur Dokumentation](../README.md)

![Alle Varianten](bilder/uebersicht.jpg)

Ein Gehäuse zum Selberdrucken für das **Heltec WiFi LoRa 32 V4** (V4.2, V4.3, V4.3.1) mit Display. Es besteht aus Unterteil und Deckel und kommt ohne Kleber aus. Die Platine rastet ohne Werkzeug ein.

*Die Bilder sind gerenderte CAD-Modelle, keine Fotos.*

> **Stand:** Das Gehäuse wurde nach zwei Testdrucken überarbeitet, zuletzt am 13.12.2026 mit stärkeren Deckelclips. Die aktuelle Fassung ist am CAD-Modell geprüft (Passung, Kollisionen, Druckbarkeit), aber noch nicht als fertiges Teil getestet. Drucke zuerst die [Teststücke](#teststücke). Für andere Boards passt das Gehäuse nicht.

> **Schon gedruckt?** Bei Deckeln aus Dateien vor dem 13.12.2026 können die Clips abbrechen. Drucke dann nur den Deckel neu, die Unterteile sind unverändert und passen weiter.

## Übersicht

| | V1 Tisch, Antenne hinten | V2 Tisch, Antenne oben | V3 Wand |
|---|:---:|:---:|:---:|
| Bauform | schräge Front, Antenne hinten abgeknickt | schräge Front, Antenne steht hinter dem Deckel | gerade Front, hängt an zwei Schrauben |
| Außenmaße | 64,9 × 51,5 × 35,6 mm | 64,9 × 65,5 × 35,4 mm | 64,9 × 53,2 × 22,7 mm |
| Druckzeit auf zwei Platten | ca. 1 h 30 min | ca. 1 h 45 min | ca. 1 h 30 min |
| Filament auf zwei Platten | ca. 28 g | ca. 37 g | ca. 31 g |
| Alles auf einer Platte | ca. 4 h 15 min, 71 g | ca. 4 h 30 min, 80 g | ca. 4 h 10 min, 73 g |

Jede Variante gibt es in zwei Ausführungen:

- **A:** eine Antennenbuchse für 868 MHz. Das ist für wMBusScope die normale Wahl.
- **B:** zusätzlich eine zweite Buchse für eine externe WLAN-Antenne (2,4 GHz). **Die funktioniert nur, wenn du auf der Platine einen 0-Ω-Widerstand umlötest**, siehe [unten](#wlan-antenne-nur-mit-umbau). Ohne Umbau bleibt die zweite Buchse ohne Funktion.

Zeit und Filament gelten für einen X1 Carbon mit ASA und zweifarbigem Deckel, Farbwechsel eingerechnet. Auf einer Platte dauert es so viel länger, weil der Drucker in fast jeder Schicht die Farbe wechselt.

## Varianten und Downloads

**Empfohlen für Bambu Studio: [alle-versionen.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/alle-versionen.3mf)**

Das Projekt enthält alle Varianten auf acht benannten Platten. Du druckst zwei davon: dein Unterteil („Base …“) und den passenden Deckel („Lid …“).

| Variante | Platte Unterteil | Platte Deckel |
|---|---|---|
| V1 | Base V1-A oder V1-B | Lid for V1 and V2 |
| V2 | Base V2-A oder V2-B | Lid for V1 and V2 |
| V3 | Base V3-A oder V3-B, mit Bohrlehre | Lid for V3 |

Darunter stehen die Einzeldateien je Variante. Die Projekte mit „komplett“ im Namen haben Unterteil und zweifarbigen Deckel auf einer Platte, bei V3 auch die Bohrlehre. Damit startest du nur einen Druck, er dauert aber deutlich länger. Wer einen anderen Slicer nutzt, nimmt die STL-Dateien.

Alle Links laden die Datei direkt herunter.

### V1 – Tisch, Antenne hinten

<img src="bilder/V1-vorne.jpg" width="300" alt="V1 auf dem Tisch"> <img src="bilder/V1-hinten.jpg" width="300" alt="V1 von hinten">

Die Front ist zum Ablesen schräg, die Buchsen sitzen unten in der Rückwand. Die Antenne braucht ein Knickgelenk und wird nach oben geknickt. Zwischen Gelenk und Tisch bleiben nur etwa 1,5 mm.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [V1A-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V1A-komplett.3mf) | [V1B-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V1B-komplett.3mf) |
| Unterteil (STL) | [V1A-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V1A-unterteil.stl) | [V1B-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V1B-unterteil.stl) |
| Deckel einfarbig (STL) | [V1-V2-deckel.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V1-V2-deckel.stl) | ← derselbe |
| Deckel zweifarbig (STL) | [V1-V2-deckel-creme.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V1-V2-deckel-creme.stl) + [V1-V2-deckel-schwarz.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V1-V2-deckel-schwarz.stl) | ← derselbe |

### V2 – Tisch, Antenne oben

<img src="bilder/V2-vorne.jpg" width="300" alt="V2 auf dem Tisch"> <img src="bilder/V2-nah.jpg" width="300" alt="V2 Nahaufnahme">

Wie V1, aber hinten 14 mm tiefer. Die Buchsen stehen senkrecht auf einem Steg hinter dem Deckel, die Antenne steht gerade nach oben. Deckel und Platinenhalter sind dieselben wie bei V1.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [V2A-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V2A-komplett.3mf) | [V2B-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V2B-komplett.3mf) |
| Unterteil (STL) | [V2A-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V2A-unterteil.stl) | [V2B-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V2B-unterteil.stl) |
| Deckel | wie V1 | wie V1 |

### V3 – Wand

<img src="bilder/V3-wand.jpg" width="300" alt="V3 an der Wand"> <img src="bilder/V3-nah.jpg" width="300" alt="V3 Nahaufnahme">

Flach, mit gerader Front. Das Gehäuse hängt mit zwei Schlüssellöchern an Schrauben, die Antenne zeigt nach oben. Eine Bohrlehre zum Anzeichnen liegt bei. Der Deckel passt nicht auf V1 und V2.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [V3A-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V3A-komplett.3mf) | [V3B-komplett.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V3B-komplett.3mf) |
| Unterteil (STL) | [V3A-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3A-unterteil.stl) | [V3B-unterteil.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3B-unterteil.stl) |
| Deckel einfarbig (STL) | [V3-deckel.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3-deckel.stl) | ← derselbe |
| Deckel zweifarbig (STL) | [V3-deckel-creme.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3-deckel-creme.stl) + [V3-deckel-schwarz.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3-deckel-schwarz.stl) | ← derselbe |
| Bohrlehre (STL) | [V3-bohrlehre.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/V3-bohrlehre.stl) | ← dieselbe |

### Nur den Deckel

Zweifarbig als Bambu-Projekt: [V1-V2-deckel.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V1-V2-deckel.3mf) · [V3-deckel.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/V3-deckel.3mf)

## WLAN-Antenne nur mit Umbau

Ab Werk funkt der Heltec V4 über seine eingebaute WLAN-Antenne. Der kleine U.FL-Anschluss für eine externe WLAN-Antenne auf der Unterseite ist zwar bestückt, aber nicht angeschlossen. Welcher der beiden Wege aktiv ist, entscheidet ein winziger SMD-Widerstand mit 0 Ω:

| Platine | Umbau |
|---|---|
| V4.3 und V4.3.1 | den 0-Ω-Widerstand von **R43** auf **R44** umsetzen |
| V4.2 | **L1** entfernen und **L2** mit 0 Ω bestücken |

Die Lage der Bauteile steht in den [Schaltplänen von Heltec](https://resource.heltec.cn/download/WiFi_LoRa_32_V4/). Die Revision ist auf die Platine gedruckt.

- Ohne Umbau bringt eine externe WLAN-Antenne nichts, die Buchse der Ausführung B bleibt dann ohne Funktion.
- Nach dem Umbau ist die eingebaute Antenne abgeschaltet. Dann geht WLAN nur noch mit angeschlossener externer Antenne.
- Der Umbau ist Lötarbeit an sehr kleinen SMD-Teilen und geschieht auf eigenes Risiko.

Für den Empfang der Zähler ist der Umbau nicht nötig. Er lohnt sich nur, wenn das WLAN am Aufstellort schwach ist. Wie stark es ist, zeigt die Weboberfläche unter „Netzwerk“. Unter etwa −75 dBm wird die Verbindung oft unzuverlässig.

## Drucken mit Bambu Studio

Nach dem Öffnen eines Projekts:

1. **Drucker umstellen**, falls du keinen X1 Carbon hast. Die Projekte sind für X1C, 0,4-mm-Düse und Bambu ASA angelegt.
2. **Material umstellen**, falls du PETG oder PLA nimmst: in der Filamentliste beide Filamente auf dein Material ändern, siehe [Material](#material).
3. **Farben zuordnen:** Schwarz für Unterteil und Logo, Creme für den Deckel. In `alle-versionen` ist Filament 1 Schwarz und Filament 2 Creme, in allen anderen Projekten ist es umgekehrt.
4. **Support aus lassen** und slicen.

## Drucken mit STL-Dateien

Die Teile liegen schon richtig herum. Der Deckel wird mit der Sichtseite nach unten gedruckt. Bitte nicht drehen.

- **Einfarbig:** `V1-V2-deckel` und `V3-deckel` haben Logo und Schrift als Gravur.
- **Zweifarbig:** `V1-V2-deckel-creme` und `V1-V2-deckel-schwarz` zusammen importieren und als ein Objekt mit mehreren Teilen laden. Für V3 entsprechend `V3-deckel-creme` und `V3-deckel-schwarz`.
- **V3:** zusätzlich die Bohrlehre `V3-bohrlehre` drucken.

| Einstellung | Wert |
|---|---|
| Material | PETG oder ASA, PLA geht auch |
| Düse / Schichthöhe | 0,4 mm / 0,2 mm |
| Wände | 4 |
| Füllung | 25 % Gyroid |
| Wandgenerator | Arachne |
| Support | keiner |
| Rand (Brim) | 3 mm außen |
| Elefantenfuß-Ausgleich | 0,15 mm |

### Material

Empfohlen ist **PETG oder ASA**, PLA geht auch. Dateien und Druckeinstellungen bleiben gleich, nur das Filament wird umgestellt.

| Material | Geeignet für | Wird weich ab etwa |
|---|---|---|
| **PETG** | gute Wahl für die meisten, auch ohne geschlossenen Drucker | 70 °C |
| **ASA** | Sonne und Wärme, braucht einen geschlossenen Drucker | 100 °C |
| **PLA** | kühle Innenräume, am einfachsten zu drucken | 55 °C |

- **PLA nicht** ans sonnige Fenster, ins Auto oder neben die Heizung. Die Rasten können sich dort verziehen.
- **PLA ist steifer:** Der Deckel geht schwerer auf und zu. Öffne ihn langsam und nicht im kalten Zustand. Sehr sprödes PLA kann an den Rasten brechen.
- **Unterteil und Deckel aus demselben Material** drucken und im Deckel nie zwei Materialien mischen. PLA und PETG haften nicht aneinander.
- **Passung:** Die Maße sind auf ASA ausgelegt. PETG und PLA schrumpfen weniger, die Teile können etwas lockerer sitzen. Zum Ausprobieren eignen sich die [Teststücke](#teststücke) `test-deckel` und `test-platine`.

Die Eignung von PETG und PLA ist mit Datenblattwerten [berechnet](cad/VALIDATION.md), aber noch nicht am gedruckten Teil getestet.

### Teststücke

Kleine Ausschnitte der echten Teile. Damit merkst du früh, ob dein Drucker die Maße trifft.

| Datei | Prüft |
|---|---|
| [test-usb](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/test-usb.stl) | USB-Öffnung und Sitz der Platine, mit dem eigenen Kabel |
| [test-platine](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/test-platine.stl) | Einrasten der Platine |
| [test-deckel](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/test-deckel.stl) | Einrasten des Deckels |
| [test-tasten](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/test-tasten.stl) | Tasten |

## Was du sonst brauchst

- Heltec WiFi LoRa 32 V4 in der 868-MHz-Ausführung, **ohne eingelötete Stiftleisten**. Der Displayhalter bleibt montiert.
- Je Antenne eine **SMA-Einbaubuchse mit U.FL-Kabel**, etwa 100 mm lang, Gewinde mindestens 9,5 mm. Beispiel: TE/Linx CSH-SGFB-100-UFFR.
- Eine **Antenne für 868 MHz**, bei Ausführung B dazu eine **für 2,4 GHz**. Das Modell ist egal, solange Frequenz und Anschluss passen: **SMA-Stecker**, nicht RP-SMA. Viele WLAN-Antennen haben RP-SMA, also vor dem Kauf nachsehen. Für V1 muss die Antenne ein Knickgelenk haben.
- Für V3: zwei Schrauben Ø 3,5 bis 4 mm mit **Rund- oder Flachkopf Ø 7,5 bis 9 mm** und passende Dübel. Senkkopfschrauben gehen nicht.
- Für V1 und V2 empfohlen: vier selbstklebende Gummifüße Ø 8 mm.

Die Öffnungen für die Buchsen sind nach dem genannten Beispiel bemaßt. Andere Buchsen vorher nachmessen.

## Zusammenbau

![Antennenbuchsen](bilder/antennenbuchsen.jpg)

> Die Antenne immer anschließen, bevor das Board mit Strom versorgt wird.

### V1 und V3

1. **Buchse einsetzen:** von innen durch die Wand schieben, Sechskant in die Vertiefung. Außen Scheibe und Mutter aufsetzen und nur leicht anziehen (0,3 bis 0,45 Nm).
2. **Kabel anstecken:** LoRa an die U.FL-Buchse auf der Oberseite, WLAN an die auf der Unterseite.
3. **Platine einsetzen:** USB-Ende zur Öffnung, Vorderkante leicht schräg unter die beiden Haken schieben. Dann hinten herunterdrücken, bis beide Arme einrasten.
4. **Deckel** gerade aufsetzen und gleichmäßig andrücken, bis alle vier Rasten klicken.
5. **Antennen** aufschrauben. Bei V1 nach oben knicken, bei V3 gerade lassen.

### V2

Die Buchse samt Kabel **von unten** durch das Loch im Boden nach oben schieben und oben festschrauben. Das andere Kabelende durch den Durchgang in der Zwischenwand nach vorne zur Platine führen. Weiter wie oben ab Schritt 2.

### V3 an die Wand hängen

1. Bohrlehre waagerecht an die Wand halten, Kerbe nach oben. An den runden Schlitzenden die zwei Löcher anzeichnen (40 mm Abstand).
2. Bohren und dübeln.
3. Schrauben halb eindrehen und die Lehre mit den offenen Schlitzen von oben darüberhängen. Schrauben weiter eindrehen, bis die Köpfe die Lehre berühren. Lehre nach oben abziehen.
4. Gehäuse mit den großen Löchern über die Köpfe setzen und 8 mm nach unten schieben.

Zum Abnehmen 8 mm anheben und abziehen.

### Wieder öffnen

Einen stabilen Stift (höchstens 3 mm dick) durch das Loch im Boden stecken und den Deckel kräftig nach oben drücken. Er sitzt absichtlich fest.

## Tasten

Die Taste mit dem schwarzen Punkt ist die Funktionstaste (PRG), die andere ist Reset (RST). Das kleine Loch daneben zeigt die Status-LED.

## Grenzen

- **Kippgefahr bei V1 und V2:** Das Gehäuse ist leicht und lange Antennen kippen es schnell. Gummifüße oder ein Gewicht im Boden helfen.
- **USB-Stecker** dürfen höchstens etwa 12,4 mm breit und 6 mm dick sein.
- **Bei V1** bleiben zwischen Antennengelenk und Tisch nur etwa 1,5 mm. Dicke Gelenke können aufsetzen.
- **Kein Platz für einen Akku** und nicht für den Außenbereich gedacht, das Gehäuse ist nicht wasserdicht.
- **Nicht geprüft** sind Haltbarkeit, Tragkraft der Wandaufhängung und Einfluss auf den Empfang.
- **Deckel** von V3 und V1/V2 sind nicht austauschbar.

## Selbst anpassen

- STEP-Dateien liegen wegen ihrer Größe nicht im Repository. Du erzeugst sie aus dem Quelltext mit `src/exports.py`, wie in [cad/README.md](cad/README.md) beschrieben.
- [`cad/`](cad/): Quelltext des Modells, dazu [Prüfprotokoll](cad/VALIDATION.md) und [Quellen der Maße](cad/SOURCES.md)

## Lizenz

Druckdateien (`3mf/`, `stl/`), Bilder und diese Anleitung stehen unter [CC BY-SA 4.0](LICENSE) ([Kurzfassung](https://creativecommons.org/licenses/by-sa/4.0/deed.de)). Du darfst sie nutzen, drucken, verändern und weitergeben, auch gewerblich. Dafür gilt:

- **Namen nennen:** „Gehäuse für das Heltec V4 von Martin Teske (wMBusScope)“ mit Link auf <https://github.com/SleXx88/wMBusScope> und auf die Lizenz. Änderungen müssen als solche erkennbar sein.
- **Gleiche Lizenz:** Wer eine veränderte Fassung weitergibt, muss sie ebenfalls unter CC BY-SA 4.0 stellen.

Das gilt auch für STEP-, STL- und 3MF-Dateien, die du unverändert aus `cad/` erzeugst. Der Quelltext in `cad/` steht wie die Firmware unter [GPL-3.0-or-later](../../LICENSE).

Die Dateien kommen ohne Gewährleistung. Heltec ist an dem Gehäuse nicht beteiligt, der Name bezeichnet nur das passende Board.
