# Wie funktioniert Wireless M-Bus?

[← Übersicht](README.md)

Wireless M-Bus ist der europäische Funkstandard für Verbrauchszähler. M-Bus steht für Meter-Bus, also Zählerbus. Ein Wasserzähler schickt damit alle paar Minuten ein kurzes Telegramm ab, ohne dass ihn jemand danach fragt. Wer in Reichweite ist und die passende Frequenz kennt, kann es empfangen.

## Der Weg vom Zähler ins Netz

![Animierte Grafik: vom Wasserzähler über Telegramm und Funksignal zu wMBusScope und weiter ins eigene Netz](grafiken/wireless-mbus.svg)

1. **Messen:** Das Wasser dreht ein Flügelrad, der Zähler zählt mit. Das macht er immer, auch wenn er gerade nicht funkt.
2. **Verpacken:** Alle paar Minuten wacht der Funkteil auf und baut ein Telegramm: Hersteller, Nummer, Art des Zählers und Stand. Viele Zähler verschlüsseln den Stand. Am Ende steht eine Prüfsumme (CRC).
3. **Senden:** Das Telegramm geht auf 868,95 MHz raus. Eine 1 liegt etwas über dieser Frequenz, eine 0 etwas darunter. In der Grafik ist der Unterschied stark übertrieben.
4. **Empfangen:** Jeder Empfänger in Reichweite hört dasselbe, das Ablesegerät vom Messdienst genauso wie wMBusScope. wMBusScope kontrolliert die Prüfsumme und entschlüsselt den Stand, wenn du den Schlüssel eingetragen hast.
5. **Weitergeben:** Den fertigen Wert siehst du im Browser. Auf Wunsch geht er per WLAN an Home Assistant, MQTT oder Modbus TCP.

## Was im Telegramm steht

| Teil | Inhalt | Lesbar ohne Schlüssel |
|---|---|---|
| Länge | wie viele Byte noch kommen | ja |
| Hersteller | drei Buchstaben, zum Beispiel QDS für QUNDIS | ja |
| Nummer | acht Stellen, steht meist auch auf dem Typenschild | ja |
| Version und Art | Wasser, Wärme, Heizkostenverteiler und so weiter | ja |
| Messwerte | Stand, oft auch Stichtagswert, Durchfluss oder Alarme | nur wenn unverschlüsselt |
| Prüfsummen | zeigen, ob unterwegs ein Bit gekippt ist | ja |

Beim QUNDIS Q water 5.5 des Entwicklers sind das 66 Byte. Bei 100.000 Bit pro Sekunde dauert das Senden rund 6 Millisekunden. Er sendet etwa alle 440 Sekunden und funkt damit am ganzen Tag nur gut eine Sekunde. Deshalb reicht die Batterie viele Jahre, und deshalb musst du auf den ersten Wert manchmal ein paar Minuten warten.

## Die Modi C, T und S

Der Standard kennt mehrere Funkarten. Welche dein Zähler benutzt, legt der Hersteller oder der Messdienst fest.

| Modus | Frequenz | So werden die Bits übertragen | wMBusScope |
|---|---|---|---|
| C1 | 868,95 MHz | direkt, 100 kbit/s | empfängt |
| T1 | 868,95 MHz | je 4 Bit als 6 Bit, dadurch robuster, aber länger | empfängt |
| S1 | 868,30 MHz | jedes Bit doppelt (Manchester), rund 16 kbit/s | noch nicht |

Die 1 im Namen heißt, dass der Zähler nur sendet und nichts empfängt. C1 und T1 hört wMBusScope gleichzeitig, umschalten musst du nichts.

## Verschlüsselung

Verschlüsselt wird mit AES-128, jeder Zähler hat dafür einen eigenen Schlüssel. Hersteller und Nummer bleiben lesbar, sonst wüsste der Messdienst nicht, welchen Schlüssel er nehmen muss. Deinen Schlüssel bekommst du vom Messdienst oder Vermieter. Wie du ihn einträgst, steht unter [Verschlüsselte Zähler](zaehler.md#verschlüsselte-zähler).

## Was den Empfang schwächt

Nach der Wand kommt weniger Signal an als davor, das zeigt auch die Grafik. Am stärksten stören Metall und Stahlbeton, zum Beispiel ein Schachtdeckel oder ein Verteilerkasten. Ein kaputtes Telegramm erkennt wMBusScope an der Prüfsumme und übernimmt keine Werte daraus. Das ist nicht schlimm, das nächste kommt von allein. Tipps zur Antenne stehen unter [Antenne und Funkprofil](einrichtung.md#antenne-und-funkprofil).

Die genauen Funkparameter und das Format der Telegramme beschreibt die [Entwicklerdoku](dev/WMBUS.md).
