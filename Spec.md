# BekantX: project goal specification

As of 2026-12-19: desk control only, the ESP32-C3 part was removed (last state: tag `archive/with-esp32`). This document says **what BekantX is meant to achieve and when it is done**.
The detailed, numbered requirements (AR, FR, SR, NFR, IF, VC) stay in [`Docs/description.md`](Docs/description.md).
If the two disagree, `Docs/description.md` wins and this file is corrected.

## 1. Goal

BekantX is an open replacement for the control box of the IKEA BEKANT sit/stand desk: one circuit board, its
firmware and a 3D-printed enclosure. It moves the desk safely from its own buttons, adds memory positions, limits,
obstruction detection and a display. It has no network connection.

The project has a second goal: to find out **how far AI-assisted hardware design can go**. An AI does the
schematic, PCB and CAD work through scripts. A human sets the requirements, makes the decisions, reviews the
results and tests the hardware.

## 2. Why

- The original control box has no memory positions and no height display.
- [LYFT mk2](https://github.com/mgkoenig/lyft_mk2) shows that a custom controller can drive the desk over its LIN
  bus. BekantX takes up that idea with its own hardware and concentrates on desk control.
- A complete device with electronics, firmware and mechanics is a realistic test for AI-assisted design, because
  the result can be built and measured.

## 3. What gets built

| Part | Result |
| --- | --- |
| Controller board | One 129 × 38 mm board with the STM32G0B1, power supply, LIN interface, six buttons, OLED and USB-C |
| Firmware (STM32G0B1) | LIN communication, motion, calibration, limits, memory positions, obstruction detection, local operation |
| Enclosure | Parametric case, lid and keypad, mounted under the desktop |
| Documentation | Schematic, manufacturing data, bill of materials, assembly guide, protocols and recorded decisions |

## 4. Principles

These hold for every design decision:

1. **The board is enough.** Desk and controller board work without any other device or network (AR-009, FR-020).
2. **One controller decides.** All state and every movement decision is in the STM32 (AR-004, SR-001).
3. **When in doubt, stop.** Stop always works, and an uncertain state never leads to continued motion (SR-005, SR-007).
4. **No cloud, no account, no app.** (NFR-009)
5. **Measured beats assumed.** Anything not checked on real hardware is marked as an assumption.
6. **Open and reproducible.** Sources, scripts and decisions are in the repository under open licences.

## 5. Not a goal

- Desks other than the IKEA BEKANT
- Network functions: Wi-Fi, MQTT, Home Assistant, cloud service, smartphone app
- Formal safety certification; obstruction detection is heuristic and does not replace the user's attention

## 6. When the project is done

### Product

| # | Criterion | Based on |
| --- | --- | --- |
| 1 | The desk initialises and moves up, down and stops from the buttons | VC-001, VC-002 |
| 2 | Memory positions can be stored and are reached repeatably within ± 10 mm | VC-003 |
| 3 | An obstruction stops the movement and leaves a diagnostic record | VC-004 |
| 7 | The assembled board fits the printed enclosure, and the device is mounted and used on a real desk | this document |

### AI experiment

| # | Criterion |
| --- | --- |
| 8 | At least one board designed this way has been manufactured, assembled and tested |
| 9 | For each discipline (schematic, PCB, CAD, firmware) it is recorded what worked, what a human had to correct, and which errors only showed up on real hardware |

Criteria 1 to 3 carry over the acceptance criteria of `Docs/description.md`. Criteria 4 to 6 (Home Assistant, remote
commands) were withdrawn with the ESP32-C3; the numbers stay free. Criteria 7 to 9 are new here.

## 7. Where the project stands

| Area | State |
| --- | --- |
| Requirements, architecture, protocols | Written |
| Schematic and PCB | Rev. A (with ESP32-C3) was routed and reviewed but never manufactured. Rev. B without it is in progress, see `Vault/Offene Punkte.md` |
| Enclosure r4 | r3 was printed in PLA and fits; r4 (same outer shape, one LED window less) is not printed yet, nor tried with an assembled board |
| Firmware | LIN master, manual motion, fault handling and settings storage exist and are tested against a simulated desk; target, buttons and display are missing |
| Desk interface | **Not measured**: supply voltage, LIN levels, connector pinout and protocol are assumptions |

None of the product criteria in section 6 has been met yet, because no board exists.

## 8. Way there

| Milestone | Done when |
| --- | --- |
| M1 Measure the desk | Supply voltage, pinout and LIN levels are measured, startup and movement traffic is recorded, and the design is confirmed or corrected |
| M2 Build the prototype | Open part questions are settled, boards are ordered and assembled, and supplies, programming and display work on the bench |
| M3 Local operation | The STM32 firmware meets criteria 1 to 3 on the real desk |
| M4 Completion | The device is in the final enclosure in daily use, the documentation matches it, and the AI experiment is evaluated (criteria 7 to 9) |

M1 comes first because a wrong assumption about the desk could change the schematic and the board. **Do not connect
the board to a desk before M1 is complete.** Firmware logic that needs no hardware can be written and tested in
parallel.

## 9. Open decisions and main risks

| Topic | Why it matters | Needed for |
| --- | --- | --- |
| Desk supply voltage and pinout | The input protection is designed for up to 33 V continuous; a higher voltage means a design change | M1 |
| LIN protocol | Known only from public reverse engineering; desk revisions may differ | M1, M3 |
| Parts without a settled source or type | RGB LED (D5) and desk connector | M2 |
| Display connector and display supply | Can only be confirmed on the prototype | M2 |
| Position tolerance | Set to ± 10 mm on 2026-12-17; to be confirmed on the real desk | M3 |
| Obstruction detection thresholds | Must be found on the real desk | M3 |
| Firmware update path | SWD or USB, not decided (NFR-010) | M4 |

The full list is in [`Vault/Offene Punkte.md`](Vault/Offene%20Punkte.md) (German).

## 10. Related documents

- [Requirements](Docs/description.md)
- [Architecture](Docs/architecture.md)
- [BEKANT LIN protocol](Docs/bekant-lin-protocol.md)
- [Decisions](Vault/Entscheidungen.md) (German)
- [README](README.md): overview, pictures, build commands and licences
