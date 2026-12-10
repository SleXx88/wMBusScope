# Verbrauch und Kosten

[← Übersicht](README.md)

## Aufzeichnung

Für Verbrauch je Tag, Woche, Monat und Jahr muss das Gerät aufzeichnen. Telegramme der eigenen Zähler und daraus berechnete Tageswerte landen dann auf der SD Karte oder im internen Flash. Ob dein Board das kann, steht unter [Boards](boards.md#was-geht-auf-welchem-board).

Eingeschaltet wird die Aufzeichnung unter „Aufzeichnung“. Geschrieben wird gesammelt, standardmäßig alle 15 Minuten, um den Flash zu schonen. Vor einem geplanten Neustart schreibt das Gerät alles weg. Wird der Platz knapp, löscht es die ältesten Telegrammdateien. Die Tageswerte bleiben.

Ohne Uhrzeit (NTP) wartet ein Telegramm bis zu 10 Minuten, bis die Zeit bekannt ist.

Daraus entstehen:

* die Seite „Verbrauch“ mit Diagrammen über Tage, Monate und Jahre
* Verbrauch heute, gestern, diese Woche und diesen Monat, auch auf dem Display
* Export der Tageswerte als CSV und der Telegramme als JSONL

## Kosten

Unter „Kosten“ trägst du je Zähler einmal den Tarif aus deinem Vertrag ein:

* Preis je Einheit, bei Wasser zusätzlich Abwasser je m³
* Grundgebühr je Monat
* auf Wunsch den monatlichen Abschlag und den Beginn des Abrechnungsjahres
* optional den Zählerstand zu Beginn des Abrechnungsjahres

Ändert sich der Preis, ergänzt du eine Zeile mit dem Datum, ab dem er gilt. Ältere Tage rechnen mit dem alten Preis weiter.

Die Seite zeigt Kosten heute, im Monat und im Vormonat, den Durchschnitt je Tag, den Vergleich mit Vormonat und Vorjahresmonat und ein Diagramm über 30 Tage oder 12 Monate. Für das Abrechnungsjahr kommen Kosten bisher, eine Prognose für das ganze Jahr und, mit Abschlag, die voraussichtliche Erstattung oder Nachzahlung dazu. Alle Beträge enthalten die Grundgebühr anteilig.

Das Gerät rechnet die Kosten selbst, jeden Tag zu seinem Preis. Dieselben Zahlen gehen an [Home Assistant](home-assistant.md) und in die [E-Mail-Berichte](email.md).

| | mit Aufzeichnung | ohne Aufzeichnung |
|---|:---:|:---:|
| Preis und Tarif | ✅ | ✅ |
| Kosten je Tag und Monat | ✅ | ❌ |
| Vergleich mit Vormonat und Vorjahr | ✅ | ❌ |
| Abrechnungsjahr und Prognose | ✅ | nur mit Zählerstand zu Beginn |

Reicht die Aufzeichnung nicht bis zum Beginn des Abrechnungsjahres zurück, rechnet das Gerät mit dem Zählerstand zu Beginn, sonst nur mit den aufgezeichneten Tagen, und schätzt den Rest für die Prognose.

**Gas:** Gaszähler messen m³, abgerechnet wird in kWh. Unter „Umrechnung“ Brennwert × Zustandszahl von der Gasrechnung eintragen, meist etwa 10.

**Heizkostenverteiler** zählen Einheiten. Preis je Einheit = Verbrauchskosten geteilt durch die eigenen Einheiten der letzten Abrechnung. Das Ergebnis ist eine Schätzung.

**Nach einem Zählerwechsel** gilt der fortlaufende Stand der Messstelle, siehe [Zählerwechsel](zaehler.md#zählerwechsel).

Die Tarife liegen nur auf dem Gerät. Die Beträge sind eine Schätzung aus den Funkdaten, maßgeblich bleibt die Abrechnung des Versorgers.
