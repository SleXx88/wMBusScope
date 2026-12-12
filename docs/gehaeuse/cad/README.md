# CAD-Quelltext

[← zurück zum Gehäuse](../README.md)

Das Gehäuse ist in Python mit build123d konstruiert und wird mit dem Werkzeug `cad` (text-to-cad, Version 0.11.25) gebaut. Alle Maße stehen in [`src/params.py`](src/params.py).

| Ordner / Datei | Inhalt |
|---|---|
| `src/` | Modelle der Gehäuse, Buchsen und Antennen |
| `checks/` | Prüfungen auf Kollision, Funktion und Mechanik |
| `tools/` | Logo-Aufbereitung, 3MF-Erzeugung, Renderings |
| `assets/logo/` | Logo und druckbare Fassung |
| [VALIDATION.md](VALIDATION.md) | Prüfprotokoll |
| [SOURCES.md](SOURCES.md) | Quellen der Maße und offene Annahmen |

## Bauen

Die Gehäuseteile lassen sich ohne weitere Dateien bauen:

```
cad run src/enclosure.py
cad run src/enclosure_top.py
cad run src/enclosure_wall.py
```

Baugruppen, Kollisionsprüfungen und `src/exports.py` brauchen zusätzlich das 3D-Modell der Platine von Heltec. Es liegt aus Lizenzgründen nicht bei. Lade `HTIT-WB32LAF_V4.3.1.step` bei [Heltec](https://resource.heltec.cn/download/WiFi_LoRa_32_V4/) herunter, lege es in einen neuen Ordner `vendor/` und wandle es um:

```
cad step export vendor/HTIT-WB32LAF_V4.3.1.step vendor/HTIT-WB32LAF_V4.3.1.xbf
```

## Dateinamen

Quelltext und Prüfprotokoll verwenden die Namen aus dem Entwicklungsordner. Hier heißen die Dateien anders:

| Im Quelltext | Hier |
|---|---|
| `makerworld_separate_plates` | `alle-versionen` |
| `print_project_A` | `V1A-komplett` |
| `print_project_B` | `V1B-komplett` |
| `print_project_A_top` | `V2A-komplett` |
| `print_project_B_top` | `V2B-komplett` |
| `print_project_A_wall` | `V3A-komplett` |
| `print_project_B_wall` | `V3B-komplett` |
| `base_a_1sma` | `V1A-unterteil` |
| `base_b_2sma` | `V1B-unterteil` |
| `base_a_top_1sma` | `V2A-unterteil` |
| `base_b_top_2sma` | `V2B-unterteil` |
| `base_a_wall_1sma` | `V3A-unterteil` |
| `base_b_wall_2sma` | `V3B-unterteil` |
| `lid_mono` | `V1-V2-deckel` |
| `lid_wall_mono` | `V3-deckel` |
| `lid_base_color` | `V1-V2-deckel-creme` |
| `lid_wall_base_color` | `V3-deckel-creme` |
| `lid_accent_color` | `V1-V2-deckel-schwarz` |
| `lid_wall_accent_color` | `V3-deckel-schwarz` |
| `lid_2color` | `V1-V2-deckel-zweifarbig` |
| `lid_wall_2color` | `V3-deckel-zweifarbig` |
| `wall_template` | `V3-bohrlehre` |
| `heltec_v4_simple_reference` | `platine-vereinfacht` |
| `coupon_usb_end` | `test-usb` |
| `coupon_pcb_snap` | `test-platine` |
| `coupon_lid_latch` | `test-deckel` |
| `coupon_buttons` | `test-tasten` |

Bei den 3MF-Dateien der Deckel entfällt der Zusatz `-zweifarbig`. `platine-vereinfacht` gibt es nur als STEP-Datei, die nicht im Repository liegt.

## Lizenz

Der Quelltext in diesem Ordner steht unter [GPL-3.0-or-later](../../../LICENSE), die Druckdateien und Bilder unter [CC BY-SA 4.0](../LICENSE). Einzelheiten in der [Gehäuse-Anleitung](../README.md#lizenz).
