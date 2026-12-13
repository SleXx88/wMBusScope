# Validierung

Stand: 2026-12-11. Alle Prüfungen unten wurden **tatsächlich ausgeführt** – am CAD-Modell, per
Rechnung oder im Slicer. **Es wurde nichts gedruckt und nichts physisch getestet.** Festigkeit,
Dauerhaltbarkeit der Federn und Bruchsicherheit sind damit **nicht nachgewiesen**.

Werkzeuge: text-to-cad `cad` 0.11.25 (build123d 0.13.0, OCP 8.0.1, exakte B-Rep-Booleans),
trimesh, Bambu Studio 2.05.00.66 (CLI).

## 1. Geometrie und Netze

| Prüfung | Ergebnis |
|---|---|
| Alle STL wasserdicht, Normalen konsistent (`trimesh`) | ✅ base_a, base_b, lid_mono, lid_base_color, lid_accent_color, 4 Coupons |
| Körperanzahl | ✅ Unterteile, Deckel, Deckel-Grundfarbe: je 1 Körper · Akzent: 20 getrennte Inlay-Inseln (gewollt) · Rast-Coupon: 3 Körper |
| Farbvolumen überlappungsfrei | ✅ `lid_base_color ∩ lid_accent_color` = 0 mm³; Volumen V1/V2 5614 + 94 mm³, V3 5603 + 94 mm³ (nachgemessen 13.12.2026) |
| Druckorientierung | ✅ alle Teile stehen bei z = 0; Deckel V1/V2 60,6 × 53,5 × 19,1 mm, Unterteil V1 64,9 × 51,5 × 35,6 mm (nachgemessen 13.12.2026) |
| Registrierung der Farbvolumen in der 3MF | ✅ Bambu-Teileversätze = BBox-Mitten der STL (Akzent liegt exakt in der Grundfarbe) |
| Nachprüfung aller 17 STL (12.12.2026, eigenes Skript) | ✅ 15 Dateien geschlossen. ⚠️ `base_a_top_1sma` und `base_b_top_2sma` (V2) haben je 2 entartete Dreiecke an der oberen Außenkante (x −4,4 / 60,5, y 24,2, z 34,4) und dadurch 4 offene Kanten von 0,06 mm. Slicer reparieren das selbst, beim nächsten Export beheben. Die fünf in der 9. Runde geänderten Dateien (Deckel und `coupon_lid_latch`) sind geschlossen, die übrigen zwölf bytegleich (13.12.2026) |

**Änderungen nach Durchsicht durch den Nutzer (2. Runde):**
- Der Block unter der Antennennase (Einsteckanschlag) hätte den LoRa-Pigtail geknickt, und die LoRa-Buchse saß im Eckradius. Der Block ist entfernt. Den Einsteckanschlag übernimmt jetzt eine Schulter an der Platinenstufe, nur vorne. Die Buchse sitzt bei x = 47,5, die Mutter außerhalb des Radius.
- Logo und Schriftzug liegen jetzt im hinteren, höheren Deckelbereich. Die Wände sind dafür um 4,2 mm nach hinten verschoben (Platine relativ dazu nach vorne). Hinter der Platine ist so Platz zum Einschieben der Buchsen und für die Pigtails. Die Außenmaße bleiben gleich.
- Die Tasten haben jetzt runde Köpfe. Die Beschriftung lautet FN/RST und steht 1 mm vom Schlitz entfernt.
- Die Einzelteil-STEPs werden jetzt in Drucklage exportiert. Vorher lagen sie in Einbaulage, und ein Slicer legte den Deckel dann auf die Innenseite.

**3. Runde (gesichert vorher unter `versions/v2_2026-12-11_logo-oben_runde-tasten/`):**
- SMA-Buchsen symmetrisch zur Gehäusemitte: x 12,65 / 43,45 (Abstand ±15,4 mm).
- Farben: Unterteil schwarz, Deckel cremeweiß, Logo/Schrift schwarz. In den Projekten liegt das Unterteil auf Filament 2 (schwarz), also zwei Spulen.
- Tasten-Anschlagleisten entfernt.
- PCB-Schnapparme: seitliche Fußstege (in Runde 4 durch die Rückenrippe ersetzt).

**9. Runde (nach Rückmeldung vom gedruckten Deckel, 13.12.2026):** Die Deckelclips brachen schon bei geringer Last, und der Deckel saß locker. Das Foto zeigt zwei Clips, beide glatt an einer Schichtlinie gebrochen, genau am Ende der Rippe. Ursache: Die kurze, steile Rippe endete schlagartig auf einem nur 1,0 mm dicken Arm, dort sammelte sich die ganze Biegung.
- Arm konisch, 1,6 mm am Haken und 2,0 mm am Fuß (vorher 1,0 mm).
- Rippe 12 mm hoch statt 7,5 mm und 2,4 mm dick statt 1,6 mm. Sie ist flacher und läuft auf null aus, damit kein Steifigkeitssprung entsteht.
- Haken greift 0,50 mm statt 0,40 mm, die Vorspannung nach unten ist 0,15 mm statt 0,05 mm.
- **Nur der Deckel ist geändert.** Die Unterteile sind gleich geblieben, schon gedruckte passen weiter.

**8. Runde:** Wandvariante „v3“ ohne Ableseschräge, mit Schlüssellöchern und Bohr- und Einstelllehre, siehe Abschnitt 6c.

**7. Runde:** Zweite Tischvariante „Antenne oben“ mit senkrechten SMA-Buchsen auf einem Steg hinter dem Deckel, siehe Abschnitt 6b.

**6. Runde (nach dem ersten Testdruck, Stand davor als Git-Tag `v1-erstdruck`):**
- Die USB-C-Öffnung war unten zu groß: Durch sie sah man die Platinenkante und die Bauteile unter der Platine. Die Unterkante liegt jetzt 0,15 mm unter der Platinenunterseite statt 0,65 mm, die Oberkante bleibt. Die Öffnung ist dadurch 13 × 6,5 mm groß. Es passen Stecker bis etwa 6,0 mm Dicke; geprüft wird mit 12,4 × 5,6 mm.
- Die Schrift FN/RST war zu fein für einen sauberen Druck und ist entfallen. Stattdessen sitzt ein Farbpunkt (Ø 2,4 mm) mitten auf dem FN-Tastenkopf. RST bleibt ohne Markierung.
- Logo und Schriftzug sind getrennt und größer: Das Symbol (15 → 16 mm) steht über dem Display, der Schriftzug (Höhe 4,5 → 5,5 mm, Breite 41,7 mm) unter dem Display, beide mittig zum Display. So wird auch der vorher leere vordere Deckelbereich genutzt.

**5. Runde:** Die Rippen reichen jetzt bis etwa zur Mitte der Clips, auch an den 4 Deckel-Rastarmen. Damit über der Rippe weiterhin 8 bzw. 11 mm frei federn, sind die Clips länger: Deckelarme 10 → 15,5 mm, Platinen-Schnapparme 15 → 20 mm. **Das Gehäuse ist dadurch 5,5 mm höher: 35,6 statt 30,1 mm.** Die Grundfläche bleibt gleich, und die Platine sitzt 5,5 mm höher. Die hinteren Deckelarme haben jetzt dieselbe freie Länge wie die vorderen (vorher 10 mm ohne Rippe), deshalb sind sie steifer: Der Deckel braucht rechnerisch ≈ 12 N zum Aufdrücken und ≈ 21 N zum Lösen (vorher 9 / 16 N).

**4. Runde (Git-Commit `74613ce` vorher):** Die Seitenstege am Fuß der PCB-Schnapparme sind durch eine Rippe auf der großen Rückseite des Arms ersetzt (nach Skizze des Nutzers). Die Rippe ist ein Dreieck, 4 mm am Arm hoch, 3 mm tief und 1,6 mm dick; sie steht auf der von der Platine abgewandten Seite und läuft in den Sockel. Der Arm ist dafür auf 15 mm verlängert. Über der Rippe federn wie bisher 11 mm frei, Dehnung 0,97 % und Kräfte bleiben unverändert. Die Rippe stützt die Wurzel gegen das Abbrechen nach hinten und verlegt die Biegung weg von der Sockelkante.

**Gefundener und behobener Fehler:** Der erste Deckel schnitt das Logo nicht aus dem
Grundkörper aus (Subtraktion mit einem losen Compound überlappender Körper bewirkte nichts) –
beide Farbvolumen überlappten um 34,8 mm³. Jetzt werden die Einlagen vor dem Schnitt
vereinigt (`inlay_union`).

## 2. Kollisionen (`checks/collisions.py`)

Baugruppe Variante B (Obermenge von A) mit dem **originalen Heltec-STEP V4.3.1** (295 Körper,
ohne die lose gelieferten Stiftleisten) + Displayhalter, OLED, FPC-Antenne, 2 SMA-Buchsen mit
Scheibe/Mutter, USB-C-Stecker 12,4 × 5,6 mm (seit Runde 6, vorher 6,5). Exakte Schnittvolumen:

| Paar | Ergebnis |
|---|---|
| Unterteil ↔ Platine (alle Bauteile) | ✅ 0 Überschneidungen |
| Deckel ↔ Platine, Displayhalter, OLED, FPC | ✅ 0 · Abstand Deckel–Halter **0,20 mm** · Deckel–FPC-Antenne **0,80 mm** |
| Unterteil ↔ Deckel | ℹ️ 2,07 mm³ – die gewollte Vorspannung der 4 Rastarme (0,15 mm, Sollwert 2,10 mm³) |
| USB-C-Stecker ↔ Gehäuse | ✅ 0 · kleinster Abstand 0,25 mm |
| SMA-Buchsen/Mutter/Scheibe ↔ Gehäuse | ✅ 0 |
| SMA ↔ Platine | ✅ 0 |
| Akzent ↔ Grundfarbe | ✅ 0 |

**Gefundene und behobene Fehler:**

| Fehler | Ursache | Behebung |
|---|---|---|
| USB-Stecker kollidierte (8,4 mm³) | Langloch mit R 3,3 passt nicht zu eckigen Steckern | abgerundetes Rechteck 13 × 7, R 1,8 |
| SMA kollidierte (2 × 21 mm³) | Prüfmodell-Flansch 4 statt 2 mm | Flansch korrigiert; Sechskanttasche auf 8,4 SW wegen ASA-Schwund |

## 3. Funktion und Bewegung (`checks/function.py`)

| Prüfung | Soll | Ist |
|---|---|---|
| FN-Stößel → Taster in Ruhe | 0,30 | ✅ 0,300 mm |
| RST-Stößel → Taster in Ruhe | 0,30 | ✅ 0,300 mm |
| Schaltpunkt / harter Anschlag | – | Taster schließt nach 0,55 mm, Anschlag bei 0,65 mm (0,10 mm Überhub auf den Taster) |
| LED-Röhre über LED3 | 0,30 | ✅ 0,300 mm |
| Lade-LED LED2 außerhalb der Lichtbohrung | > 0,3 | ✅ 0,59 mm (Röhrenwand deckt sie ab) |
| Deckel aufsetzen, senkrecht, 2 → 0 mm | nur Rastarme berühren | ✅ Kontakt nur an X = 16, 24, 35, 44 (die 4 Arme), ab 1 mm über Endlage |
| Deckel um sein volles Spiel verschoben (0,14 mm, 8 Richtungen, V1/V2/V3, `checks/lid_fit.py`) | alle 4 Haken halten, sonst keine Berührung | ✅ alle halten; nur ganz nach vorne verschoben haben die hinteren Haken bei V1/V2 bis 0,03 mm Luft nach oben |
| Platine senkrecht absenken | – | berührt Haken **und** Schnapparme → senkrecht nicht montierbar (erwartet, starre Haken) |
| Platine einschwenken um die Vorderkante | Haken frei, nur Schnapparme | ✅ bei 4,5°, 3°, 1,5°, 0,5°: vorne 0 mm³, hinten nur X = 4 / 31 · ⚠️ bei 6° streift die Vorderkante den Haken (0,014 mm³) → **Einschwenkwinkel ≤ 5°** |

| SMA-Buchse von innen einschieben (vor der Platine) | Weg frei | ✅ LoRa x 43,45 und Wi-Fi x 12,65 (symmetrisch zur Gehäusemitte x 28,05): Buchse ohne Mutter/Scheibe in 13 Schritten über 12,4 mm zurückgezogen, bis das Gewinde ganz innen ist – 0 mm³ Überschneidung mit dem Unterteil. Gegenprobe: dieselbe Prüfung bei x = 4 (vor dem Schnapparm-Sockel) meldet 175–235 mm³ |

Geprüft wurden diskrete Stellungen, nicht die kontinuierliche Bahn dazwischen.

## 4. Mechanik (`checks/mechanics.py`)

Biegebalken (Einspannung starr, Last an der Spitze), gedrucktes ASA E = 1,8 GPa,
zulässige Dehnung 1,2 % quer zu den Schichten (Z), 1,0 % für oft betätigte Federn in der
Schichtebene; Reibung µ = 0,3.

| Feder | t × b × L [mm] | Weg | Dehnung | zul. | Lage | Spitzenkraft | Fügen / Lösen je Arm | OK |
|---|---|---|---|---|---|---|---|---|
| PCB-Schnapparm hinten (2×), frei über der Rückenrippe | 1,2 × 6 × 11 (20 gesamt, Rippe 9) | 0,65 | 0,97 % | 1,2 % | Z | 2,3 N | 2,9 N / – (90°, von Hand lösen) | ✅ |
| Deckelarm vorne und hinten (4×), konisch mit Rippe | 1,6–2,0 × 7 × 15,5 (Rippe 12) | 0,50 | 0,77 % | 1,2 % | Z | 6,5 N | 6,9 N / 12,0 N | ✅ |
| Tastensteg, Taster durchgedrückt (2×) | 1,4 × 3,6 × 14,0 | 0,55 | 0,59 % | 1,0 % | XY | 0,89 N | – | ✅ |

- **Deckel gesamt:** Balkenrechnung ≈ 27 N zum Aufdrücken, ≈ 48 N zum Lösen. Die FEM (unten) ist nachgiebiger und ergibt ≈ 19 N und ≈ 33 N. Das Unterteil ist dabei starr angenommen.

**FEM der Deckelclips (CalculiX, linear, ASA E 1650 MPa):** Arm mit einem Stück Deckelplatte, Deckplatte oben fest, Last am Haken.

| | alt vorne / hinten | neu vorne / hinten |
|---|---|---|
| Ort der höchsten Spannung | Ende der Rippe (= Bruchstelle im Foto) | verteilt über den Arm / Innenecke der Rippe am Deckel |
| Spannung je 1 N am Haken | 12,3 / 11,4 MPa | 2,4 / 3,0 MPa |
| Hakenkraft bis 31 MPa (Zugfestigkeit Z) | 2,5 / 2,7 N | 12,8 / 10,4 N |
| Federkraft beim Einrasten | 0,8 / 1,0 N (bei 0,40–0,45 mm) | 4,1 / 4,9 N (bei 0,50 mm) |
| Spannung beim Einrasten | 10 / 11 MPa | 10 / 14 MPa |

Der neue Clip hält also rechnerisch etwa vier- bis fünfmal so viel Kraft aus und greift etwa fünfmal so fest. Beim normalen Einrasten ist die Spannung etwa gleich geblieben; gewonnen ist die Reserve gegen Stöße, Verkanten und Anfassen. Die Balkenrechnung der 5. bis 8. Runde hatte die Kerbe am Rippenende nicht erfasst und die Haltekraft dreifach überschätzt. Eine schlechte Schichthaftung im Druck ist nicht enthalten.

**Offen:** Die Platinen-Schnapparme im Unterteil haben noch die kurze, steile Rippe. Sie sind nicht geändert und nicht mit FEM gerechnet.

- **Taste:** runder Kopf Ø 5,2 an einem 3,6 mm breiten Steg; Steg 0,9 N + Taster ≈ 1,6 N (angenommen) → ≈ 2,5 N Fingerkraft; kein eigener Anschlag mehr (auf Wunsch entfernt): Der Taster begrenzt den Weg nach 0,55 mm, Überlast geht in den Taster.
- **USB-C einstecken (20 N):** ein Anschlag an der Stufe zur Antennennase, nur vorne (hinten liegt der Einschubweg der LoRa-Buchse). Lochleibung an der Platinenkante 4,4 MPa auf 4,5 mm²; der Anschlag ist bis zur Platinenunterseite hinterfüttert, Biegung ≈ 3,7 MPa (zul. ≈ 10 MPa). Das Moment 20 N × 11 mm nehmen Haken und Schnapparme als Kräftepaar von ≈ 6 N auf.
- **USB-C ziehen:** Anschläge am USB-Ende, Kraft geht über die Platinenkante in den Boden – nicht über die Buchse.
- **SMA-Mutter 0,3–0,45 Nm:** Klemmkraft 236–354 N, Pressung unter der Scheibe 5–8 MPa (ASA > 50 MPa). 6,7 mm Gewinde bleiben für die Antenne (Buchse mit 11,4 mm Gewinde, Scheibe 0,7, Mutter 1,6).

**Andere Filamente:** Bambu-Datenblattwerte, Biegung quer zu den Schichten, am stärksten gedehnter Arm (0,97 %, Platinen-Schnapparm); Lösekraft aus der Balkenrechnung, real eher ein Drittel weniger:

| Filament | Spannung am Fuß | Biegefestigkeit Z | Reserve | Lösekraft Deckel | Wärmeformbeständig bis |
|---|---|---|---|---|---|
| ASA | 16 MPa | 40 MPa | 2,5 | 44 N | 100 °C |
| PETG Basic | 17 MPa | 56 MPa | 3,3 | 46 N | 71 °C |
| PETG HF | 18 MPa | 48 MPa | 2,7 | 48 N | 69 °C |
| PLA Basic | 23 MPa | 59 MPa | 2,6 | 63 N | 57 °C |
| sprödes Fremd-PLA | 32 MPa | 53 MPa | 1,7 | 88 N | 54 °C |

Die Geometrie bleibt für alle gleich. Kriechen und Temperatur im Gehäuse sind nicht gerechnet, die Kerbwirkung nur bei den Deckelclips. `makerworld_separate_plates.3mf` wurde mit den Profilen Bambu PLA Basic, PETG HF und PETG Basic gesliced: alle 8 Platten ohne Support (Stand vor der 9. Runde). Nicht am Druck getestet.

**Erster Durchlauf, korrigiert:** Die vorderen Deckelarme (1,1 × 7,5 mm) lagen mit 1,32 % über dem
Grenzwert quer zu den Schichten. Neu: 1,0 mm dick und 8,0 mm lang. Der Schnapparm wurde von 10 auf 11 mm verlängert.

Die Kerbspannung am Fuß wird über Gestaltung begrenzt, nicht berechnet:
- Deckelarme sind konisch und haben eine 45°-Schräge am Fuß (mit FEM gerechnet, siehe oben).
- Schnapparme haben eine 45°-Schulter.
- Die Zungen sind über den Fuß hinaus verdünnt und haben Ø1,2-Entlastungsbohrungen an den Schlitzenden.

Für diese übrigen Federn wurde keine FEM gerechnet.

## 5. Druckbarkeit (`cad model dfm`, Regelwerk für FDM; Werkstoff ABS als nächster verfügbarer Ersatz für ASA)

**Unterteil: OK** (0 Fehler, 10 Hinweise)

- Wände: mindestens 0,58 mm, 5. Perzentil 1,84 mm, Median 2,0 mm.
- Überhänge: kleine Flächen unter 45°. Gemeint sind die Unterseiten der Haken (0,55 mm Vorsprung), die Decke der USB-Öffnung (rund 9 mm Brücke in einer 2 mm dicken Wand) und die Oberseiten der SMA-Bohrungen. Alle werden ohne Support gedruckt; der Slicer setzt keinen Support.
- Spalte: zwei Restspalte von 0,7 mm zwischen Schnapparm und Auflagepolster. Sie sind absichtlich mindestens 0,7 mm breit, das sind knapp 2 Linienbreiten.
- Verzug: ASA verzieht sich bei 64 mm flacher Bodenfläche → Brim und geschlossener Bauraum.

Korrekturen aus dem ersten Durchlauf:
- 0,45-mm-Spalte an Schnapparmen und USB-Polster auf 0,70 mm erweitert.
- Sockel der Schnapparme bis zur Rückwand gefüllt; vorher 0,58-mm-Schlitz.
- SMA-Wulst bis zum Boden geführt; vorher 0,5-mm-Spalt.
- Auflagekanten an der Spitze 0,6 statt 0,4 mm dick.
- Fußmulden entfernt; vorher 8,4-mm-Brücken.

**Deckel: formal FAILED, außerhalb der Logo-Ebene sauber**

Alle Fehler „Wand < 0,8 mm“ und „Spalt < 0,76 mm“ liegen in den ersten 0,6 mm, also in der Logo- und Schrift-Ebene: 299 von 300 Wandmeldungen und 298 von 300 Spaltmeldungen. Es sind die spitzen Innenecken des Original-Schriftzugs („w“, „M“, Übergang „pe“) und Eckspitzen im Icon. Der Slicer verrundet sie; das Erscheinungsbild bleibt.

Außerhalb der Logo-Ebene bleibt nur die LED-Lichtröhre mit 0,65 mm Wand (2 Arachne-Linien).

Behoben:
- Zungenschlitze von 0,6 auf 0,8 mm verbreitert.
- LED-Röhre von 0,5 auf 0,65 mm Wand verstärkt.

Die Anschlagleiste über der Zungenspitze steht 0,9 mm frei über; das ist ein kurzer Überhang ohne Support.

**Logo-Aufbereitung** (`tools/logo_prepare.py`, Ziel ≥ 0,40 mm):

| | Einlage-Linien < 0,4 | Spalte im Deckel < 0,4 |
|---|---|---|
| Icon original (16 mm) | 12 Bereiche, 1,12 mm² | 15 Bereiche, 1,27 mm² |
| Icon druckoptimiert (16 mm) | 11 Bereiche, 0,57 mm² (nur Eckspitzen) | 11 Bereiche, 0,55 mm² (nur Eckspitzen) |
| Schriftzug (5,5 mm hoch) | 11 Bereiche, 0,59 mm² | 18 Bereiche, 1,65 mm² (Innenecken, Buchstabenübergänge) |

## 6. Slicer (Bambu Studio 2.05 CLI)

Einstellungen: X1 Carbon 0,4 mm · 0,20 mm Standard · Bambu ASA · Textured PEI · Arachne · 4 Wände · 25 % Gyroid · **Support aus** · Brim 3 mm · Elefantenfuß 0,15.

| Datei | Druckzeit | Filament 1 | Filament 2 | Support |
|---|---|---|---|---|
| `lid_2color.3mf` | 32 min | 6,66 g creme | 0,36 g schwarz (Spülung schwarz→creme 600 mm³) | keiner |
| `lid_mono.stl` | 25 min | 5,6 g | – | keiner |
| `base_b_2sma.stl` | 48 min | 16,9 g | – | keiner |
| `print_project_A.3mf` | 253 min | 36,8 g | 34,2 g | keiner |
| `print_project_B.3mf` | 255 min | 36,8 g | 34,2 g | keiner |
| `print_project_A_top.3mf` | 270 min | 36,9 g | 43,2 g | keiner |
| `print_project_B_top.3mf` | 270 min | 36,9 g | 43,0 g | keiner |
| `print_project_A_wall.3mf` | 248 min | 42,9 g | 30,5 g | keiner |
| `print_project_B_wall.3mf` | 249 min | 42,9 g | 30,5 g | keiner |

Die sechs Druckprojekte wurden am 13.12.2026 in der aktuellen Fassung (neue Deckelclips) neu gesliced. Zeit und Filament enthalten Farbwechsel, Spülung und Prime-Tower.

`makerworld_separate_plates.3mf` (im Repository `alle-versionen.3mf`), am 13.12.2026 mit den neuen Deckeln und ASA gesliced, alle Platten ohne Support:

| Platte | Druckzeit | Schwarz | Creme |
|---|---|---|---|
| Base V1-A / V1-B | 59 / 60 min | 20,7 / 20,7 g | – |
| Base V2-A / V2-B | 74 / 74 min | 29,9 / 29,7 g | – |
| Base V3-A / V3-B (mit Bohrlehre) | 55 / 56 min | 23,2 / 23,2 g | – |
| Lid for V1 and V2 | 33 min | 0,8 g | 6,6 g |
| Lid for V3 | 33 min | 0,8 g | 6,5 g |

Alle Teile liegen auf der Platte; der Slicer meldet keine Fehler.

**Gegenprobe mit eingeschaltetem Auto-Support** (`make_3mf.py --support-check`, normal(auto), Schwelle 30°):

| Teil | ohne Support | mit Auto-Support | Stützmaterial |
|---|---|---|---|
| Deckel (`lid_mono.stl`, Sichtseite auf dem Bett) | 5,19 g | 5,19 g | **0,00 g** |
| Unterteil B | 20,72 g | 21,25 g | 0,53 g |

Beim Deckel findet der Slicer nichts zu stützen. Beim Unterteil setzt er auf Wunsch kleine Stützen unter die USB-Öffnung, die SMA-Bohrungen und die Hakenunterseiten. Diese Stellen drucken auch ohne Support: Brücke bzw. Überhang ≤ 0,85 mm.

Er gibt einen Hinweis aus, `bed_temperature_too_high_than_filament`: Die Betttemperatur der Textured-PEI-Platte liegt über der Empfehlung des Filaments. Prüfe das im Slicer.

**Gefundener Fehler:** Die erste, von Hand geschriebene 3MF (nach 3MF-Kernnorm, mit Components) lud Bambu Studio als „0 objects“. Die 3MF-Dateien werden deshalb jetzt von Bambu Studio selbst erzeugt (`--assemble`). Danach weist `tools/make_3mf.py` Filament 2 und die Farben zu.

## 6b. Variante 2 „Antenne oben“ (`src/enclosure_top.py`, `checks/top_variant.py`)

Deckel, Platinenhalter, Rasten und USB-Öffnung sind identisch mit Variante 1. Nur das hintere Ende ändert sich:
- Die Grundfläche wird hinten 14 mm tiefer.
- Die alte Rückwand bleibt als Zwischenwand stehen und trägt die hinteren Deckel-Rasten.
- Dahinter liegt ein hohler Steg. Seine waagerechte Oberseite liegt auf Höhe der Deckel-Hinterkante (35,4 mm).
- Die Deckplatte ist 2,4 mm dick. Darunter liegt für jede Buchse eine Sechskanttasche (8,4 SW) als Verdrehsicherung, und ein 45°-Satteldach versteift die Platte.
- Je Buchse gibt es ein Bodenloch mit Ø 11 zum Einsetzen von unten.
- Unten in der Zwischenwand führen spitzbogige Durchgänge die Pigtails nach vorne.

| Prüfung | Ergebnis |
|---|---|
| Unterteil / Deckel / SMA / USB-Stecker gegen die Herstellerplatine | ✅ 0 Überschneidungen |
| SMA (mit Scheibe und Mutter) gegen Unterteil und Deckel | ✅ 0 (nur Anlageflächen) |
| Unterteil gegen Deckel | ✅ nur die Rastvorspannung (2,07 mm³) |
| Deckel senkrecht aufsetzen | ✅ Berührung nur an den 4 Rastarmen |
| SMA-Buchse von unten durch das Bodenloch einschieben | ✅ freier Weg über 45,4 mm (beide Positionen) |
| Pigtail-Weg U.FL → Durchgang → Buchse | LoRa ≈ 54 mm, WLAN ≈ 44 mm → Pigtails ab 70 mm, 100 mm bequem |
| Druckbarkeit (`cad model dfm`, FDM) | ✅ OK; keine Brücke mehr (vorher 6 mm unter der Deckplatte, jetzt 45°-Satteldach) |
| Slicer, Auto-Stütze 30° ein/aus | 29,7 g ohne → 32,1 g mit Auto-Stütze (+2,4 g). Quelle: der etwa 1,5 mm breite Deckenring der Sechskanttasche um das Bohrloch, also die Flanschauflage. Er muss flach sein, wird ohne Stütze gedruckt und hängt dabei leicht durch. Die Druckprojekte sind ohne Stütze eingestellt. |
| `print_project_B_top.3mf` (Unterteil + Zweifarb-Deckel) | 270 min, 36,9 g Filament 1 + 43,0 g Filament 2 |

**Kippabschätzung** (Schub waagerecht an der Antennenspitze):
- Annahmen: Gehäuse etwa 40 g gerechnet (ASA 1,07 g/cm³), Platine 12 g [EST], je Buchse 5 g [EST], je Antenne 22,5 g und 198 mm (Datenblatt TI.85.2113).
- Gesamt 106 g. Der Schwerpunkt liegt 68 mm hoch, wegen der Antennen.

| Richtung | Hebel | kippt bei Kraft an der Spitze | statische Kippgrenze |
|---|---|---|---|
| nach hinten | 19,2 mm | 0,09 N (≈ 9 g) | 16° |
| zur Seite | 31,6 mm | 0,14 N (≈ 14 g) | 25° |
| nach vorne | 46,3 mm | 0,21 N (≈ 21 g) | 34° |

Das Gehäuse kippt also leicht, sobald man die Antenne berührt. Das gilt sinngemäß auch für Variante 1 mit 90°-Antenne. Abhilfe: Gummifüße mit Haftung, Ballast im Boden oder eine kürzere bzw. leichtere Antenne. Nicht physisch geprüft.

## 6c. Variante 3 „Wand“ (`src/enclosure_wall.py`, `checks/wall_variant.py`)

**Aufbau**
- Es ist derselbe Code wie beim Tischgehäuse, nur mit Neigung 0°. Dafür ist die Neigung in `enclosure.py` jetzt ein Parameter (`Frame`).
- **Nachweis, dass V1/V2 unverändert sind:** Nach dem Umbau sind alle STL von V1 und V2 bitgleich (md5) zum Stand davor. Die Deckel-STEPs unterscheiden sich nur in den internen Flächennamen.
- **Abweichungen von V1:**
  - Ohne Neigung liegen die hinteren Deckel-Rastarme auf Höhe der SMA-Dome. Im ersten Entwurf schnitt der Arm bei x 35 den Ø13-Dom (4,0 mm³, von der Kollisionsprüfung gefunden). Deshalb ist der Dom jetzt Ø11,4: Sechskanttasche 8,4 SW plus 0,85 mm Rand.
  - Die hinteren Rasten sitzen bei x 23,7 und 32,3. Die Arme haben ≥ 1,85 mm Luft zu den Domen. Die beiden Rasthaken verschmelzen miteinander, damit kein 0,6 mm kurzer Leistenrest stehen bleibt.
- **Befestigung:** Zwei Schlüssellöcher im Boden, 40 mm Abstand: Einführloch Ø9,5, Schlitz 5,0 breit, 8 mm Schiebeweg nach unten. Dazu eine Bohr- und Einstelllehre, 2,5 mm dick.

| Prüfung | Ergebnis |
|---|---|
| Unterteil / Deckel / SMA / USB-Stecker gegen die Herstellerplatine und untereinander | ✅ 0; Unterteil–Deckel nur Rastvorspannung 2,07 mm³ |
| Stößel → Taster / LED-Röhre | ✅ 0,300 / 0,300 mm (wie Tisch) |
| Deckel senkrecht aufsetzen | ✅ Berührung nur an den 4 Rastarmen (x 16 / 24 / 32 / 44) |
| SMA-Buchse von innen durch die Oberseite | ✅ freier Weg über 12,4 mm (beide Positionen) |
| Schlüsselloch: Kopf (Ø8 × 3, 2,5 mm vor der Wand) ins Einführloch | ✅ frei |
| Schlüsselloch: 8 mm nach unten schieben | ✅ frei; der Schaft liegt nach 0,5 mm Spiel am Schlitzende an |
| Schlüsselloch: Gehäuse von der Wand ziehen | ✅ der Schlitzrand trifft den Kopf (1,5 mm Überdeckung je Seite). Gegentest mit Schlitz 9 mm: die Prüfung schlägt an |
| Schraubenköpfe zu Platine / SMA / USB-Stecker / Haltern | ✅ 5,7 / 7,6 / 11,1 / 1,4 mm |
| Lehre: Dicke = Kopfabstand; Umriss = Gehäuse; Schlitzende = Ruheposition der Schraube | ✅ |
| DFM Unterteil (FDM) | ✅ OK, 11 Warnungen. Dieselben Arten wie beim Tischgehäuse; neu ist nur die Oberkante der USB-Öffnung, jetzt waagerecht: 9,4 mm × 1,5 mm Brücke |
| DFM Deckel | gleiche Befunde wie der gedruckte Tischdeckel (nur in der Logo-Einlage); Überhänge 0 mm² |
| DFM Lehre | ✅ OK |
| Slicer, Auto-Stütze ein/aus | Unterteil B 16,98 → 17,57 g (+0,6 g, USB-Oberkante; Tisch V1 +0,53 g), Deckel und Lehre 0 g |
| `print_project_B_wall.3mf` (Unterteil + Zweifarb-Deckel + Lehre) | 249 min, 42,9 g Filament 1 + 30,5 g Filament 2 |

**Nicht geprüft:**
- Haltekraft der Schlüssellöcher und Dübel. Die Last ist gering: etwa 100 g mit Antennen, also etwa 0,5 N je Schlitz.
- Verhalten beim Anschrauben der Antennen und beim Stecken des USB-Kabels an der Wand.
- Wie sich eine unebene Wand oder Tapete auf den Sitz auswirkt.

## 6d. Buchse und Antennen nach Datenblatt (`src/rf_parts.py`, `checks/antennas.py`)

Die SMA-Dummys sind durch Modelle realer Teile ersetzt, dazu kommen eine 868-MHz- und eine 2,4-GHz-Antenne (Quellen in SOURCES.md). Geprüft in allen sechs Ausführungen, Ergebnis OK:

| Prüfung | V1 (A/B) | V2 (A/B) | V3 (A/B) |
|---|---|---|---|
| Überschneidungen Buchse/Antennen mit allen Teilen | 0 | 0 | 0 |
| Antenne – Tisch bzw. Wand | **1,5 mm** | 39,5 mm | 2,5 mm |
| Antenne – Unterteil | 4,1 mm | 4,1 mm | 4,1 mm |
| Überwurfmutter – Gehäusemutter | 1,8 mm | 1,8 mm | 1,8 mm |
| Abstand der beiden Antennen (B) | 19,2 mm | 19,2 mm | 19,2 mm |

Grenzen: Die Höhe des Gelenks ist aus der Zeichnung abgegriffen (±0,3 mm), der Mutterngriff von 4,9 mm ist angenommen. Bei V1 ist der Abstand zum Tisch mit 1,5 mm knapp. Antennen mit dickerem oder längerem Gelenk können aufsetzen. Nicht am realen Teil geprüft.

## 7. Nicht geprüft – am Muster zu prüfen (Coupons zuerst)

| Was | Coupon | Worauf achten |
|---|---|---|
| Sitz der Platine, Spiel in X/Y/Z, Klappern | `coupon_usb_end`, `coupon_pcb_snap` | einschwenken ≤ 5°, Einrasten hörbar, kein Spiel nach oben |
| USB-C-Kabel stecken/ziehen | `coupon_usb_end` | eigene Kabel; volle Stecktiefe |
| Deckelrast: Kraft, Klappern, Lösen | `coupon_lid_latch` | ggf. `LATCH_HOOK`/`LATCH_LID_RAISE` anpassen (nur Deckel) |
| Tastengefühl, Leerweg, Rückstellung | `coupon_buttons` auf die Platine legen | FN + RST gleichzeitig (Bootloader) |
| Display bündig, Rahmen, Ablesewinkel | nur am Gesamtdruck | OLED-Glastiefe ist eine Schätzung |
| SMA-Buchse: Sechskant in Tasche, Gewindelänge | – | eigene Buchse messen (`SMA_*`) |
| Dauerhaltbarkeit, Schlag, Temperatur | – | nicht berechenbar ohne Versuch |
| Funkleistung mit Gehäuse | – | nicht geprüft |
