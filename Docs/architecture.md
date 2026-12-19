# BekantX System Architecture

## 1. Purpose

This document translates the [requirements](description.md) into a structure: responsibilities, interfaces, state ownership and the main data flows. It is a logical architecture; exact parts and electrical details are in the schematic.

Until 2026-12-19 BekantX had a second, optional ESP32-C3 controller for Wi-Fi and Home Assistant. It was removed to focus on desk control. The last state with both controllers is in the Git tag `archive/with-esp32`.

## 2. Architectural Drivers

- the desk must be controllable with nothing but the controller board and the desk
- automatic movement such as memory recall needs reliable state handling and a safe way to interrupt it
- an obstruction must end the motion directly in the control path
- display, buttons, storage and USB must never delay the communication with the desk
- the control logic must be testable on a PC, without the board and without a desk

## 3. Overview

One controller, an STM32G0B1, owns everything.

```mermaid
flowchart LR
    user["User"] --> hmi["6 buttons, OLED, RGB LED"]
    hmi <--> stm["STM32G0B1<br/>LIN, motion, limits, safety, memory"]
    stm <-- "LIN (TLIN1027)" --> desk["IKEA BEKANT motors"]
    stm <-- "I2C" --> eeprom["EEPROM<br/>memory positions, settings"]
    service["PC (service)"] <-- "USB, SWD, UART test pads" --> stm
```

## 4. Subsystems

| Subsystem | Responsibility |
| --- | --- |
| LIN master | startup sequence, cyclic schedule, validity of every motor answer |
| Motion control | up, down, stop, movement to a target, state transitions |
| Safety and faults | obstruction, stuck motor, motor error, drift, missing LIN data; decides on the stop |
| Position and calibration | limits, position confidence, calibration state |
| Persistence | memory positions, calibration data and thresholds in the EEPROM, safe against power loss |
| Local operation | button evaluation, display, status LED |
| Service access | diagnostics over USB or UART, programming over SWD |

The control logic reaches the hardware only through port interfaces (clock, LIN, storage, display, buttons), so that tests can replace the hardware with a simulated desk.

## 5. State Ownership

The controller is authoritative for all state: desk readiness, motion state, position, target, limits, calibration validity, memory positions, and current and recorded faults. Nothing outside the controller keeps a second copy that could influence a movement.

## 6. External Interfaces

### 6.1 Desk Interface

Supply, GND and LIN on one connector (J10). Timing-sensitive, and protected against reverse polarity, overvoltage and ESD. **The supply voltage, the pinout and the LIN levels are assumptions until they are measured on a real desk.** Details: [bekant-lin-protocol.md](bekant-lin-protocol.md).

### 6.2 User Interface

Six buttons (up, down, four memory positions), a 128 x 64 OLED and an RGB status LED.

### 6.3 Service Interface

USB-C goes directly to the STM32 and can supply the board on the bench. SWD is available on a Tag-Connect footprint, one UART on test pads. The service interface is not part of the control path: no movement depends on it.

## 7. Data Flows

### 7.1 Manual Movement

1. The user holds a button.
2. The controller checks whether a movement is allowed.
3. It commands the motors and monitors position, limits and faults.
4. Motion stops on release, at a limit, or on a fault.

### 7.2 Memory Recall

1. A short press on a memory button requests the stored position.
2. The controller checks the request and drives towards the target.
3. Motion stops at the target, on any button press, or on a fault.

### 7.3 Obstruction

1. The controller detects an abnormal condition during motion.
2. It stops the motion immediately and records the event.
3. Only the opposite direction is allowed until the desk has really moved away or the fault was cleared.

## 8. Fault Containment

- uncertain state leads to stop, rejection or a restricted mode, never to continued motion
- a hung program is ended by the watchdog; no movement resumes after a reset
- `LIN_TX` is held recessive by a pull-up while the controller is in reset
- invalid stored data leads to safe defaults

## 9. Open Architectural Decisions

- firmware update path: SWD only, or also USB
- how much diagnostic history is stored
- whether the desk stops on its own when LIN commands stay away (to be measured)
