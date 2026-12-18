# Projektwebsite

Die Website liegt auf GitHub Pages unter <https://slexx88.github.io/wMBusScope/>. Sie wird aus den Dateien dieses
Repositorys gebaut, es gibt keine zweite Fassung der Texte. Warum sie so aufgebaut ist, steht in
[DECISIONS.md](DECISIONS.md) unter D71.

## Woher der Inhalt kommt

| Inhalt | Quelle |
|---|---|
| Startseite, Funktionen, Datenschutz | `README.md` |
| Installation, Einrichtung, Hardware, Home Assistant, MQTT, Modbus TCP, Gehäuse, FAQ und andere | `docs/*.md`, Zuordnung in `website/site.toml` |
| Zähler, Hersteller, Gerätearten | `docs/compat/catalog.json` |
| Version, Firmware, Boardauswahl im Installer | Dateien des Releases |
| Seitentitel, Beschreibungen, kurze Zusatztexte zu einzelnen Zählern | `website/site.toml` |
| Seitenrahmen, Gestaltung, Skript | `website/page.html`, `site.css`, `site.js` |
| Installationsseite | `website/installer.html` |

Wer einen Text ändern will, ändert also die README oder die Doku. Die Überschriften der README sind Teil der Zuordnung:
Wird eine umbenannt, bricht der Build mit einer Meldung ab, dann `website/site.toml` oder `tools/make_site.py` anpassen.

Eine eigene Seite bekommt ein Zähler nur, wenn der Katalog einen Modellnamen und einen Decoder dafür hat. Alle anderen
stehen in der Liste und auf den Seiten der Hersteller. Hersteller bekommen ab zwei Gerätefamilien eine Seite. Der
Prüfstand wird immer aus dem Katalog übernommen und nie von Hand geschrieben.

## Die animierte Grafik

`docs/grafiken/wireless-mbus.svg` zeigt den Weg vom Zähler ins Netz. Sie steht in `docs/wireless-mbus.md`, die Website
baut sie von dort direkt in die Seite und auf die Startseite ein. Bewegt wird sie nur mit CSS, deshalb läuft sie auch
auf GitHub.

* Ein Durchlauf dauert 20 Sekunden, jeder der fünf Schritte 4 Sekunden, also 20 % in den `@keyframes`. Die Schritte
  entsprechen der nummerierten Liste direkt unter dem Bild. Anzahl und Reihenfolge müssen zusammenpassen.
* `site.js` ergänzt „Anhalten“ und den Sprung zu einem Schritt. Ändert sich die Dauer, dort `STEP` anpassen.
* Wer im Betriebssystem Bewegung reduziert hat, sieht das Standbild mit allen Schritten. Dafür müssen die Elemente ohne
  Animation den fertigen Zustand zeigen; was dort nicht hingehört, bekommt die Klasse `hide`.
* Klassen und Kennungen beginnen mit `wm`, damit sie der übrigen Seite nicht in die Quere kommen. Kein `<title>` in
  der Grafik verwenden, die Beschreibung steht in `aria-label`.

## Reihenfolge bei einem Release

GitHub Pages nimmt jeden Commit nur einmal an. Pusht man den Release-Commit und veröffentlicht gleich darauf das Release
auf demselben Commit, gewinnt sonst der Push, und die Seite bleibt auf der alten Firmware (so passiert bei 1.2.0).
Der Workflow veröffentlicht einen Push deshalb nicht, solange es zur Version in `include/fw_version.h` noch kein Release
gibt. Die Seite geht dann mit dem Release online. Die Versionsnummer also erst mit dem Release anheben, sonst erscheint
bis dahin auch geänderte Doku nicht.

## Lokal bauen und ansehen

Gebraucht werden Python ab 3.11, die Pakete aus `website/requirements.txt` und die Dateien eines Releases:

```
python -m pip install --require-hashes -r website/requirements.txt
gh release download v1.3.0 --dir release-dateien
python tools/make_site.py --files release-dateien --serve 8080
```

Ohne `--files` nimmt das Werkzeug `dist/<Version>` von `tools/make_release.py`. Das Ergebnis liegt in `dist/site`.
Danach prüfen:

```
python tools/check_site.py dist/site
python tools/check_site.py dist/site --external
```

Geprüft werden HTML, Titel, Beschreibungen, kanonische Adressen, strukturierte Daten, Bilder, alle internen Links samt
Sprungmarken, die Sitemap und dass keine Seite Dateien von fremden Servern lädt. Dazu kommen `update.json`, die
Manifeste und alle Firmwaredateien. `--external` ruft zusätzlich die Links
nach außen auf; manche Seiten weisen Skripte ab (403), die dann von Hand ansehen.

## Veröffentlichen

`.github/workflows/installer.yml` baut, prüft und veröffentlicht

* bei jedem Release mit der Firmware dieses Releases,
* bei jedem Push auf `main`, der README, Doku, Katalog, Website oder die Werkzeuge dafür ändert, mit der Firmware des
  neuesten Releases,
* von Hand über „Run workflow“, auf Wunsch mit einem bestimmten Tag.

Die Texte kommen immer von `main`. Schlägt eine Prüfung fehl, bleibt die alte Website online.

Wer von Hand eine ältere Version veröffentlicht, um ein Release zurückzuziehen, muss wissen: Der nächste Push nimmt
wieder das neueste Release. Soll es wegbleiben, das Release auf GitHub löschen oder zum Entwurf machen.

## Was sich nicht ändern darf

Geräte im Feld und der Installer hängen an diesen Adressen:

* `update.json` in der Wurzel, höchstens 8 KB, `schema` 1. Die Firmware lädt sie über HTTP/1.0 (`src/core/ota_online.h`).
* `wmbusscope-<Version>-<Board>-firmware.bin` in der Wurzel, Name und Prüfsumme stehen in `update.json`.
* `manifest-<Board>.json` in der Wurzel, die Teile daneben.

Die Installationsseite selbst liegt seit dem Umbau unter `/installation/`. Firmware bis 1.1.0 verlinkt die Wurzel, dort
steht der Knopf „Im Browser installieren“ ganz oben.

## Google Search Console einrichten

Das geht nur mit dem Google-Konto des Betreibers:

1. <https://search.google.com/search-console> öffnen, „Property hinzufügen“, Typ **URL-Präfix**, Adresse
   `https://slexx88.github.io/wMBusScope/` mit Schrägstrich am Ende. Der Typ „Domain“ geht nicht, weil `github.io`
   nicht uns gehört.
2. Bestätigen, eine von zwei Möglichkeiten:
   * **HTML-Tag:** den Wert aus `content="…"` in `website/site.toml` bei `google_site_verification` eintragen.
   * **HTML-Datei:** die Datei `google….html` unverändert in `website/static/` legen.

   Committen, pushen, den Lauf des Workflows abwarten, dann auf „Bestätigen“ klicken. Eintrag oder Datei müssen danach
   bleiben, sonst verfällt die Bestätigung.
3. Unter „Sitemaps“ `sitemap.xml` einreichen.
4. Unter „URL-Prüfung“ für die Startseite, `/zaehler/` und `/installation/` die Indexierung beantragen. Den Rest findet
   Google über Sitemap und Links.
5. Nach zwei bis vier Wochen unter „Seiten“ nachsehen, was indexiert ist, und unter „Leistung“, mit welchen Suchwörtern
   Leute kommen.

Bing nimmt die Property unter <https://www.bing.com/webmasters> direkt aus der Search Console.

Eine `robots.txt` gibt es nicht. Sie gilt nur in der Wurzel des Hosts, also unter `slexx88.github.io/robots.txt`, und
die gehört nicht zu diesem Repository. Ohne sie ist alles erlaubt. Deshalb muss die Sitemap von Hand eingereicht werden.

Bekannte Hinweise, die man stehen lassen kann:

* Bei „Software-Apps“ fehlen Bewertungen. Echte gibt es nicht, erfundene verstoßen gegen die Regeln von Google.
* Die FAQ ist ausgezeichnet, eine aufklappbare Anzeige in den Suchergebnissen ist davon nicht zu erwarten.
