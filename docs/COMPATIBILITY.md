# Kompatibilität

Automatisch erzeugt von `tools/gen_catalog.py` – nicht von Hand ändern. Maschinenlesbar: [`docs/compat/catalog.json`](compat/catalog.json), im Gerät: `GET /api/v1/catalog/...`. Eine lesbare Liste nach Geräteart steht in [GERAETE.md](GERAETE.md).

Quelle der Erkennungsdaten: wmbusmeters `f502bf0fca` (nur Fakten: Herstellerkennung, Version, Gerätetyp; siehe [D21](dev/DECISIONS.md)). Herstellerliste: 1644 Einträge (DLMS-FLAG-Kennungen aus wmbusmeters, CC0, ergänzt um 53 neuere Kennungen aus dem DLMS-FLAG-Verzeichnis).

## Unterstützungsstufen

| Stufe | Bedeutung | Gerätefamilien |
|---|---|---|
| 1 | Hersteller bekannt | – |
| 2 | Gerätetyp erkannt | – |
| 3 | Gerätemodell identifiziert | 17 |
| 4 | Decoder implementiert | 50 |
| 5 | Decoder mit Referenztelegrammen getestet | 72 |
| 6 | Decoder mit realer Hardware verifiziert | 1 |

Stufe 1 und 2 gelten für jedes empfangene Gerät mit bekannter Herstellerkennung bzw. bekanntem Medium; sie hängen nicht von einer Gerätefamilie ab.

Stufe 5 heißt: Alle vollständigen Referenztelegramme der Familie liefern denselben Hauptwert wie wmbusmeters. Kompakttelegramme (CI 79/7B) wertet wMBusScope noch nicht aus, sie stehen in der Spalte Referenztest getrennt. Sitzt ein Zähler hinter einem Funkaufsatz (Gerätetyp 37), wird er wie bei wmbusmeters über die Kennung im langen Transportkopf erkannt.

## Gerätefamilien

| Familie | Modell | Klasse | Kennungen (Hersteller, Version, Typ) | Decoder | Stufe | Referenztest |
|---|---|---|---|---|---|---|
| `abbb23` | ABB B23 (Stromzähler) | electricity | ABB 20 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `actislink` | Sensus (WaterMeter) | water | ALK 04 07 | oms | 4 | 1 verschlüsselt ohne Schlüssel |
| `aerius` | Diehl Aerius (Gaszähler) | gas | DME 30 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `amiplus` | Apator Amiplus (Stromzähler) | electricity | APA 02 02, DEV 02 37, DEV 00 02, DEV 01 02, NES 03 02, APA 01 02 … | oms | 5 | 7/7 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `apator08` | Apator 08 (Wasserzähler) | water | APT 03 03, APT 0F 0F | none | 3 | 0/2 Hauptwerte = wmbusmeters |
| `apator162` | Apator AT-WMBUS-16-2 | water | APA 05 06, APA 05 07 | none | 3 | 0/9 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `apator172` | Apator AT-WMBUS-17-2 | water | APT 04 11 | none | 3 | 0/2 Hauptwerte = wmbusmeters |
| `apatoreitn` | Apator E-ITN 30 (Heizkostenverteiler) | heat_cost_allocator | APA 04 08, APT 04 08 | none | 3 | 0/3 Hauptwerte = wmbusmeters |
| `apatoreitn40` | Apator E-ITN 40 (Heizkostenverteiler) | heat_cost_allocator | APA 09 08, APA 0A 08, APA 0D 08, APA 0E 08, APT 09 08, APT 0A 08 … | none | 3 | 0/3 Hauptwerte = wmbusmeters |
| `apatorna1` | Apator NA-1 (Wasserzähler-Funkmodul) | water | APA 14 07 | none | 3 | 0/10 Hauptwerte = wmbusmeters |
| `aptmbusna` | Apator APT-MBUS-NA | water | APA 15 07 | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `aquastream` | Integra Aquastream | water | IMT 01 07, IMT 10 07 | oms | 5 | 2/2 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `aventieshca` | Aventies (HeatCostAllocationMeter) | heat_cost_allocator | AAA 55 08 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `aventieswm` | Aventies (WaterMeter) | water | AAA 25 07 | oms | 5 | 2/2 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `baylanheat` | Baylan (HeatMeter) | heat | BYL 40 04 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `bfw240radio` | BFW 240 Radio (Heizkostenverteiler) | heat_cost_allocator | BFW 02 08 | none | 3 | 0/6 Hauptwerte = wmbusmeters |
| `brunatawm` | ? (WaterMeter) | water | DWZ 01 06 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `c5isf` | Zenner C5-ISF (Wärme-/Kältezähler) | heat | ZRI 88 0D, ZRI 88 07, ZRI 88 04 | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `caltose` | Zenner (HeatCostAllocationMeter) | heat_cost_allocator | ZRI FC 08 | oms | 4 | 4 mit Testschlüssel entschlüsselt |
| `cma10w` | Elvaco CMa10w (Raumsensor) | room_sensor | ELV 03 1B | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `cma12w` | Elvaco CMa12w (Raumsensor) | room_sensor | ELV 20 1B, ELV 1F 1B | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `compact5` | Techem Compact V (Wärmezähler) | heat | TCH 45 04, TCH 45 C3, TCH 22 43, TCH 45 43, TCH 39 43 | none | 3 | 0/4 Hauptwerte = wmbusmeters |
| `cyblegas` | Itron Cyble (Gas) | gas | ITW 1E 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `develco` | Develco EMI (Stromzähler) | electricity | DEV 03 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `dme173` | Diehl (WaterMeter) | water | DME 63 07 | oms | 4 | 2 verschlüsselt ohne Schlüssel |
| `dme_07` | Diehl (WaterMeter) | water | DME 7B 07 | oms | 5 | 4/4 Hauptwerte = wmbusmeters |
| `ebeco500` | Ebeco (ElectricityMeter) | electricity | EBE 01 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `ebzwmbe` | eBZ DD3 wMB-E (Stromzähler) | electricity | EBZ 01 02 | oms | 4 | 2 verschlüsselt ohne Schlüssel; 2 über Funkaufsatz erkannt |
| `ehzp` | EMH eHZ-P (Stromzähler) | electricity | EMH 02 02, EMH 00 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 verschlüsselt ohne Schlüssel |
| `ei6500` | Ei Electronics Ei6500-OMS (Rauchwarnmelder) | smoke_detector | EIE 0C 1A | ei_smoke | 5 | Einzelwerte geprüft |
| `elf` | Apator Elf (Wärmezähler) | heat | APA 40 04 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `elf2` | Apator Elf 2 (Wärmezähler) | heat | APA 42 04, APA 42 0C, APA 42 0D | oms | 4 | 1 mit Testschlüssel entschlüsselt |
| `elster` | Elster BK-G (Gaszähler) | gas | ELS 81 03, ELS 40 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 verschlüsselt ohne Schlüssel; 2 über Funkaufsatz erkannt |
| `eltako` | Eltako (ElectricityMeter) | electricity | ELT 01 02 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `elvsense` | Elvaco ElvSense (Raumsensor) | room_sensor | ELV 50 1B, ELV 51 1B, ELV 52 1B, ELV 53 1B, ELV 54 1B | oms | 4 | 3 Telegramme, kein Vergleichswert |
| `em24` | Carlo Gavazzi EM24 (Stromzähler) | electricity | KAM 33 02, GAV 00 02 | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `emerlin868` | Elster Merlin 868 (Wasserzähler-Funkmodul) | water | ELR 11 37, ELR 12 37 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 verschlüsselt ohne Schlüssel |
| `enercal` | GWF Enercal (Wärmezähler) | heat | GWF 08 04 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `engelmann_faw` | Engelmann FAW (Wasserzähler) | water | EFE 00 07 | oms | 4 | 1 über Funkaufsatz erkannt |
| `esyswm` | EasyMeter ESYS-WM (Stromzähler-Funkmodul) | electricity | ESY 30 37, ESY 11 02 | oms | 4 | 2 Telegramme (Test nicht gelaufen) |
| `eurisii` | Innotas Euris II (Heizkostenverteiler) | heat_cost_allocator | INE 55 08, RAM 55 08 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `ev200` | Elster EV200 (Wasserzähler-Funkmodul) | water | ELR 0D 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `evo868` | Maddalena EVO 868 (Wasserzähler-Funkmodul) | water | MAD 50 06, MAD 50 07, MAD 50 16 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `fhkvdataiii` | Techem FHKV data III (Heizkostenverteiler) | heat_cost_allocator | TCH 69 80, TCH 94 80 | techem_fhkv3 | 5 | 4/4 Hauptwerte = wmbusmeters |
| `fhkvdataiv` | Techem FHKV data IV (Heizkostenverteiler) | heat_cost_allocator | TCH 69 08, TCH 6A 08, TCH 94 08 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 verschlüsselt ohne Schlüssel; 1 mit Testschlüssel entschlüsselt |
| `fiowater` | Pietro Fiorentini (WaterMeter) | water | FIO 01 07 | oms | 4 | 2 verschlüsselt ohne Schlüssel |
| `gransystems` | Gran-System-S (ElectricityMeter) | electricity | GSS 01 02 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `gwfgas` | GWF Gaszähler | gas | GWF 3C 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `gwfwater` | GWF Wasserzähler | water | GWF 01 0E, GWF 3C 07 | oms | 5 | 3/3 Hauptwerte = wmbusmeters; 2 über Funkaufsatz erkannt |
| `hagersmoke` | Hager Rauchwarnmelder | smoke_detector | HAG 18 1A | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `hcae2` | Engelmann HCA e2 (Heizkostenverteiler) | heat_cost_allocator | EFE 31 08, EFE 29 08, EFE 25 08 | oms | 5 | 7/7 Hauptwerte = wmbusmeters |
| `hydrocalm3` | BMeters Hydrocal-M3 (Wärmezähler) | heat | BMT 0B 0D | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `hydrocalm4` | BMeters Hydrocal-M4 (Wärme-/Kältezähler) | heat_cooling | BMT 1A 0D | oms | 4 | 5 Telegramme, kein Vergleichswert |
| `hydroclimav2` | BMeters Hydroclima (Heizkostenverteiler) | heat_cost_allocator | BMP 53 08, BMP 85 08 | none | 3 | 3 Telegramme, kein Vergleichswert |
| `hydroclimav34` | BMeters Hydroclima V3/V4 (Heizkostenverteiler) | heat_cost_allocator | BMP 34 08 | none | 3 | 2 Telegramme, kein Vergleichswert |
| `hydrodigit` | BMeters Hydrodigit (Wasserzähler) | water | BMT 13 06, BMT 17 06, BMT 13 07, BMT 15 07, BMT 17 07 | oms | 5 | 7/7 Hauptwerte = wmbusmeters |
| `hydrus` | Diehl Hydrus (Ultraschall-Wasserzähler) | water | DME 70 07, DME 75 07, DME 76 07, HYD 24 07, HYD 8B 07, HYD 8B 06 … | oms | 5 | 2/2 Hauptwerte = wmbusmeters; 6 verschlüsselt ohne Schlüssel; 1 über Funkaufsatz erkannt |
| `iem3000` | Schneider Electric iEM3000 (Stromzähler) | electricity | SEC 13 02, SEC 15 02, SEC 18 02 | oms | 4 | 13 Telegramme, kein Vergleichswert |
| `ime` | ? (ElectricityMeter) | electricity | IME 66 02 | oms | 4 | 4 Telegramme, kein Vergleichswert |
| `iometer` | IOmeter (Stromzähler-Lesekopf) | electricity | IOM 01 37 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `iperl` | Sensus iPERL (Wasserzähler) | water | SEN 68 06, SEN 0B 07, SEN 68 07, SEN 7C 07 | oms | 5 | 4/4 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `istaheat` | ista Wärmezähler | heat | IST A9 04, IST A9 0C | oms | 4 | 3 verschlüsselt ohne Schlüssel |
| `istawater` | ista Wasserzähler | water | IST 31 07, IST 33 07 | oms | 4 | 2 verschlüsselt ohne Schlüssel |
| `itron` | Itron Wasserzähler | water | ITW 00 07, ITW 03 07, ITW 33 07, ITW 00 16 | oms | 5 | 4/4 Hauptwerte = wmbusmeters |
| `itronhca` | Itron Heizkostenverteiler | heat_cost_allocator | ITW 00 08 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `itronheat` | Itron Wärmezähler | heat | ITW 00 04, ITW 07 0D | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `iwmtx5` | BMeters IWM-TX5 (Wasserzähler-Funkmodul) | water | BMT 18 07, BMT 18 06 | oms | 5 | 3/3 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `izarv2` | Diehl/Sappel IZAR RC (Wasserzähler-Funkmodul, PRIOS) | water | HYD 85 07, SAP * 15, SAP * 04, SAP 00 07, DME 78 07, DME 78 06 … | diehl_izar | 5 | 6/6 Hauptwerte = wmbusmeters; Einzelwerte geprüft |
| `janzeregister` | Janz (WaterMeter) | water | JGF 10 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `joyh100` | Joy Technology (HeatCostAllocationMeter) | heat_cost_allocator | JOY 0B 08, JOY 0C 08 | oms | 4 | 2 mit Testschlüssel entschlüsselt |
| `kaden` | ? (HeatCostAllocationMeter) | heat_cost_allocator | VIP 1E 08 | oms | 4 | 2 mit Testschlüssel entschlüsselt |
| `kadenwater` | Ecomess (WaterMeter) | water | KDN 01 07, VIP 01 07, ECM 01 07 | oms | 5 | 5/5 Hauptwerte = wmbusmeters; 5 mit Testschlüssel entschlüsselt |
| `kamheat` | Kamstrup Multical (Wärmezähler) | heat | KAM 30 04, KAM 30 0D, KAM 30 0C, KAM 40 04, KAM 40 0C, KAM 40 0D … | oms | 5 | 15/15 Hauptwerte = wmbusmeters; 5 Kompakttelegramme nicht ausgewertet |
| `kampress` | Kamstrup Drucksensor | pressure | KAM 01 18 | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `kamwater` | Kamstrup Multical 21 / flowIQ (Wasserzähler) | water | KAM 1B 06, KAM 1B 16, KAW 3A 16, KAW 3C 16, KAW 3C 06, KAM 1D 16 … | oms | 3 | 4/6 Hauptwerte = wmbusmeters; 4 Kompakttelegramme nicht ausgewertet |
| `kayonwater` | Kayon (WaterMeter) | water | KYN 01 07 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `lansendw` | Lansen Tür-/Fensterkontakt | door_window | LAS 07 1D | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `lansenpu` | Lansen Impulszähler | pulse_counter | LAS 14 00, LAS 1B 00, LAS 0B 02 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `lansenrp` | Lansen Repeater | repeater | LAS 0B 32 | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `lansensm` | Lansen Rauchwarnmelder | smoke_detector | LAS 03 1A | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `lansenth` | Lansen Temperatur-/Feuchtesensor | room_sensor | LAS 07 1B, LAS 09 1B | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `lse_07_17` | QUNDIS/Landis+Gyr (LSE) Wasserzähler | water | LSE 18 06, LSE D8 06, LSE 18 07, LSE 16 07, LSE 17 07, LSE D8 07 … | oms | 5 | 5/5 Hauptwerte = wmbusmeters |
| `lse_08` | QUNDIS/Landis+Gyr (LSE) Heizkostenverteiler | heat_cost_allocator | LSE 01 08 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `maddalena` | Maddalena Wasserzähler | water | MAD 01 07, MAD 01 06, MAD 04 07, MAD 88 07 | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `metronahca` | Brunata-Metrona Heizkostenverteiler | heat_cost_allocator | MWU 02 08 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `microclima` | Maddalena Microclima (Wärmezähler) | heat | MAD 00 04, MAD 00 0C, MAD 00 0D | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `minomess` | Zenner/Minol Minomess (Wasserzähler) | water | ZRI 00 07, ZRI 00 16, ZRI 01 16, ZRI 01 06 | oms | 5 | 5/5 Hauptwerte = wmbusmeters; 5 über Funkaufsatz erkannt |
| `mkradio3` | Techem MK Radio 3 (Wasserzähler-Funkmodul) | water | TCH 74 62, TCH 74 72 | techem_mkradio3 | 5 | 4/4 Hauptwerte = wmbusmeters; Einzelwerte geprüft |
| `mkradio3a` | Techem MK Radio 3a (Wasserzähler-Funkmodul) | water | TCH 50 72 | none | 3 | 0/1 Hauptwerte = wmbusmeters |
| `mkradio4` | Techem MK Radio 4 (Wasserzähler-Funkmodul) | water | TCH 95 62, TCH 70 62, TCH 95 72, TCH 70 72 | techem_mkradio4 | 5 | 1/1 Hauptwerte = wmbusmeters |
| `mkradio4a` | Techem MK Radio 4a (Wasserzähler-Funkmodul) | water | HYD FE 06 | oms | 4 | 2 über Funkaufsatz erkannt |
| `munia` | Weptech Munia (Temperatur-/Feuchtesensor) | room_sensor | WEP 02 1B, WEP 04 1B | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `nemo` | ? (ElectricityMeter) | electricity | IME 1D 02 | oms | 4 | 3 Telegramme, kein Vergleichswert |
| `nzr` | NZR (ElectricityMeter) | electricity | NZR 00 02 | oms | 4 | 3 Telegramme, kein Vergleichswert |
| `nzr_dhz_5_63` | ? (ElectricityMeter) | electricity | NZR 01 02 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `omnipower` | Kamstrup Omnipower (Stromzähler) | electricity | KAM 30 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 Kompakttelegramme nicht ausgewertet |
| `op041a` | Apator OP-041-A (Wasserzähler) | water | APA 1A 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `padpulsm2` | Relay PadPuls M2 (Impulszähler) | pulse_counter | REL 50 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `picoflux` | Ecomess (WaterMeter) | water | ECM 05 07 | oms | 5 | 3/3 Hauptwerte = wmbusmeters; 3 mit Testschlüssel entschlüsselt |
| `piigth` | PiiGAB (TempHygroMeter) | room_sensor | PII 01 1B | oms | 4 | 2 Telegramme, kein Vergleichswert |
| `piktemp` | pikkerton (TempHygroMeter) | room_sensor | PIK 11 1F | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `pikvolt` | pikkerton (VoltageSensor) | voltage_sensor | PIK 11 1E | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `pipersberggas` | Pipersberg (GasMeter) | gas | PIP 3A 03, PIP 00 03 | oms | 4 | 1 verschlüsselt ohne Schlüssel; 2 über Funkaufsatz erkannt |
| `pollucomf` | Sensus PolluCom F (Wärmezähler) | heat | SEN 1D 04 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `q400` | Axioma Q400 (Wasserzähler) | water | AXI 01 07, AXI 10 07, AXI 20 07 | oms | 5 | 5/5 Hauptwerte = wmbusmeters |
| `qcaloric` | QUNDIS Q caloric (Heizkostenverteiler) | heat_cost_allocator | LSE 34 08, LSE 2C 08, QDS 33 08, LSE 35 08, QDS 35 08, QDS 34 08 … | qds_walkby | 5 | 10/10 Hauptwerte = wmbusmeters |
| `qheat_55_us` | Landis+Gyr/QUNDIS Q heat 5.5 US (Wärmezähler) | heat | LUG 07 04, LUG 0A 04 | oms | 5 | 4/4 Hauptwerte = wmbusmeters |
| `qheatv2` | QUNDIS Q heat 5.5 (Wärmezähler) | heat | QDS 23 04, QDS 3F 04, LSE 23 0C, LSE 1A 0C, QDS 23 37, QDS 3C 04 … | qds_walkby | 5 | 14/14 Hauptwerte = wmbusmeters; 2 mit Testschlüssel entschlüsselt |
| `qsmoke` | QUNDIS Q smoke (Rauchwarnmelder) | smoke_detector | QDS 21 1A, QDS 22 1A, QDS 23 1A, LSE 21 1A, LSE 23 1A | oms | 4 | 3 Telegramme, kein Vergleichswert |
| `qualcosonic` | Axioma Qalcosonic (Wärme-/Kältezähler) | heat_cooling | AXI 0B 0D, AXI 0C 0D | oms | 5 | 3/3 Hauptwerte = wmbusmeters |
| `qwaterv2` | QUNDIS Q water 5.5 (Wasserzähler) | water | QDS 33 37, QDS 33 06, QDS 35 06, QDS 35 07, QDS 35 37, QDS 16 06 … | qds_walkby | 6 | 21/22 Hauptwerte = wmbusmeters; 2 mit Testschlüssel entschlüsselt |
| `relhca` | Relay Heizkostenverteiler | heat_cost_allocator | REL 41 00 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `rfmamb` | BMeters RFM-AMB (Raumsensor) | room_sensor | BMT 10 1B | oms | 4 | 1 mit Testschlüssel entschlüsselt |
| `rfmtx1` | BMeters RFM-TX1 (Wasserzähler-Funkmodul) | water | BMT 05 07 | none | 3 | 0/1 Hauptwerte = wmbusmeters |
| `sanxing` | Sanxing (ElectricityMeter) | electricity | KPL 01 02 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `sensostar` | Engelmann SensoStar (Wärmezähler) | heat | EFE 00 04, EFE 00 0D, EFE 01 04 | oms | 3 | 4/5 Hauptwerte = wmbusmeters; 2 Kompakttelegramme nicht ausgewertet |
| `sharky` | Diehl Sharky 775 (Wärmezähler) | heat | HYD 20 04, HYD 2F 04, HYD 53 04, DME 40 04 | oms | 5 | 2/2 Hauptwerte = wmbusmeters; 2 verschlüsselt ohne Schlüssel; 1 über Funkaufsatz erkannt |
| `sharky774` | Diehl Sharky 774 (Wärmezähler) | heat | DME 41 04, DME 40 0C, DME 41 0D, DME 41 0C | oms | 5 | 5/5 Hauptwerte = wmbusmeters; 1 verschlüsselt ohne Schlüssel |
| `sontex868` | Sontex 868 (Heizkostenverteiler) | heat_cost_allocator | SON 16 08 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `sontexwater` | Sontex Wasserzähler | water | SON 48 06 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `supercal` | Sontex Supercal (Wärmezähler) | heat | SON 1B 04 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `supercom587` | Sontex Supercom 587 (Funkmodul) | water | SON 3C 06, SON 3C 07 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `telmetricsmart` | Brunata-Metrona Telmetric (Heizkostenverteiler) | heat_cost_allocator | MWU 12 08 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `topaseskr` | Integra/Amtec Topas ES KR (Wasserzähler) | water | AMT F1 06, AMT F1 07 | oms | 5 | 2/2 Hauptwerte = wmbusmeters |
| `topaseskr2` | Integra Topas ES KR (Wasserzähler) | water | IMT F2 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `trinnityheat` | Deltamess (HeatMeter) | heat | TNT 00 04 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `tsd2` | Techem TSD2 (Rauchwarnmelder) | smoke_detector | TCH 76 F0 | none | 3 | 5 Telegramme, kein Vergleichswert |
| `uiws` | Zenner (WaterMeter) | water | ZRI 99 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `ultraheat` | Landis+Gyr Ultraheat (Wärmezähler) | heat | LUG 04 04 | oms | 4 | 4 Telegramme, kein Vergleichswert |
| `ultrimisv2` | Apator Ultrimis (Wasserzähler) | water | APA 01 16, APA 20 16 | oms | 5 | 5/5 Hauptwerte = wmbusmeters; 2 verschlüsselt ohne Schlüssel |
| `unismart` | Apator Metrix Unismart (Gaszähler) | gas | AMX 01 03 | oms | 5 | 1/1 Hauptwerte = wmbusmeters; 1 mit Testschlüssel entschlüsselt |
| `vario411` | Techem Vario 4 Typ 4.1.1 (Wärmezähler) | heat | TCH 28 04 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `vario451` | Techem Vario 4 Typ 4.5.1 (Wärmezähler) | heat | TCH 27 04, TCH 27 C3 | none | 3 | 0/1 Hauptwerte = wmbusmeters |
| `vario451mid` | Techem Vario 4 Typ 4.5.1 MID (Wärmezähler) | heat | TCH 17 04 | oms | 4 | 1 verschlüsselt ohne Schlüssel |
| `waterstarm` | DWZ/Engelmann Waterstar M (Wasserzähler) | water | DWZ 00 06, DWZ 02 06, DWZ 02 07, EFE 03 07, EFE 70 07, DWZ 00 07 | oms | 5 | 8/8 Hauptwerte = wmbusmeters; 3 mit Testschlüssel entschlüsselt |
| `watertech` | Watertech (WaterMeter) | water | WTT 59 07 | oms | 5 | 1/1 Hauptwerte = wmbusmeters |
| `weh_07` | Wehrle Wasserzähler | water | WEH FE 07, WEH 03 07, WEH 04 07, WEH 04 06 | oms | 5 | 4/4 Hauptwerte = wmbusmeters; 1 über Funkaufsatz erkannt |
| `werhlemodwm` | ? (WaterMeter) | water | WZG 03 16 | oms | 4 | 1 Telegramme, kein Vergleichswert |
| `xeeny` | XEE Technology (ElectricityMeter) | electricity | XEE 02 37 | oms | 4 | 3 verschlüsselt ohne Schlüssel |
| `zenner0b` | Zenner Wasserzähler (Typ 0B) | water | ZRI 0B 16 | none | 3 | 0/2 Hauptwerte = wmbusmeters |
