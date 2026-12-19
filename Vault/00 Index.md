# BekantX Vault – Index

Wissensbasis (Obsidian-kompatibel, `[[Wikilinks]]`) für das Projekt **BekantX**: eine eigene Steuerung für den IKEA BEKANT Stehtisch (Custom-Elektronik, Firmware, Gehäuse).

Die normativen Specs bleiben in `Docs/`. Der Vault fasst zusammen, hält Entscheidungen und Status fest und wird laufend gepflegt.

## Navigation
- [[Projektüberblick]] – Vision, Ziele, Scope
- [[Architektur]] – ein Controller, Verantwortlichkeiten
- [[Hardware]] – PCBs, MCUs, Gehäuse
- [[Firmware STM32]] – einziger Controller (in Arbeit)
- [[Team-Briefing Firmware]] – gemeinsames Wissen für alle Firmware-Agents, zuerst lesen
- [[Protokolle]] – LIN (Tisch)
- [[Toolchain]] – KiCad-CLI/Python, build123d für Gehäuse
- [[Entscheidungen]] – Decision Log
  - [[Entscheid - Ein PCB]]
  - [[Entscheid - Nur Tischsteuerung]] (seit 2026-12-19 kein ESP32 mehr)
- [[Offene Punkte]] – Backlog / Risiken
- [[Changelog Vault]]

## Specs im Repo
- `Spec.md` – Projektziel, Fertig-Kriterien, Meilensteine (Anforderungen im Detail: `Docs/description.md`)
- `Docs/description.md` – Requirements (AR/FR/SR/NFR/IF/VC)
- `Docs/architecture.md`
- `Docs/bekant-lin-protocol.md`
- `Docs/Montageanleitung.md` (Zusammenbau, deutsch) und `Docs/BekantX_Assembly_Guide.pdf` (englisch, für MakerWorld)
- `Docs/BekantX_Bill_of_Materials.pdf` – Stückliste
- `Docs/Zeichnungen/` – bemasste Gehäusezeichnungen (PDF, SVG, DXF)
- `Docs/Schaltplan/` – Schaltplan-Dossier (PDF, 5 Blätter BX-SCH-100 bis 140)

## Repo-Struktur
```
CAD/            Gehäuse r4 (STEP/STL; r3 = gedruckter Stand), Board-STEP, board_interface.json; Quellen in CAD/src
Docs/           Specs, drawio, Montageanleitung (de), Assembly Guide (en, PDF), Stückliste (PDF); bilder/ (Renderings, Fotos), datasheets/
Firmware/ST/Bekanntx       STM32CubeMX (.ioc, Quelle der Pinbelegung)
Firmware/ST/core, contracts, tests   Firmware-Logik, Schnittstellen, Tests am PC
Pcb_Controller/ KiCad: die eine Platine (STM32, LIN, Power, HMI)
LICENSES/       Lizenztexte und Zuordnung (Hardware CERN-OHL-S, Software GPL-3.0, Doku CC BY-SA)
tools/          Layout-Pipeline (pcb), Schaltplan-Skripte (sch), PDF-Erzeugung (docs)
```
