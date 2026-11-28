# Schaltplan (Rev. A)

Schaltplan des Controllers als PDF, A4 quer, 6 Blätter, erzeugt aus den KiCad-Quellen in `Pcb_Controller/`.
**Nicht von Hand ändern**: Änderungen im Schaltplan machen und neu exportieren.

| Blatt | Nr. | Datei | Inhalt |
| --- | --- | --- | --- |
| 1 | BX-SCH-100 | `BekantX.kicad_sch` | Übersicht (Root), Blattverbindungen |
| 2 | BX-SCH-140 | `hmi.kicad_sch` | Tasten, OLED, EEPROM |
| 3 | BX-SCH-120 | `microcontroller.kicad_sch` | STM32G0B1 (Primary), LIN, SPI zum Sekundär |
| 4 | BX-SCH-150 | `wifi.kicad_sch` | ESP32-C3 (Sekundär, optional) |
| 5 | BX-SCH-130 | `Connector.kicad_sch` | Steckverbinder |
| 6 | BX-SCH-110 | `powerSupply.kicad_sch` | Spannungsversorgung |

Die Nummer steht im Titelblock jedes Blattes (Kommentar 1). Die Seitenreihenfolge im PDF gibt KiCad vor (laut Export oben); die Nummern BX-SCH-1x0 sind davon unabhängig.

Neu erzeugen:

```powershell
& "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" sch export pdf -o Docs/Schaltplan/BekantX_Schaltplan.pdf Pcb_Controller/BekantX.kicad_sch
```

## Grenzen
- ERC: 0 Fehler, 27 Warnungen (26 winzige offene Leitungsenden unter 0.2 mm, 1 Symbol-Bibliotheks-Hinweis zur nicht eingerichteten Bibliothek «Lyft» für U7), nicht einzeln nachgeprüft. Das Label `SWO` ist entfernt, J2 Pin 6 ist als nicht angeschlossen markiert.
- LIN-Spannung, Versorgung und Pinbelegung des Tisch-Steckers sind `ASSUMPTION` und am echten Tisch nicht gemessen (siehe `Vault/Offene Punkte.md`).
- Das PDF wurde nur stichprobenartig angesehen (Blatt 5), nicht Blatt für Blatt geprüft.
- `Pcb_Controller/mastersheet.kicad_sch` gehört nicht zur Hierarchie und ist nicht im PDF.
