# Geräteliste

Automatisch erzeugt von `tools/gen_device_list.py` aus [`compat/catalog.json`](compat/catalog.json). Bitte nicht von Hand ändern.

wMBusScope kennt 140 Gerätefamilien von Wasser, Wärme und Stromzählern, Heizkostenverteilern, Rauchwarnmeldern und Sensoren. Für 123 davon gibt es einen Decoder, bei den übrigen erkennt es zumindest Hersteller und Modell.

**Wichtig:** Mit einem echten Gerät geprüft ist bisher nur der QUNDIS Q water 5.5 des Entwicklers. Alle anderen Einträge beruhen auf öffentlichen Testtelegrammen aus dem Projekt wmbusmeters (Stand `f502bf0fca`) oder auf dem allgemeinen OMS Decoder. Sie sollten funktionieren, sind aber im Funkbetrieb nicht nachgewiesen. Jede Rückmeldung zu einem eigenen Gerät hilft.

## So liest du die Liste

| Stand | Bedeutung | Familien |
|---|---|---|
| mit echtem Gerät geprüft | Empfangen und mit der Anzeige am Gerät verglichen | 1 |
| mit Testtelegrammen geprüft | Alle vollständigen Testtelegramme liefern denselben Wert wie wmbusmeters | 72 |
| Decoder vorhanden, ungeprüft | Werte werden gelesen, es gab aber keine Vergleichswerte | 50 |
| nur erkannt | Hersteller und Modell werden angezeigt, die Werte nicht oder nicht zuverlässig | 17 |

Unabhängig von dieser Liste zeigt wMBusScope bei jedem Gerät den Hersteller an, sofern die Kennung bekannt ist, und bei Standardtelegrammen nach OMS auch die Werte. Ein Gerät, das hier fehlt, kann also trotzdem funktionieren.

Verschlüsselte Geräte lassen sich nur mit dem eigenen Schlüssel lesen, den der Messdienst oder Vermieter herausgibt. Die Spalte Familie nennt den Namen, unter dem das Gerät auch in wmbusmeters geführt wird. Technische Einzelheiten wie Kennungen und Testergebnisse stehen in [COMPATIBILITY.md](COMPATIBILITY.md).

Übersicht: [Wasserzähler](#wasserzähler) (51) · [Wärme und Kältezähler](#wärme-und-kältezähler) (25) · [Heizkostenverteiler](#heizkostenverteiler) (20) · [Rauchwarnmelder](#rauchwarnmelder) (5) · [Stromzähler](#stromzähler) (19) · [Gaszähler](#gaszähler) (6) · [Sensoren und Sonstiges](#sensoren-und-sonstiges) (14)

## Wasserzähler

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Qundis | Q water 5.5 | **mit echtem Gerät geprüft** | teils verschlüsselt, dann Schlüssel nötig | `qwaterv2` |
| Apator | OP-041-A | mit Testtelegrammen geprüft |  | `op041a` |
| Apator | Ultrimis | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `ultrimisv2` |
| Aventies | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `aventieswm` |
| Axioma | Q400 | mit Testtelegrammen geprüft |  | `q400` |
| BMeters | Hydrodigit | mit Testtelegrammen geprüft |  | `hydrodigit` |
| BMeters | IWM-TX5 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `iwmtx5` |
| Diehl | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `dme_07` |
| Diehl | Hydrus (Ultraschall-Wasserzähler) | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig, auch hinter Funkaufsatz | `hydrus` |
| Diehl | Diehl/Sappel IZAR RC (Wasserzähler-Funkmodul, PRIOS) | mit Testtelegrammen geprüft | Werte nur für eigene, eingetragene Zähler | `izarv2` |
| Ecomess | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `kadenwater` |
| Ecomess | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `picoflux` |
| Elster | EV200 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft |  | `ev200` |
| Elster | Merlin 868 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `emerlin868` |
| GWF | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `gwfwater` |
| Integra | Aquastream | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `aquastream` |
| Integra | Topas ES KR | mit Testtelegrammen geprüft |  | `topaseskr2` |
| Integra | Integra/Amtec Topas ES KR | mit Testtelegrammen geprüft |  | `topaseskr` |
| Itron | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `itron` |
| Janz | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `janzeregister` |
| Kayon | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `kayonwater` |
| Lorenz (DWZ) | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `brunatawm` |
| Lorenz (DWZ) | DWZ/Engelmann Waterstar M | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `waterstarm` |
| Maddalena | EVO 868 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft |  | `evo868` |
| Maddalena | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `maddalena` |
| Qundis | QUNDIS/Landis+Gyr (LSE) Wasserzähler | mit Testtelegrammen geprüft |  | `lse_07_17` |
| Sensus | iPERL | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `iperl` |
| Sontex | Supercom 587 (Funkmodul) | mit Testtelegrammen geprüft |  | `supercom587` |
| Sontex | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `sontexwater` |
| Techem | MK Radio 3 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft |  | `mkradio3` |
| Techem | MK Radio 4 (Wasserzähler-Funkmodul) | mit Testtelegrammen geprüft |  | `mkradio4` |
| Watertech | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `watertech` |
| Wehrle | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `weh_07` |
| Zenner | Wasserzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `uiws` |
| Zenner | Zenner/Minol Minomess | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `minomess` |
| Apator | APT-MBUS-NA | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `aptmbusna` |
| Diehl | Wasserzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `dme173` |
| Engelmann | FAW | Decoder vorhanden, ungeprüft | auch hinter Funkaufsatz | `engelmann_faw` |
| Ista | Wasserzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `istawater` |
| Neumann Wasserzähler Glaubitz | Wasserzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `werhlemodwm` |
| Pietro Fiorentini | Wasserzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `fiowater` |
| Sensus | Wasserzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `actislink` |
| Techem | MK Radio 4a (Wasserzähler-Funkmodul) | Decoder vorhanden, ungeprüft | auch hinter Funkaufsatz | `mkradio4a` |
| Apator | Apator 08 | nur erkannt, Format herstellereigen |  | `apator08` |
| Apator | AT-WMBUS-16-2 | nur erkannt, Format herstellereigen | teils verschlüsselt, dann Schlüssel nötig | `apator162` |
| Apator | AT-WMBUS-17-2 | nur erkannt, Format herstellereigen |  | `apator172` |
| Apator | NA-1 (Wasserzähler-Funkmodul) | nur erkannt, Format herstellereigen |  | `apatorna1` |
| BMeters | RFM-TX1 (Wasserzähler-Funkmodul) | nur erkannt, Format herstellereigen |  | `rfmtx1` |
| Kamstrup | Multical 21 / flowIQ | erkannt, Werte noch unzuverlässig | Kurzform der Telegramme noch nicht lesbar, 4 von 6 Testwerten stimmen | `kamwater` |
| Techem | MK Radio 3a (Wasserzähler-Funkmodul) | nur erkannt, Format herstellereigen |  | `mkradio3a` |
| Zenner | Wasserzähler (Typ 0B) | nur erkannt, Format herstellereigen |  | `zenner0b` |

## Wärme und Kältezähler

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Apator | Elf | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `elf` |
| Axioma | Qalcosonic | mit Testtelegrammen geprüft |  | `qualcosonic` |
| Baylan | Wärmezähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `baylanheat` |
| Deltamess | Wärmezähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `trinnityheat` |
| Diehl | Sharky 774 | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `sharky774` |
| Diehl | Sharky 775 | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig, auch hinter Funkaufsatz | `sharky` |
| Itron | Wärmezähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `itronheat` |
| Kamstrup | Multical | mit Testtelegrammen geprüft | Kurzform der Telegramme noch nicht lesbar | `kamheat` |
| Landis+Gyr | Landis+Gyr/QUNDIS Q heat 5.5 US | mit Testtelegrammen geprüft |  | `qheat_55_us` |
| Maddalena | Microclima | mit Testtelegrammen geprüft |  | `microclima` |
| Qundis | Q heat 5.5 | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `qheatv2` |
| Sensus | PolluCom F | mit Testtelegrammen geprüft |  | `pollucomf` |
| Sontex | Supercal | mit Testtelegrammen geprüft |  | `supercal` |
| Zenner | C5-ISF | mit Testtelegrammen geprüft |  | `c5isf` |
| Apator | Elf 2 | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `elf2` |
| BMeters | Hydrocal-M3 | Decoder vorhanden, ungeprüft |  | `hydrocalm3` |
| BMeters | Hydrocal-M4 | Decoder vorhanden, ungeprüft |  | `hydrocalm4` |
| GWF | Enercal | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `enercal` |
| Ista | Wärmezähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `istaheat` |
| Landis+Gyr | Ultraheat | Decoder vorhanden, ungeprüft |  | `ultraheat` |
| Techem | Vario 4 Typ 4.1.1 | Decoder vorhanden, ungeprüft |  | `vario411` |
| Techem | Vario 4 Typ 4.5.1 MID | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `vario451mid` |
| Engelmann | SensoStar | erkannt, Werte noch unzuverlässig | Kurzform der Telegramme noch nicht lesbar, 4 von 5 Testwerten stimmen | `sensostar` |
| Techem | Compact V | nur erkannt, Format herstellereigen |  | `compact5` |
| Techem | Vario 4 Typ 4.5.1 | nur erkannt, Format herstellereigen |  | `vario451` |

## Heizkostenverteiler

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Aventies | Heizkostenverteiler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `aventieshca` |
| Engelmann | HCA e2 | mit Testtelegrammen geprüft |  | `hcae2` |
| Innotas | Euris II | mit Testtelegrammen geprüft |  | `eurisii` |
| Qundis | Q caloric | mit Testtelegrammen geprüft |  | `qcaloric` |
| Sontex | Sontex 868 | mit Testtelegrammen geprüft |  | `sontex868` |
| Techem | FHKV data III | mit Testtelegrammen geprüft |  | `fhkvdataiii` |
| Techem | FHKV data IV | mit Testtelegrammen geprüft | Verschlüsselung Modus 7 (Beta), Schlüssel nötig | `fhkvdataiv` |
| Brunata-Metrona | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft |  | `metronahca` |
| Brunata-Metrona | Telmetric | Decoder vorhanden, ungeprüft |  | `telmetricsmart` |
| Itron | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft |  | `itronhca` |
| Joy Technology | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `joyh100` |
| Qundis | QUNDIS/Landis+Gyr (LSE) Heizkostenverteiler | Decoder vorhanden, ungeprüft |  | `lse_08` |
| Relay | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `relhca` |
| VIPA CZ | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `kaden` |
| Zenner | Heizkostenverteiler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `caltose` |
| Apator | E-ITN 30 | nur erkannt, Format herstellereigen |  | `apatoreitn` |
| Apator | E-ITN 40 | nur erkannt, Format herstellereigen |  | `apatoreitn40` |
| BFW | BFW 240 Radio | nur erkannt, Format herstellereigen |  | `bfw240radio` |
| BMeters | Hydroclima | nur erkannt, Format herstellereigen |  | `hydroclimav2` |
| BMeters | Hydroclima V3/V4 | nur erkannt, Format herstellereigen |  | `hydroclimav34` |

## Rauchwarnmelder

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Ei Electronics | Ei6500-OMS | mit Testtelegrammen geprüft |  | `ei6500` |
| Hager | Rauchwarnmelder | Decoder vorhanden, ungeprüft | Verschlüsselung Modus 7 (Beta), Schlüssel nötig | `hagersmoke` |
| Lansen | Rauchwarnmelder | Decoder vorhanden, ungeprüft |  | `lansensm` |
| Qundis | Q smoke | Decoder vorhanden, ungeprüft |  | `qsmoke` |
| Techem | TSD2 | nur erkannt, Format herstellereigen |  | `tsd2` |

## Stromzähler

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| ABB | B23 | mit Testtelegrammen geprüft |  | `abbb23` |
| Apator | Amiplus | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `amiplus` |
| Carlo Gavazzi | EM24 | mit Testtelegrammen geprüft |  | `em24` |
| Develco | EMI | mit Testtelegrammen geprüft |  | `develco` |
| Ebeco | Stromzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `ebeco500` |
| EMH | eHZ-P | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `ehzp` |
| Gran-System-S | Stromzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft |  | `gransystems` |
| IOmeter | Stromzähler-Lesekopf | mit Testtelegrammen geprüft |  | `iometer` |
| Kamstrup | Omnipower | mit Testtelegrammen geprüft | Kurzform der Telegramme noch nicht lesbar | `omnipower` |
| Sanxing | Stromzähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `sanxing` |
| EasyMeter | ESYS-WM (Stromzähler-Funkmodul) | Decoder vorhanden, ungeprüft |  | `esyswm` |
| eBZ | DD3 wMB-E | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig, auch hinter Funkaufsatz | `ebzwmbe` |
| Eltako | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `eltako` |
| Fellows | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `ime` |
| Fellows | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `nemo` |
| NZR | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `nzr_dhz_5_63` |
| NZR | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `nzr` |
| Schneider Electric | iEM3000 | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `iem3000` |
| XEE Technology | Stromzähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Verschlüsselung Modus 7 (Beta), Schlüssel nötig | `xeeny` |

## Gaszähler

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Apator Metrix | Unismart | mit Testtelegrammen geprüft | teils verschlüsselt, dann Schlüssel nötig | `unismart` |
| Diehl | Aerius | mit Testtelegrammen geprüft |  | `aerius` |
| Elster | BK-G | mit Testtelegrammen geprüft | Verschlüsselung Modus 7 (Beta), Schlüssel nötig, auch hinter Funkaufsatz | `elster` |
| GWF | Gaszähler, Modell nicht näher bekannt | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `gwfgas` |
| Itron | Cyble | mit Testtelegrammen geprüft |  | `cyblegas` |
| Pipersberg | Gaszähler, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Verschlüsselung Modus 7 (Beta), Schlüssel nötig, auch hinter Funkaufsatz | `pipersberggas` |

## Sensoren und Sonstiges

| Hersteller | Gerät | Stand | Hinweis | Familie |
|---|---|---|---|---|
| Relay | PadPuls M2 (Impulszähler) | mit Testtelegrammen geprüft | auch hinter Funkaufsatz | `padpulsm2` |
| BMeters | RFM-AMB | Decoder vorhanden, ungeprüft | teils verschlüsselt, dann Schlüssel nötig | `rfmamb` |
| Elvaco | CMa10w | Decoder vorhanden, ungeprüft |  | `cma10w` |
| Elvaco | CMa12w | Decoder vorhanden, ungeprüft |  | `cma12w` |
| Elvaco | ElvSense | Decoder vorhanden, ungeprüft |  | `elvsense` |
| Kamstrup | Drucksensor | Decoder vorhanden, ungeprüft |  | `kampress` |
| Lansen | Impulszähler | Decoder vorhanden, ungeprüft |  | `lansenpu` |
| Lansen | Repeater | Decoder vorhanden, ungeprüft |  | `lansenrp` |
| Lansen | Temperatur-/Feuchtesensor | Decoder vorhanden, ungeprüft |  | `lansenth` |
| Lansen | Tür-/Fensterkontakt | Decoder vorhanden, ungeprüft |  | `lansendw` |
| PiiGAB | Temperatur und Feuchtesensor, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft | Testdaten nur vom Kabel M-Bus | `piigth` |
| pikkerton | Temperatur und Feuchtesensor, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft |  | `piktemp` |
| pikkerton | Spannungssensor, Modell nicht näher bekannt | Decoder vorhanden, ungeprüft |  | `pikvolt` |
| Weptech | Munia (Temperatur-/Feuchtesensor) | Decoder vorhanden, ungeprüft |  | `munia` |

## Dein Gerät fehlt oder läuft anders

Dann freue ich mich über ein [Issue](https://github.com/SleXx88/wMBusScope/issues) mit Hersteller und Modell vom Typenschild, der Zeile „Modell-Erkennung“ und einem Telegramm aus der Detailansicht der Live-Telegramme. Bitte nur Telegramme der eigenen Zähler schicken und den Schlüssel nie mitsenden. Wer bestätigen kann, dass der angezeigte Wert zur Anzeige am Gerät passt, hilft genauso: Dann wandert das Gerät in die Stufe „mit echtem Gerät geprüft“.
