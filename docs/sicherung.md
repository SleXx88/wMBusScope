# Sicherung und Umzug

[← Übersicht](README.md)

Unter **System → Sicherung** lädt „Sicherung herunterladen“ alle Einstellungen als Datei herunter. Damit lässt sich ein Gerät wiederherstellen oder auf ein anderes Board umziehen, zum Beispiel vom T3 auf einen Heltec V4.

## Was drin ist

| Bereich | ohne Passphrase | mit Passphrase |
|---|:---:|:---:|
| Eigene Zähler mit Namen, Zählerwechseln und Referenzablesungen | ✅ | ✅ |
| Tarife und Abrechnungszeiträume | ✅ | ✅ |
| WLAN und IP-Adresse, MQTT, E-Mail | ✅ ohne Passwörter | ✅ |
| Display, LED, Funkprofil, Aufzeichnung, Modbus TCP, Pins des Boards | ✅ | ✅ |
| AES-Schlüssel der Zähler | ❌ | ✅ |
| Verbrauchshistorie | auf Wunsch | auf Wunsch |

Mit Passphrase (mindestens 8 Zeichen) wird die Datei mit AES-256 verschlüsselt. Die Passphrase speichert das Gerät nirgends. Wer sie vergisst, bekommt die Datei nicht mehr auf.

## Wiederherstellen

Die Datei auf dem Gerät unter System → Sicherung auswählen. Das Gerät prüft sie zuerst vollständig und zeigt, was drinsteht. Danach wählst du aus, welche Bereiche übernommen werden.

Auf einem anderen Board werden alle allgemeinen Einstellungen übernommen, die Pins bleiben wie auf dem neuen Board. Netzwerkänderungen kommen zuletzt dran und werden wie gewohnt getestet und bestätigt. Wer sich damit aussperrt, landet nach Ablauf der Frist wieder bei der alten Einstellung.

## Per Kommandozeile

```
python tools/wmbusscope.py backup export --host 192.168.x.y --encrypt --history
python tools/wmbusscope.py backup inspect wmbusscope-backup-….jsonl.enc --host 192.168.x.y
python tools/wmbusscope.py backup restore wmbusscope-backup-….jsonl.enc --sections meters,costs,mqtt,mail,display,radio,system,network --host 192.168.x.y
```

Die Passphrase fragt das Werkzeug verdeckt ab oder liest sie aus der Umgebungsvariable `WMBUSSCOPE_BACKUP_PASSPHRASE`, nie aus der Kommandozeile. `backup decrypt DATEI --output klar.jsonl` entschlüsselt eine Sicherung am PC (braucht `pip install cryptography`).

## Wenn nichts mehr geht

Netzwerk verstellt, Gerät nicht mehr erreichbar, Passwort vergessen: [Netzwerk, Sicherheit und Wiederherstellung](NETWORK_RECOVERY.md) beschreibt alle Wege zurück, auch über USB. Ein Zurücksetzen des Netzwerks löscht weder Zähler noch andere Einstellungen.
