# Gehäuse für das Heltec WiFi LoRa 32 V4

[← zurück zur Dokumentation](../README.md)

![Alle Varianten](bilder/case-overview.jpg)

Ein Gehäuse zum Selberdrucken für das **Heltec WiFi LoRa 32 V4** (V4.2, V4.3, V4.3.1) mit Display. Es besteht aus Unterteil und Deckel und kommt ohne Kleber aus. Die Platine rastet ohne Werkzeug ein.

*Die Bilder sind gerenderte CAD-Modelle, keine Fotos.*

> **Stand:** Das Gehäuse wurde nach einem ersten Testdruck überarbeitet. Die aktuelle Fassung ist am CAD-Modell geprüft (Passung, Kollisionen, Druckbarkeit), aber noch nicht als fertiges Teil getestet. Drucke zuerst die [Teststücke](#teststücke). Für andere Boards passt das Gehäuse nicht.

## Übersicht

| | V1 Tisch, Antenne hinten | V2 Tisch, Antenne oben | V3 Wand |
|---|:---:|:---:|:---:|
| Bauform | schräge Front, Antenne hinten abgeknickt | schräge Front, Antenne steht hinter dem Deckel | gerade Front, hängt an zwei Schrauben |
| Außenmaße | 64,9 × 51,5 × 35,6 mm | 64,9 × 65,5 × 35,4 mm | 64,9 × 53,2 × 22,7 mm |
| Druckzeit (X1C) | ca. 4 h 10 min | ca. 4 h 30 min | ca. 4 h 05 min |
| Filament | ca. 71 g | ca. 80 g | ca. 73 g |

Jede Variante gibt es in zwei Ausführungen:

- **A:** eine Antennenbuchse für 868 MHz. Das ist für wMBusScope die normale Wahl.
- **B:** zusätzlich eine zweite Buchse für eine externe WLAN-Antenne (2,4 GHz). **Die funktioniert nur, wenn du auf der Platine einen 0-Ω-Widerstand umlötest**, siehe [unten](#wlan-antenne-nur-mit-umbau). Ohne Umbau bleibt die zweite Buchse ohne Funktion.

Zeit und Filament gelten für das ganze Projekt mit zweifarbigem Deckel, Farbwechsel eingerechnet.

## Varianten und Downloads

Die Links laden die Datei direkt herunter. Die **Bambu-Studio-Projekte** enthalten Unterteil und zweifarbigen Deckel fertig auf der Platte, bei V3 auch die Bohrlehre. Wer einen anderen Slicer nutzt, nimmt die **STL-Dateien**.

### V1 – Tisch, Antenne hinten

<img src="bilder/case-v1-desk-front.jpg" width="300" alt="V1 auf dem Tisch"> <img src="bilder/case-v1-desk-rear.jpg" width="300" alt="V1 von hinten">

Die Front ist zum Ablesen schräg, die Buchsen sitzen unten in der Rückwand. Die Antenne braucht ein Knickgelenk und wird nach oben geknickt. Zwischen Gelenk und Tisch bleiben nur etwa 1,5 mm.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [gehaeuse_V1_A.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V1_A.3mf) | [gehaeuse_V1_B.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V1_B.3mf) |
| Unterteil (STL) | [base_a_1sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_a_1sma.stl) | [base_b_2sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_b_2sma.stl) |
| Deckel einfarbig (STL) | [lid_mono.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_mono.stl) | ← derselbe |
| Deckel zweifarbig (STL) | [lid_base_color.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_base_color.stl) + [lid_accent_color.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_accent_color.stl) | ← derselbe |

### V2 – Tisch, Antenne oben

<img src="bilder/case-v2-desk-top-antenna.jpg" width="300" alt="V2 auf dem Tisch"> <img src="bilder/case-v2-closeup.jpg" width="300" alt="V2 Nahaufnahme">

Wie V1, aber hinten 14 mm tiefer. Die Buchsen stehen senkrecht auf einem Steg hinter dem Deckel, die Antenne steht gerade nach oben. Deckel und Platinenhalter sind dieselben wie bei V1.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [gehaeuse_V2_A.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V2_A.3mf) | [gehaeuse_V2_B.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V2_B.3mf) |
| Unterteil (STL) | [base_a_top_1sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_a_top_1sma.stl) | [base_b_top_2sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_b_top_2sma.stl) |
| Deckel | wie V1 | wie V1 |

### V3 – Wand

<img src="bilder/case-v3-wall.jpg" width="300" alt="V3 an der Wand"> <img src="bilder/case-v3-closeup.jpg" width="300" alt="V3 Nahaufnahme">

Flach, mit gerader Front. Das Gehäuse hängt mit zwei Schlüssellöchern an Schrauben, die Antenne zeigt nach oben. Eine Bohrlehre zum Anzeichnen liegt bei. Der Deckel passt nicht auf V1 und V2.

| | A (868 MHz) | B (868 MHz + WLAN) |
|---|---|---|
| Bambu Studio | [gehaeuse_V3_A.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V3_A.3mf) | [gehaeuse_V3_B.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/gehaeuse_V3_B.3mf) |
| Unterteil (STL) | [base_a_wall_1sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_a_wall_1sma.stl) | [base_b_wall_2sma.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/base_b_wall_2sma.stl) |
| Deckel einfarbig (STL) | [lid_wall_mono.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_wall_mono.stl) | ← derselbe |
| Deckel zweifarbig (STL) | [lid_wall_base_color.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_wall_base_color.stl) + [lid_wall_accent_color.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/lid_wall_accent_color.stl) | ← derselbe |
| Bohrlehre (STL) | [wall_template.stl](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/wall_template.stl) | ← dieselbe |

### Nur den Deckel

Zweifarbig als Bambu-Projekt: [deckel_V1_V2.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/deckel_V1_V2.3mf) · [deckel_V3.3mf](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/3mf/deckel_V3.3mf)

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
2. **Filamente zuordnen:** Filament 1 ist die Deckelfarbe (Creme), Filament 2 ist Schwarz für Unterteil und Logo. Voreingestellt ist ASA. Für PETG oder PLA bei beiden das passende Filamentprofil wählen, siehe [Material](#material).
3. **Support aus lassen** und slicen.

## Drucken mit STL-Dateien

Die Teile liegen schon richtig herum. Der Deckel wird mit der Sichtseite nach unten gedruckt. Bitte nicht drehen.

- **Einfarbig:** `lid_mono` und `lid_wall_mono` haben Logo und Schrift als Gravur.
- **Zweifarbig:** `lid_base_color` und `lid_accent_color` zusammen importieren und als ein Objekt mit mehreren Teilen laden. Für V3 entsprechend `lid_wall_base_color` und `lid_wall_accent_color`.
- **V3:** zusätzlich die Bohrlehre `wall_template` drucken.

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

Empfohlen ist **PETG oder ASA**, PLA geht auch.

- **PETG:** lässt sich einfach drucken, verzieht sich kaum und ist zäh genug für die Rastnasen.
- **ASA:** verträgt am meisten Wärme und Sonne. Es verzieht sich leichter, deshalb mit Brim und geschlossenem Bauraum drucken.
- **PLA:** reicht für einen normalen Platz im Zimmer. Es wird ab etwa 55 °C weich und ist spröder, also nicht in die Sonne oder an die Heizung stellen und den Deckel vorsichtig öffnen.

Die Passungen sind mit den Werten von ASA berechnet. PETG und PLA schrumpfen weniger, die Teile können deshalb etwas lockerer sitzen. Ob es passt, zeigen die Teststücke.

### Teststücke

Kleine Ausschnitte der echten Teile. Damit merkst du früh, ob dein Drucker die Maße trifft.

| Datei | Prüft |
|---|---|
| [coupon_usb_end](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/coupon_usb_end.stl) | USB-Öffnung und Sitz der Platine, mit dem eigenen Kabel |
| [coupon_pcb_snap](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/coupon_pcb_snap.stl) | Einrasten der Platine |
| [coupon_lid_latch](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/coupon_lid_latch.stl) | Einrasten des Deckels |
| [coupon_buttons](https://github.com/SleXx88/wMBusScope/raw/main/docs/gehaeuse/stl/teststuecke/coupon_buttons.stl) | Tasten |

## Was du sonst brauchst

- Heltec WiFi LoRa 32 V4 in der 868-MHz-Ausführung, **ohne eingelötete Stiftleisten**. Der Displayhalter bleibt montiert.
- Je Antenne eine **SMA-Einbaubuchse mit U.FL-Kabel**, etwa 100 mm lang, Gewinde mindestens 9,5 mm. Beispiel: TE/Linx CSH-SGFB-100-UFFR.
- Eine **Antenne für 868 MHz**, bei Ausführung B dazu eine **für 2,4 GHz**. Das Modell ist egal, solange Frequenz und Anschluss passen: **SMA-Stecker**, nicht RP-SMA. Viele WLAN-Antennen haben RP-SMA, also vor dem Kauf nachsehen. Für V1 muss die Antenne ein Knickgelenk haben.
- Für V3: zwei Schrauben Ø 3,5 bis 4 mm mit **Rund- oder Flachkopf Ø 7,5 bis 9 mm** und passende Dübel. Senkkopfschrauben gehen nicht.
- Für V1 und V2 empfohlen: vier selbstklebende Gummifüße Ø 8 mm.

Die Öffnungen für die Buchsen sind nach dem genannten Beispiel bemaßt. Andere Buchsen vorher nachmessen.

## Zusammenbau

![Antennenbuchsen](bilder/case-sma-jacks.jpg)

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

Einen dünnen Stift durch das Loch im Boden stecken und den Deckel nach oben drücken.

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
