<div align="center">

# BekantX

**An open replacement controller for the IKEA BEKANT standing desk, with its schematic, PCB layout and enclosure designed by an AI (Claude) under human review.**

[![Hardware: CERN-OHL-S-2.0](https://img.shields.io/badge/hardware-CERN--OHL--S--2.0-blue)](LICENSE)
[![Software: GPL-3.0](https://img.shields.io/badge/software-GPL--3.0-blue)](LICENSES/GPL-3.0-or-later.txt)
[![Docs: CC BY-SA 4.0](https://img.shields.io/badge/docs-CC%20BY--SA%204.0-blue)](LICENSES/CC-BY-SA-4.0.txt)
[![KiCad 10](https://img.shields.io/badge/KiCad-10-314cb0)](https://www.kicad.org/)
[![Status: prototype](https://img.shields.io/badge/status-prototype%2C%20not%20yet%20built-orange)](#status)

<img src="Docs/bilder/assembly_open.png" alt="BekantX controller board in the open 3D-printed enclosure (render of the CAD models)" width="860">

</div>

---

## What this is

BekantX replaces the button box of an IKEA BEKANT sit/stand desk with a custom controller. It provides memory
positions, limits, obstruction detection and a small OLED display. It works on its own: no network, no cloud, no app.

> [!IMPORTANT]
> On 2026-12-19 the optional ESP32-C3 (Wi-Fi, MQTT, Home Assistant) was removed to focus on desk control. The last
> state with it is in the tag [`archive/with-esp32`](https://github.com/MootSeeker/BekantX/tree/archive/with-esp32).
> Pictures and PDFs may still show Rev. A of the board until Rev. B is finished.

The project is also an **experiment**: how far can an AI model take real hardware design? The schematic changes,
the component placement, the 6-layer PCB layout, the parametric 3D-printed enclosure and the fit checks between
board and case were done by [Claude](https://www.anthropic.com/claude) through
[Claude Code](https://claude.com/claude-code). It worked with scripts and the KiCad and build123d APIs, not
through a GUI. A human set the requirements, made the decisions, reviewed every pull request, and printed and
tested the parts.

> [!NOTE]
> Part of the point is to be honest about the results. Every pull request lists what was verified (ERC, DRC,
> fit check, renders) and what was not. Open findings are tracked in the project notes in
> [`Vault/`](Vault/00%20Index.md).

## Highlights

- **One controller, safety first.** An STM32G0B1 owns the LIN bus to the desk, motion, every safety rule, the
  buttons and the display. When in doubt it stops.
- **One 6-layer board.** 129 × 38 mm, one track direction per layer: F.Cu vertical, In1 (+3V3 and VCC area),
  In2 horizontal, In3 vertical, In4 (solid GND), B.Cu horizontal. Routed with Freerouting, tuned by parameter
  sweeps, then finished by scripts: tracks through pad and via centres, only 45° corners, via teardrops, short
  supply stubs to the planes and large GND pours on the outer layers that are cut as little as possible.
- **Parametric enclosure.** Built in [build123d](https://github.com/gumyr/build123d), with every dimension a
  named parameter. The board outline, mounting holes, buttons and display position are exported from the
  enclosure model to the PCB (`CAD/board_interface.json`), and the board STEP is checked against the case for
  collisions.
- **Tested logic.** The firmware core runs on a PC against a simulated desk with switchable faults.
- **Reproducible.** Every layout step is a script in [`tools/pcb/`](tools/pcb). The design rules, decisions
  and open points are documented in the vault.

## Gallery

<table>
  <tr>
    <td align="center"><img src="Docs/bilder/pcb_iso_top.png" alt="Board front side: six buttons, OLED connector, status LEDs" width="100%"><br><sub>Front side: six buttons, OLED connector, status LEDs, title block with QR code</sub></td>
    <td align="center"><img src="Docs/bilder/pcb_iso_bottom.png" alt="Board back side: input protection, regulators, STM32G0B1, ESP32-C3, USB-C" width="100%"><br><sub>Back side: input protection and regulators, STM32G0B1, ESP32-C3 with chip antenna, USB-C</sub></td>
  </tr>
  <tr>
    <td align="center"><img src="Docs/bilder/assembly_exploded.png" alt="Board in the case with the lid lifted off (render)" width="100%"><br><sub>Board, case and lid (render of the CAD models)</sub></td>
    <td align="center"><img src="Docs/bilder/BekantX%20Controller-Geh%C3%A4use-1.png" alt="The printed enclosure r3" width="100%"><br><sub>Enclosure r3, printed in PLA (without keypad and board)</sub></td>
  </tr>
</table>

## Architecture

```mermaid
flowchart TB
    desk["IKEA BEKANT motor controller"]
    subgraph board["BekantX controller board"]
        direction TB
        hmi["6 buttons, 1.29 in OLED, RGB LED"]
        stm["STM32G0B1<br/>LIN, motion, limits, safety, memory"]
    end
    hmi --- stm
    stm <-- "LIN (TLIN1027)" --> desk
```

| Document | Content |
| --- | --- |
| [Requirements](Docs/description.md) | Goals, functional and safety requirements (SR-001 … SR-007) |
| [Architecture](Docs/architecture.md) | Responsibilities, state ownership, interfaces |
| [BEKANT LIN protocol](Docs/bekant-lin-protocol.md) | What is known about the desk's LIN bus |
| [Assembly guide](Docs/Montageanleitung.md) | Printing, keypad, display, board, lid and mounting under the desktop (German); English PDF: [BekantX_Assembly_Guide.pdf](Docs/BekantX_Assembly_Guide.pdf) |
| [Bill of materials](Docs/BekantX_Bill_of_Materials.pdf) | 127 board placements (6 not populated) and the parts outside the PCB |
| [Enclosure drawings](Docs/Zeichnungen/README.md) | Dimensioned 2D drawings of the enclosure (A3, German): assembly, case, lid, keypad; PDF and DXF |
| [Renderings and photos](Docs/bilder/README.md) | Board and enclosure renders, photos of the printed case |
| [`Docs/datasheets/`](Docs/datasheets) | Third-party datasheets (display, LMR51610), see [LICENSES](LICENSES/README.md) |

## Hardware at a glance

| Block | Parts |
| --- | --- |
| MCU | STM32G0B1KB (QFN-32) |
| Desk interface | 3-pin connector (supply, GND, LIN), TLIN1027 LIN transceiver, fuse, TVS SMBJ33CA, reverse-polarity protection |
| Power | LV2862 buck to 12 V (LIN VSUP), LMR51610 buck to 3.3 V, USB-C supply as an alternative |
| USB | USB-C with ESD protection (USBLC6), directly to the STM32 |
| User interface | 6 × 6 mm tactile buttons, 1.29" OLED (CH1115) on a 16-pin FPC, RGB LED |
| Board | 6 layers, 1.6 mm (stackup ASSUMPTION, JLC06161H-2116 pattern, not yet checked with the fab), 0.15 / 0.15 mm rules, ENIG |

> [!WARNING]
> The desk's electrical interface (supply voltage, LIN levels, connector pinout) has **not been measured** on a
> real desk yet. Those parts of the design are marked `ASSUMPTION` and listed in
> [`Vault/Offene Punkte.md`](Vault/Offene%20Punkte.md). Do not connect this board to your desk before checking
> them.

## How the AI-driven design works

All the work happens in [Claude Code](https://claude.com/claude-code) against this repository:

- **Project memory**: [`CLAUDE.md`](CLAUDE.md) holds the rules (guardrails for electronics, mechanics, firmware
  and git). The Obsidian vault [`Vault/`](Vault/00%20Index.md) holds the *why*: decisions, status and open
  points. The vault is written in German.
- **Roles as skills**: architecture, schematic design, component selection, PCB design, mechanical CAD,
  firmware, tests, CI and fab export. Each is a skill in [`.claude/skills/`](.claude/skills).
- **Independent review**: read-only reviewer subagents (schematic, PCB, CAD, code) check every change without
  the author's bias. Their findings go into the pull request unchanged.
- **Hooks**: [`.claude/hooks/`](.claude/hooks) enforce the git rules and run ERC/DRC automatically after every
  edit to a KiCad file.
- **Layout pipeline** (KiCad 10 Python API, `pcbnew`):
  1. placement from the enclosure interface;
  2. Freerouting in two stages (power first, then signals), with parameter sweeps;
  3. a custom A* touch-up router;
  4. plane rework, pad-entry straightening and corner chamfering;
  5. supply stubs to the planes, GND pour stitching, the board outline, and the silkscreen with labels, logo and QR code;
  6. the move to 6 layers with one track direction per layer (fan-out, direction-constrained routing runs), 45°
     chamfers instead of 90° corners, via teardrops.

  Details: [`Vault/Toolchain.md`](Vault/Toolchain.md).
- **Mechanics**: [`CAD/src/bekantx_enclosure.py`](CAD/src/bekantx_enclosure.py) builds the case, lid and keypad,
  and exports STEP + STL. [`CAD/src/check_board_fit.py`](CAD/src/check_board_fit.py) checks the real board STEP
  against the case.

## Repository layout

```
CAD/              enclosure exports (STEP/STL), board STEP, board interface; sources in CAD/src
Docs/             requirements, architecture, protocols, assembly guide, bill of materials (PDF), enclosure drawings
  bilder/         renderings and photos
  datasheets/     third-party datasheets
Firmware/
  ST/             STM32 core logic and CubeMX project (pin assignment)
  contracts/      interfaces and parameters
  tests/          host tests with a simulated desk
Pcb_Controller/   KiCad 10 project: hierarchical schematic and 6-layer board
tools/pcb/        layout pipeline (placement, routing, touch-up, post-processing)
tools/sch/        scripted schematic edits
tools/docs/       PDF builders (bill of materials, assembly guide)
Vault/            project memory (Obsidian, German)
.claude/          skills, reviewer subagents and hooks for Claude Code
```

## Build and check

```bash
# KiCad 10: electrical and design rule checks, 3D export (Windows paths, see Vault/Toolchain.md)
kicad-cli sch erc --format json -o erc.json Pcb_Controller/BekantX.kicad_sch
kicad-cli pcb drc --schematic-parity --format json -o drc.json Pcb_Controller/BekantX.kicad_pcb
kicad-cli pcb export step --subst-models --user-origin 100x80mm -o CAD/BekantX_PCB.step Pcb_Controller/BekantX.kicad_pcb

# Enclosure (Python 3.13 with build123d) and fit check against the board
python CAD/src/bekantx_enclosure.py
python CAD/src/check_board_fit.py

# PDFs: bill of materials (KiCad's Python) and assembly guide (Python with Pillow); both print with Microsoft Edge
"C:/Program Files/KiCad/10.0/bin/python.exe" tools/docs/bom_pdf.py
python tools/docs/makerworld_pdf.py

# Firmware tests and lint (WSL Ubuntu)
wsl -d Ubuntu -- bash Firmware/tools/check.sh host
wsl -d Ubuntu -- bash Firmware/tools/check.sh lint
```

## Status

| Area | State |
| --- | --- |
| Requirements and architecture | done, see `Docs/` |
| Schematic | done; ERC 0 errors (28 old warnings) |
| PCB layout (6 layers) | done and reviewed in KiCad; DRC 0 errors, 0 unconnected, schematic parity OK; not yet manufactured |
| Enclosure r3 | printed (PLA); case and lid fit; fit check against the 6-layer board passes in CAD; final print in PETG pending |
| Bill of materials | 127 placements, 121 to populate; no supplier part numbers yet, J10 and Y1 without MPN |
| Assembly guide | written (German and English PDF); not yet tried with a populated board |
| STM32 firmware | LIN master, manual motion, fault handling and settings storage, tested on a PC only; target code, display and buttons are missing |
| Desk interface | **unverified**: to be measured on a real BEKANT |

The next steps are finishing Rev. B of the board, measuring the desk interface, ordering the first boards and writing
the hardware part of the STM32 firmware. The full list is in
[`Vault/Offene Punkte.md`](Vault/Offene%20Punkte.md).

## Safety and disclaimer

A standing desk is a heavy, motorised machine. BekantX is a hobby project without any certification. Anything
you build from it is at your own risk. Collision detection is heuristic and is no substitute for paying
attention.
"IKEA" and "BEKANT" are trademarks of Inter IKEA Systems B.V. This project is not affiliated with or endorsed
by IKEA.

## License

| Part | License |
| --- | --- |
| Hardware (`Pcb_Controller/`, `CAD/`) | [CERN-OHL-S-2.0](LICENSE) |
| Software (`Firmware/`, `tools/`, `CAD/src/`, `.claude/`) | [GPL-3.0-or-later](LICENSES/GPL-3.0-or-later.txt) |
| Documentation (`Docs/`, `Vault/`, this README) | [CC-BY-SA-4.0](LICENSES/CC-BY-SA-4.0.txt) |

Details and exceptions (third-party datasheets) are in [`LICENSES/README.md`](LICENSES/README.md).

## Acknowledgements

- [LYFT mk2](https://github.com/mgkoenig/lyft_mk2) by mgkoenig: the idea of a custom LIN controller for
  the BEKANT.
- [KiCad](https://www.kicad.org/), [Freerouting](https://github.com/freerouting/freerouting),
  and [build123d](https://github.com/gumyr/build123d).
- Designed with [Claude Code](https://claude.com/claude-code) by Anthropic, reviewed and built by
  [MootSeeker](https://github.com/MootSeeker).
