# Schnittstellen

[← Übersicht](README.md)

Alles, was die Weboberfläche kann, geht auch ohne sie: über die REST API, über USB oder mit dem Kommandozeilenwerkzeug.

| Schnittstelle | Wo | Wofür |
|---|---|---|
| REST API | `http://<gerät>/api/v1` | alle Funktionen, JSON |
| Live-Daten | WebSocket `/ws/live` | Telegramme, Status und Warnungen in Echtzeit |
| USB | 115200 Baud, eine JSON-Zeile je Befehl | Einrichtung und Hilfe, wenn das Netzwerk nicht geht |
| Kommandozeile | `tools/wmbusscope.py` | nutzt API oder USB |
| MQTT | eigener Broker | siehe [Home Assistant](home-assistant.md) |
| Modbus TCP | Port 502, nur lesend | Leittechnik und SPS, siehe [Modbus TCP](modbus.md) |

## REST API

Die Beschreibung liegt als [openapi.yaml](openapi.yaml) im Repository und auf dem Gerät unter `/api/v1/openapi.json`. Fehler kommen immer im gleichen Format zurück, mit `code`, `message` und `request_id`. Länger laufende Aktionen wie ein Update starten als Job, dessen Stand sich unter `/api/v1/jobs/{id}` abfragen lässt.

## Kommandozeile

Das Werkzeug braucht Python 3 und `pyserial`. Ein paar Beispiele:

```
python tools/wmbusscope.py ports
python tools/wmbusscope.py --host 192.168.1.50 status
python tools/wmbusscope.py --host 192.168.1.50 meters list
python tools/wmbusscope.py --host 192.168.1.50 devices --scan 30
python tools/wmbusscope.py --host 192.168.1.50 devices --medium water
python tools/wmbusscope.py --host 192.168.1.50 telegrams --limit 10
python tools/wmbusscope.py --port COM8 capture --duration 1800 --output captures/messung.jsonl
python tools/wmbusscope.py analyze captures/messung.jsonl
python tools/wmbusscope.py --host 192.168.1.50 modbus read --slot 1
```

`python tools/wmbusscope.py --help` zeigt alle Befehle. Mit `--json` kommt die Ausgabe maschinenlesbar.

## Zugriffsschutz

> [!CAUTION]
> Weboberfläche und API haben keine Anmeldung. Wer in deinem Heimnetz ist, kann das Gerät bedienen, auch das WLAN ändern oder es neu starten. Es spricht nur HTTP ohne Verschlüsselung. Das Gerät gehört deshalb ins vertrauenswürdige lokale Netz und nicht per Portfreigabe ins Internet.

Gespeicherte Passwörter und Schlüssel gibt das Gerät über das Netzwerk nicht heraus, auch nicht über die API.
