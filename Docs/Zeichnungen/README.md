# Gehäusezeichnungen (Rev. r4)

Bemasste 2D-Konstruktionszeichnungen des Gehäuses, A3 quer, Masse in mm, deutsch. Sie werden aus dem parametrischen
Modell `CAD/src/bekantx_enclosure.py` erzeugt (Ansichten per Projektion mit Verdeckt-Linien-Entfernung, Schnitte mit
Schraffur). **Nicht von Hand ändern**: Parameter im Skript ändern und neu erzeugen.

| Blatt | Nr. | Inhalt |
| --- | --- | --- |
| 1 | BX-ENC-100 | Zusammenbau: Schnitt durch den Stapel (Front, Taste, Platine, Deckel), Draufsicht, Schrägansicht, Details Schnapper und Scharnier, Stückliste, Einbauhöhen |
| 2 | BX-ENC-110 | Gehäuse, Ansichten: Vorderansicht, Innenseite, Seite, Arm in wahrer Grösse, Positionstabelle |
| 3 | BX-ENC-111 | Gehäuse, Schnitte A–A und B–B (2:1), Details D (Schnapp-Lippe), E (Scharniertasche), F (USB-C), G (Montageohr) |
| 4 | BX-ENC-120 | Deckel: Aussenseite, Unterseite, Schnitte A–A und B–B, Merkmalstabelle |
| 5 | BX-ENC-130 | Tastenmatte in Druckposition: Draufsicht, Rückenansicht, Schnitt durch eine Kappe |

Dateien: `BekantX_Zeichnungen.pdf` (alle Blätter), je Blatt `.svg` und `.dxf` (DXF R2010, Millimeter, Ebenen
`VISIBLE`, `HIDDEN`, `THIN`, `CENTER`, `BORDER`, `TEXT`, `HATCH`).

Neu erzeugen (braucht Microsoft Edge für das PDF):

```powershell
& "$env:USERPROFILE\.venvs\bekantx-cad\Scripts\python.exe" CAD/src/make_drawings.py
```

Ein einzelnes Blatt (`assembly`, `case_views`, `case_sections`, `lid`, `keypad`) landet in `build/drawings/`, nicht hier.

## Grenzen
- Allgemeintoleranz ± 0.2 mm ist ein Richtwert für den FDM-Druck, nicht gemessen. Die Spiele (Deckel 0.3, Schnapper, USB-C) sind Rechenwerte; gedruckt und für passend befunden ist nur Rev. 3 als Ganzes (r4 ist gleich bis auf das weggefallene zweite LED-Fenster).
- Platine und Bauteile im Zusammenbau sind Hüllkörper des Gehäuse-Skripts, nicht das Layout.
- Die Ansichten sind nach Beschriftung angeordnet, nicht streng nach der Projektionsmethode.
- DXF-Dateien sind mit `ezdxf` gelesen und geprüft, aber nicht in einem CAD-Programm geöffnet.
