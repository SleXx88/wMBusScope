# Eigenbau

[← Übersicht](README.md)

Statt eines fertigen Boards geht auch ein normaler ESP32 oder ESP32-S3 ab 4 MB Flash mit einem Funkmodul. Selbst kompilieren musst du nichts: Du flasht die Firmware `eigenbau-esp32` oder `eigenbau-esp32s3` über die [Installationsseite](https://slexx88.github.io/wMBusScope/installation/) und stellst Funkchip und Pins danach in der Weboberfläche unter „Funkmodul“ ein. Das Gerät prüft die Verdrahtung und sagt dir, welche Leitung nicht stimmt.

Display, Taste, LED und SD Karte sind möglich, aber nicht nötig.

## Funkmodule

| Funkchip | Stand |
|---|---|
| SX1276 | ✅ eigene Zähler empfangen (mit dem Funkchip eines T3 V1.6) |
| SX1262 | ✅ eigene Zähler empfangen (mit dem Funkchip eines Heltec V4) |
| CC1101 | ✅ eigene Zähler empfangen in C1 (Modul an einem ESP32). T1 noch nicht nachgewiesen |

Der CC1101 hat oft eine kleine Frequenzabweichung. Die Firmware misst sie und gleicht sie selbst aus.

> [!WARNING]
> * Das Funkmodul muss für **868 MHz** gebaut sein. Viele günstige CC1101 Module sind für 433 MHz. Die bestehen den Test des Geräts ebenfalls, empfangen aber fast nichts.
> * Funkmodule vertragen nur **3,3 V**. 5 V zerstören sie.
> * ESP32-C3, ESP32-S2 und ESP8266 gehen nicht.

## Verdrahtung

So schlägt es die Weboberfläche vor. Andere Pins sind möglich.

| Anschluss | ESP32 DevKit | ESP32-S3 DevKit |
|---|:---:|:---:|
| SCK, MISO, MOSI, CS | 18, 19, 23, 5 | 12, 13, 11, 10 |
| CC1101: GDO0 oder GDO2 | 4 | 9 |
| SX1276: RESET, DIO1 | 25, 26 | 14, 9 |
| SX1262: RESET, DIO1, BUSY | 25, 26, 27 | 14, 9, 21 |
| SD Karte (optional): SCK, MISO, MOSI, CS | 14, 33, 13, 32 | 5, 6, 4, 7 |

Pins, die das Gerät nicht zulässt, weil sie für Flash, PSRAM oder USB gebraucht werden, stehen mit allen Einstellungen für das Kommandozeilenwerkzeug in [HARDWARE.md](HARDWARE.md#eigenbau).

## Einrichtung

Ohne Display kann niemand ein Passwort ablesen. Die Eigenbau-Firmware öffnet deshalb beim ersten Start ein offenes WLAN. Wie es weitergeht, steht unter [Einrichtung](einrichtung.md#selbst-gebautes-gerät).

Was ein Eigenbau an Speicher mitbringt, entscheidet über Aufzeichnung, TLS und Online-Update. Die Übersicht steht unter [Boards](boards.md#was-geht-auf-welchem-board).

## CC1101 testen

Wer einen CC1101 hat und Rückmeldung zu seinem Modul geben möchte, findet eine Anleitung in [TEST_CC1101.md](TEST_CC1101.md).
