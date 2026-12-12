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

Das Prüfprotokoll nennt auch Dateien aus dem Entwicklungsordner (`3MF/`, `STL/`, `tmp/`). Die 3MF-Projekte heißen hier anders: `print_project_A.3mf` ist `gehaeuse_V1_A.3mf`, der Zusatz `_top` steht für V2, `_wall` für V3.

## Lizenz

Der Quelltext in diesem Ordner steht unter [GPL-3.0-or-later](../../../LICENSE), die Druckdateien und Bilder unter [CC BY-SA 4.0](../LICENSE). Einzelheiten in der [Gehäuse-Anleitung](../README.md#lizenz).
