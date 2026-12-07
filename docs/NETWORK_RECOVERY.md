# Netzwerk, Sicherheit und Wiederherstellung

## Einrichten über USB (alle Geräte)
Die [Installationsseite](https://slexx88.github.io/wMBusScope/) kann nach dem Flashen und auch später das WLAN
setzen: Board per USB anschließen, „Verbinden“, dann „Connect to Wi-Fi“ oder
„Change Wi-Fi“. Dahinter steckt das offene Protokoll Improv Serial.

* Das Passwort geht nur über das USB-Kabel.
* Klappt die Verbindung, gilt die neue Einstellung sofort, ohne Bestätigung.
  Sonst bleibt die bisherige.
* Es wird immer DHCP eingestellt. Eine feste Adresse lässt sich danach in der
  Weboberfläche vergeben.

## Erstinbetriebnahme fertiger Boards über das Geräte-WLAN
1. Nach dem ersten Start ohne WLAN-Konfiguration öffnet das Gerät den
   Setup-AP **`wMBusScope-XXXX`**. XXXX sind die letzten beiden Bytes der MAC.
2. Das AP-Passwort wird beim ersten Start zufällig erzeugt: 14 Zeichen ohne
   verwechselbare Zeichen. Es gibt kein Standardpasswort. So bekommt man es:
   * **OLED**: Es wird angezeigt, solange kein WLAN-Client konfiguriert ist.
   * **USB**: `python tools/wmbusscope.py auth show` zeigt es an.
3. Den AP verbinden und `http://192.168.4.1/` öffnen. Liegt das STA-Netz
   selbst in 192.168.4.0/24, nutzt der AP 192.168.71.1.
4. Seit 0.9.5 (D24) ist keine Token-Anmeldung nötig.
5. Unter „Netzwerk“ das WLAN suchen oder die SSID von Hand eintragen (das
   Häkchen „WLAN-Client aktiv“ setzt sich dabei selbst), Passwort eingeben,
   DHCP oder statische IPv4 wählen und auf „Testen und anwenden“ klicken.
6. Nach erfolgreicher Verbindung zeigt die Seite die neue IP. Die Änderung
   muss innerhalb des Bestätigungsfensters (Standard 300 s) mit
   **„Übernehmen“** bestätigt werden – direkt auf der Setup-AP-Seite oder über
   die neue Adresse. Schlägt die Verbindung fehl, nennt die Seite den Grund
   (Netz nicht gefunden / Passwort falsch).
7. Der Standard-Hostname ist `wmbusscope-xxxx` (gleiches Suffix wie der AP),
   damit mehrere Geräte im selben Netz nicht kollidieren. Bis 0.9.5 lautete er
   `meterscope`, bis 0.9.15 `meterscope-xxxx` (AP `MeterScope-XXXX`); gespeicherte
   Konfigurationen behalten ihren Namen.

## Erstinbetriebnahme selbst gebauter Geräte über das Geräte-WLAN (D51)
Ohne Display kann niemand ein zufälliges Passwort ablesen. Die Eigenbau-Firmware
öffnet deshalb bis zum Abschluss der ersten Einrichtung ein **offenes** WLAN
`wMBusScope-XXXX`. Nach dem Verbinden erscheint die Einrichtungsseite am Handy
meist von selbst, sonst `http://192.168.4.1/` öffnen.

| Regel | Verhalten |
|---|---|
| Zahl der Geräte | höchstens eines verbunden |
| Dauer | 15 Minuten, nach Aus- und Einschalten wieder da |
| erreichbar | nur Einrichtungsseite, WLAN-Suche und WLAN-Einstellung, alles andere wird abgelehnt |
| Abschluss | mit Heim-WLAN oder mit eigenem Passwort für das Geräte-WLAN (mindestens 8 Zeichen) |
| danach | Das Geräte-WLAN hat immer ein Passwort. Die Seite schlägt eines vor und zeigt es zum Notieren an |

**Restrisiko:** Wer in diesem Moment in Funkreichweite mithört, kann das
eingegebene WLAN-Passwort mitlesen. Über USB ist das ausgeschlossen.

### BOOT-Taste
Die BOOT-Taste im laufenden Betrieb 10 bis 30 Sekunden halten und loslassen setzt
nur das Netzwerk zurück, danach ist das offene Einrichtungs-WLAN wieder da.
Zähler, Funkmodul und Schlüssel bleiben. Kürzeres oder längeres Halten bewirkt
nichts. Ist GPIO 0 anders belegt, ist die Funktion aus. Wer das Gerät in die Hand
bekommt, kann es also übernehmen. Das ginge über USB genauso.

## Transaktionsmodell
```
PUT /network ──► Kandidat validiert, in NVS als "cand" + pending=1
                 │
                 ▼  (net-Task, asynchron, Funk läuft weiter)
             testing ──(Verbindung < 30 s)──► awaiting_confirmation ──(POST /network/confirm)──► aktiv = Kandidat
                 │                                   │                                          vorherige = "prev"
          (kein Connect)                       (Timeout)
                 ▼                                   ▼
             Rollback auf last-known-good ◄──────────┘
Neustart mit pending=1 ──► Kandidat verworfen, last-known-good aktiv
```

* Leeres Passwortfeld bedeutet unverändert. Löschen geht nur ausdrücklich
  (`password_clear`).
* Während des Tests bleibt ein laufender AP aktiv (AP+STA), damit die
  Bedienverbindung möglichst erhalten bleibt. Seit 0.9.6 wird der AP dabei
  nicht mehr neu gestartet, solange SSID, Passwort, Kanal und Adresse gleich
  bleiben. Ändern sie sich, werden die Clients getrennt; die Oberfläche
  kündigt das an. Liegt das Heim-WLAN auf einem anderen Kanal als der AP,
  folgt der AP beim Verbinden diesem Kanal (ESP32: ein Funkteil) – Handys
  verlieren dann kurz die Verbindung und müssen sich ggf. neu verbinden.
* Validierung gibt es im Browser **und** auf dem ESP32 (`lib/netutil`,
  Unit-Tests `test_netutil`). Geprüft werden:
  * IPv4-Syntax und zusammenhängende Maske /1–/30
  * keine Netz- oder Broadcastadresse
  * Gateway liegt im Subnetz und ist nicht die eigene IP
  * DNS optional, keine reservierten Bereiche
* AP `off` ohne konfigurierten STA wird abgelehnt (Schutz vor Aussperren).
* `POST /network/rollback` ohne laufende Transaktion testet die vorherige
  Konfiguration als neuen Kandidaten. Auch dieser muss bestätigt werden.
* Eine IP-Konflikterkennung (ARP-Probe) ist **nicht** implementiert. Bei einem
  Konflikt hilft die Bestätigungspflicht: Ist das Gerät unter der neuen IP
  nicht erreichbar, folgt der automatische Rückfall.

## Fallback-AP
Bei `ap.mode = fallback` gilt:

* Ist der STA länger als 60 s nicht verbunden, startet der AP zusätzlich.
* Ist der STA wieder verbunden und hat der AP 120 s lang keine Clients, wird
  der AP wieder abgeschaltet.

Weitere Modi: `always` (AP immer an) und `off`. WLAN-Reconnects laufen mit
Backoff von 5 s bis 120 s.

## Recovery ohne Netzwerk (USB)
```powershell
python tools/wmbusscope.py ports
python tools/wmbusscope.py network status --port COM7
python tools/wmbusscope.py network reset --port COM7      # fragt nach "RESET"
python tools/wmbusscope.py auth show --port COM7          # Token + AP-Passwort
python tools/wmbusscope.py auth rotate-token --port COM7  # neues Token
```
Ein Netzwerkreset löscht nur den NVS-Namespace `ms_net`. Zählerliste
(`ms_meters`), Funkeinstellungen (`ms_radio`) und Geheimnisse (`ms_auth`)
bleiben erhalten.

Letzter Ausweg ist das Flashen per USB (`pio run -t upload`). Die Firmware
ist unabhängig von NVS lauffähig.

## Sicherheitsgrenzen (ehrlich)
* **HTTP ohne TLS.** Token und WLAN-Passwörter sind im lokalen Netz im
  Klartext mitlesbar. Betrieb nur in vertrauenswürdigen Netzen. Kein
  Portforwarding, kein UPnP. Für TLS einen Reverse-Proxy vorschalten,
  z. B. Caddy oder nginx auf dem LXC.
* **NVS ist nicht verschlüsselt.** Wer physischen Zugriff auf den Flash hat,
  kann WLAN-Passwort, Token und AP-Passwort auslesen. Flash-Verschlüsselung
  ist nicht aktiviert.
* Das Token geht nur über USB (`auth_show`) heraus und bei der Anmeldung
  vom Browser an das Gerät. Es erscheint nie in Logs, in `GET /network` oder
  in WebSocket-Ereignissen.
* Der WebSocket authentifiziert über ein Einmal-Ticket (30 s gültig) aus
  `POST /api/v1/ws/ticket`. So steht das Token nie in einer URL.
* Fehlgeschlagene Anmeldungen: Nach 10 Fehlern pro Minute antwortet die API
  60 s lang mit 429. Zusätzlich gilt ein globales Rate-Limit von 20 Anfragen
  pro Sekunde (Burst 40). Request-Bodys sind auf 2 KB begrenzt.
* **Zugriffsmodus** (D11): Standard ist „offen im WLAN“. Ohne Token
  erreichbar ist dann alles außer WLAN-Änderungen, Netzwerk-Reset, Neustart
  und Moduswechsel. Im Modus „Token erforderlich“ sind ohne Token nur
  `GET /api/v1/health`, `GET /api/v1/access` und `GET /api/v1/openapi.json`
  erreichbar. Umschalten über System → Zugriff (Token nötig) oder per CLI:
  `python tools/wmbusscope.py access token --port COM7`.
