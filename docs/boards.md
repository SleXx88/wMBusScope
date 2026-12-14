# Boards

[← Übersicht](README.md)

wMBusScope läuft auf fertigen ESP32 LoRa Boards mit 868 MHz Funkchip und auf [selbst gebauten Geräten](eigenbau.md) aus ESP32 und Funkmodul. Für jedes Board gibt es eine eigene Firmware. Welche Datei im Release zu welchem Board gehört, steht dort in `FLASHEN.txt`.

Alle fertigen Boards haben das gleiche 0,96 Zoll OLED (SSD1306, 128 × 64 Pixel). Nur beim T-Beam ist es gesteckt oder fehlt.

> [!IMPORTANT]
> Das Board muss die **868 MHz** Ausführung sein. Boards mit SX1278 (433 MHz) oder reine 2,4 GHz Varianten empfangen keine Zähler. Kein Profil haben Boards mit anderem oder ohne Display, etwa der Heltec Wireless Stick oder der T-Beam Supreme.

## Getestet

| Board | Funkchip | Umgebung | Stand |
|---|---|---|---|
| LILYGO T3 LoRa32 V1.6 / V1.6.1 | SX1276 | `t3_v1_6_sx1276` | ✅ Dauerbetrieb, eigene Zähler empfangen |
| Heltec WiFi LoRa 32 V4 (V4.3 mit KCT8103L) | SX1262 | `heltec_v4_sx1262` | ✅ Dauerbetrieb, eigene Zähler empfangen |
| Heltec WiFi LoRa 32 V4 (V4.2 mit GC1109) | SX1262 | `heltec_v4_sx1262` | ✅ auf Hardware getestet, eigene Zähler empfangen |

## Noch nicht getestet

Diese Profile bauen, der Empfang ist aber mangels Hardware nicht geprüft. Die Pins stammen aus den Unterlagen der Hersteller und sind mit einer zweiten Quelle abgeglichen.

| Board | Funkchip | Umgebung | Hinweis |
|---|---|---|---|
| LILYGO T3 V1.6.1 mit TCXO | SX1276 | `t3_v1_6_tcxo_sx1276` | nur für die TCXO Ausführung |
| LILYGO T3 V1.3 | SX1276 | `t3_v1_3_sx1276` | kein SD Slot |
| LILYGO T3-S3 V1.x | SX1262 | `t3_s3_sx1262` | ESP32-S3 mit PSRAM und SD Slot |
| LILYGO T3-S3 V1.x | SX1276 | `t3_s3_sx1276` | ESP32-S3 mit PSRAM und SD Slot |
| TTGO LoRa32 V1.0 | SX1276 | `ttgo_lora32_v1_0_sx1276` | kein SD Slot |
| TTGO LoRa32 V2.0 | SX1276 | `ttgo_lora32_v2_0_sx1276` | startet auf echter Hardware, Empfang und SD Karte ungeprüft |
| Heltec WiFi LoRa 32 V3 / V3.1 / V3.2 | SX1262 | `heltec_v3_sx1262` | ohne Empfangsverstärker, Aufzeichnung im Flash |
| Heltec WiFi LoRa 32 V2 / V2.1 | SX1276 | `heltec_v2_sx1276` | Aufzeichnung im Flash |
| Heltec WiFi LoRa 32 V1 | SX1276 | `heltec_v1_sx1276` | 4 MB Flash, kein Verlauf |
| LILYGO T-Beam V1.0 / V1.1 / V1.2 | SX1276 | `tbeam_sx1276` | Pins von einem Nutzer auf einem T22 V1.1 bestätigt |
| LILYGO T-Beam V1.x | SX1262 | `tbeam_sx1262` | wie oben |

Wer eines davon ausprobiert, hilft sehr mit einer kurzen Rückmeldung als [Issue](https://github.com/SleXx88/wMBusScope/issues): Startet es, zeigt das Display etwas, kommen Telegramme an?

## Was geht auf welchem Board

**Auf jedem Board:** Funkempfang C1 und T1, Dekodierung und AES-Entschlüsselung, eigene Zähler mit Zählerwechsel, Suchlauf nach Geräten in Reichweite, Weboberfläche, REST API und Kommandozeile, MQTT mit Home Assistant, Modbus TCP *(neu in 1.1.0)*, E-Mail an einen Server im eigenen Netz, Kosten aus dem Tarif, Netzwerk mit Test und Rückfall, Update per Datei und Sicherung der Einstellungen.

Den Rest entscheiden Arbeitsspeicher (PSRAM), Flash, SD Slot und die Bauteile auf der Platine. Reicht der Speicher für eine Funktion nicht, fällt nur diese Funktion weg, nicht das Board.

| Board | Prozessor und Speicher | Aufzeichnung | E-Mail mit TLS | Online-Update | Akkuwerte | Eigene Zähler ⁴ | Geräte / Telegramme im RAM |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|
| Heltec V4 | ESP32-S3, 2 MB PSRAM, 16 MB Flash | ✅ Flash | ✅ | ✅ | ✅ | 16 | 1000 / 500 |
| LILYGO T3-S3 | ESP32-S3, 2 MB PSRAM, 4 MB Flash, SD | ✅ SD | ✅ | ✅ | ✅ | 16 | 1000 / 500 |
| LILYGO T-Beam | ESP32, 8 MB PSRAM, 4 MB Flash | ❌ | ✅ | ✅ | ✅ Ladechip | 16 | 1000 / 500 |
| Heltec V3 | ESP32-S3, 8 MB Flash | ✅ Flash | ⚠️ ¹ | ⚠️ ¹ | ❌ | 8 | 160 / 24 |
| Heltec V2 | ESP32, 8 MB Flash | ✅ Flash | ❌ ¹ | 🌐 ² | ❌ | 8 | 160 / 24 |
| LILYGO T3 V1.6 / V1.6.1 (auch TCXO) | ESP32, 4 MB Flash, SD | ✅ SD | ❌ ¹ | 🌐 ² | ✅ | 8 | 160 / 24 |
| TTGO LoRa32 V2.0 | ESP32, 4 MB Flash, SD | ✅ SD | ❌ ¹ | 🌐 ² | ❌ | 8 | 160 / 24 |
| LILYGO T3 V1.3 | ESP32, 4 MB Flash | ❌ | ❌ ¹ | 🌐 ² | ✅ | 8 | 160 / 24 |
| TTGO LoRa32 V1.0, Heltec V1 | ESP32, 4 MB Flash | ❌ | ❌ ¹ | 🌐 ² | ❌ | 8 | 160 / 24 |
| Eigenbau ESP32-S3 | je nach Modul | ✅ SD oder 8 MB Flash | mit PSRAM ✅, sonst ⚠️ ¹ | mit PSRAM ✅, sonst ⚠️ ¹ | ❌ | 16 mit PSRAM, sonst 8 | 1000 / 500 mit PSRAM, sonst 160 / 24 |
| Eigenbau ESP32 | je nach Modul | ✅ SD oder 8 MB Flash | ❌ ³ | 🌐 ² | ❌ | 16 mit PSRAM, sonst 8 | 1000 / 500 mit PSRAM, sonst 160 / 24 |

✅ vorhanden · ❌ nicht vorhanden · ⚠️ hängt vom freien Arbeitsspeicher ab · 🌐 über den Browser

Boards ohne Angabe zu PSRAM haben keinen.

Die Zahl der Geräte gilt für einen Suchlauf. Der Speicher dafür wird erst beim Start der Suche belegt und mit „Liste leeren“ wieder frei *(neu in 1.1.0)*.

¹ Verschlüsselte Verbindungen (TLS) brauchen rund 60 KB freien Arbeitsspeicher. Das Gerät prüft das beim Start. Auf einem klassischen ESP32 ohne PSRAM reicht es nicht. Was dein Board kann, zeigt die Weboberfläche unter System → Diagnose → „Funktionen dieser Firmware“, jeweils mit Grund.
² Das Gerät sucht nicht selbst nach Updates. Die Weboberfläche fragt über deinen Browser nach und spielt die Datei auf.
³ Die Firmware für selbst gebaute Geräte mit klassischem ESP32 enthält kein TLS. Ihr Programmbereich (1,81 MB) reicht dafür nicht und lässt sich per Update nicht vergrößern. E-Mail geht dort nur unverschlüsselt an einen Mailserver im eigenen Netz.
⁴ Seit 1.2.0. Bis 1.1.0 waren es auf jedem Board 8.

**Aufzeichnung** heißt: Telegramme und Tageswerte der eigenen Zähler landen auf der SD Karte oder im internen Flash. Ohne Aufzeichnung gibt es keinen Verbrauch je Tag und Monat, bei den Kosten nur Preis und Abrechnungsjahr aus dem Zählerstand zu Beginn, und eine Sicherung enthält keine Verbrauchshistorie. Zählerwechsel gehen trotzdem, nur gibt es keine Tageswerte, die weiterlaufen.

## Unterschiede aus der Praxis

**T3 V1.6** hat einen SD Slot, aber keinen PSRAM. Der Arbeitsspeicher ist knapp, deshalb kein TLS.

**Heltec V4** hat mehr Speicher (PSRAM, 16 MB Flash) und einen besseren Empfänger, aber keinen SD Slot. Aufgezeichnet wird im internen Flash, der Platz reicht für einige Wochen Telegramme, die Tageswerte bleiben länger. Mit der kleinen mitgelieferten Antenne empfängt er deutlich weniger als mit einer ordentlichen 868 MHz Antenne. Ein passendes [Gehäuse](gehaeuse/README.md) zum Selberdrucken gibt es in drei Varianten. Eine externe WLAN-Antenne geht beim V4 nur nach einem kleinen Lötumbau (0-Ω-Widerstand), siehe [dort](gehaeuse/README.md#wlan-antenne-nur-mit-umbau).

**Heltec V2 und V3** zeichnen ebenfalls im Flash auf. Mit 8 MB ist dort etwa halb so viel Platz wie beim V4.

**T-Beam** hat einen Ladechip (AXP192 oder AXP2101). Er liefert Akkuspannung, Ladestatus und USB-Spannung, beim AXP192 auch den Strom, beim AXP2101 einen geschätzten Ladestand in Prozent. Das GPS schaltet die Firmware ab.

**Akku über Spannungsteiler:** T3 V1.x, T3-S3 und Heltec V4 messen die Akkuspannung auf etwa ±3 % genau, ohne Prozentangabe. Zu sehen ist sie auf dem Dashboard, unter System, auf der Displayseite „Akku“ und per MQTT in Home Assistant.

## Weiter

* Pinbelegung, Quellen und Funk-Frontend des Heltec V4: [HARDWARE.md](HARDWARE.md)
* ESP32 mit eigenem Funkmodul: [Eigenbau](eigenbau.md)
* Installation: [Installation](installation.md)
