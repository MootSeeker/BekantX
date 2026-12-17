# BekantX: project goal specification

As of 2026-12-17. This document says **what BekantX is meant to achieve and when it is done**.
The detailed, numbered requirements (AR, FR, SR, NFR, IF, VC) stay in [`Docs/description.md`](Docs/description.md).
If the two disagree, `Docs/description.md` wins and this file is corrected.

## 1. Goal

BekantX is an open replacement for the control box of the IKEA BEKANT sit/stand desk: one circuit board, its
firmware and a 3D-printed enclosure. It moves the desk safely from its own buttons, adds memory positions, limits,
obstruction detection and a display, and connects to Home Assistant over the local network if the user wants that.

The project has a second goal: to find out **how far AI-assisted hardware design can go**. An AI does the
schematic, PCB and CAD work through scripts. A human sets the requirements, makes the decisions, reviews the
results and tests the hardware.

## 2. Why

- The original control box has no memory positions, height display or smart home connection.
- [LYFT mk2](https://github.com/mgkoenig/lyft_mk2) shows that a custom controller can drive the desk over its LIN
  bus. BekantX takes up that idea with its own hardware and a stricter split between desk control and networking.
- A complete device with electronics, firmware and mechanics is a realistic test for AI-assisted design, because
  the result can be built and measured.

## 3. What gets built

| Part | Result |
| --- | --- |
| Controller board | One 129 × 38 mm, 6-layer board with both controllers, power supply, LIN interface, six buttons, OLED and USB-C |
| Primary firmware (STM32G0B1) | LIN communication, motion, calibration, limits, memory positions, obstruction detection, local operation |
| Secondary firmware (ESP32-C3, optional) | Wi-Fi setup, MQTT, Home Assistant discovery, forwarding of remote requests |
| Enclosure | Parametric case, lid and keypad, mounted under the desktop |
| Documentation | Schematic, manufacturing data, bill of materials, assembly guide, protocols and recorded decisions |

## 4. Principles

These hold for every design decision:

1. **The desk works without the network.** With the ESP32-C3 missing, crashed or disconnected, local operation is
   unaffected (AR-002, AR-003, FR-020).
2. **Only the primary controller moves the desk.** The secondary sends requests; the primary validates them and
   decides (AR-004, AR-005, FR-033, SR-001).
3. **When in doubt, stop.** Stop always works, local input overrides remote input, and remote motion ends when the
   connection is lost (FR-022, FR-026, SR-005, SR-007).
4. **Local, without a cloud.** No internet connection, account or app is required (FR-032, NFR-009).
5. **Measured beats assumed.** Anything not checked on real hardware is marked as an assumption.
6. **Open and reproducible.** Sources, scripts and decisions are in the repository under open licences.

## 5. Not a goal

- Desks other than the IKEA BEKANT
- A required cloud service or smartphone app
- Formal safety certification; obstruction detection is heuristic and does not replace the user's attention
- Control of the desk by the ESP32-C3 without the primary controller

## 6. When the project is done

### Product

| # | Criterion | Based on |
| --- | --- | --- |
| 1 | The desk initialises and moves up, down and stops from the buttons, with the ESP32-C3 not fitted or disabled | VC-001, VC-002 |
| 2 | Memory positions can be stored and are reached repeatably within the defined tolerance | VC-003 |
| 3 | An obstruction stops the movement and leaves a diagnostic record | VC-004 |
| 4 | Resetting or disconnecting the ESP32-C3 during a movement never leaves the desk moving uncontrolled | VC-005 |
| 5 | Home Assistant shows the desk state and can send move, stop and memory commands | VC-006 |
| 6 | Invalid remote commands are rejected without side effects | VC-007 |
| 7 | The assembled board fits the printed enclosure, and the device is mounted and used on a real desk | this document |

### AI experiment

| # | Criterion |
| --- | --- |
| 8 | At least one board designed this way has been manufactured, assembled and tested |
| 9 | For each discipline (schematic, PCB, CAD, firmware) it is recorded what worked, what a human had to correct, and which errors only showed up on real hardware |

Criteria 1 to 6 carry over the acceptance criteria of `Docs/description.md`. Criteria 7 to 9 are new here.

## 7. Where the project stands

| Area | State |
| --- | --- |
| Requirements, architecture, protocols | Written; some contradictions are still open (section 9) |
| Schematic | Complete and reviewed; ERC: 0 errors, 27 warnings |
| PCB | Fully routed and reviewed, **not manufactured**; DRC: 1 error (a GND via in the QR code keep-out area), 4 warnings, 0 unconnected, 0 parity issues |
| Enclosure r3 | Test print in PLA fits; not yet tried with an assembled board, final PETG print pending |
| Secondary firmware | Wi-Fi setup, MQTT, Home Assistant discovery and status LED exist, developed on an ESP32-S2 board; the link to the primary is missing |
| Primary firmware | Not started, only the pin configuration exists |
| Desk interface | **Not measured**: supply voltage, LIN levels, connector pinout and protocol are assumptions |

None of the product criteria in section 6 has been met yet, because no board exists.

## 8. Way there

| Milestone | Done when |
| --- | --- |
| M1 Measure the desk | Supply voltage, pinout and LIN levels are measured, startup and movement traffic is recorded, and the design is confirmed or corrected |
| M2 Build the prototype | Open part questions are settled, boards are ordered and assembled, and supplies, programming and display work on the bench |
| M3 Local operation | The STM32 firmware meets criteria 1 to 3 on the real desk |
| M4 Connection | The link between the controllers and Home Assistant meet criteria 4 to 6 |
| M5 Completion | The device is in the final enclosure in daily use, the documentation matches it, and the AI experiment is evaluated (criteria 7 to 9) |

M1 comes first because a wrong assumption about the desk could change the schematic and the board. **Do not connect
the board to a desk before M1 is complete.** Firmware logic that needs no hardware can be written and tested in
parallel.

## 9. Open decisions and main risks

| Topic | Why it matters | Needed for |
| --- | --- | --- |
| Desk supply voltage and pinout | The input protection is designed for up to 33 V continuous; a higher voltage means a design change | M1 |
| LIN protocol | Known only from public reverse engineering; desk revisions may differ | M1, M3 |
| Parts without a settled source or type | Front LEDs (D1, D5), antenna, crystal, flash and desk connector | M2 |
| Display connector, antenna tuning, display supply | Can only be confirmed on the prototype | M2 |
| Position tolerance | No value defined, so criterion 2 cannot be tested yet | M3 |
| Obstruction detection thresholds | Must be found on the real desk | M3 |
| Link between the controllers | `Docs/inter-controller-protocol.md` and the ESP32-C3 `APPLICATION_PLAN.md` describe different frames and interrupt use | M4 |
| Access protection for MQTT | A concept for authentication and encryption is missing (NFR-008) | M4 |
| Firmware update path | Not defined for either controller (NFR-010) | M5 |

The full list is in [`Vault/Offene Punkte.md`](Vault/Offene%20Punkte.md) (German).

## 10. Related documents

- [Requirements](Docs/description.md)
- [Architecture](Docs/architecture.md)
- [Inter-controller protocol](Docs/inter-controller-protocol.md)
- [BEKANT LIN protocol](Docs/bekant-lin-protocol.md)
- [Decisions](Vault/Entscheidungen.md) (German)
- [README](README.md): overview, pictures, build commands and licences
