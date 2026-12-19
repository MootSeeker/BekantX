# BekantX Requirements Specification

## 1. Purpose

BekantX is an engineering project to develop a custom controller for the IKEA BEKANT desk. This document defines the system requirements. It guides hardware design, firmware development, integration work and later validation.

**Change on 2026-12-19:** the project now covers desk control only. The optional ESP32 controller with Wi-Fi, MQTT and Home Assistant was removed. Requirement numbers are never reused: withdrawn numbers stay listed as withdrawn. The last state with the second controller is in the Git tag `archive/with-esp32`.

## 2. Background

The project is inspired by [LYFT mk2](https://github.com/mgkoenig/lyft_mk2), which demonstrates that a custom controller can drive the IKEA BEKANT desk over its LIN bus. BekantX takes up that idea with its own hardware and concentrates on safe, local desk control.

## 3. Scope

The scope of BekantX includes:

- a desk controller responsible for protocol handling, movement control, calibration, limits, and safety-related behavior
- local operation with buttons and a display
- support for memory positions
- support for collision or obstruction detection
- diagnostics and status reporting required for development and service

## 4. System Overview

BekantX uses a single controller. It is the authoritative control unit for all desk-related functions: it manages communication with the desk, executes movement commands, tracks position-related state, enforces limits, handles calibration, operates the buttons and the display, and reacts to faults. It has no network connection.

## 5. Goals

- improve the hardware implementation compared to the available open reference
- add features not available in the original desk controller
- keep the hardware and firmware simple enough to inspect and test completely
- create a maintainable foundation for experimentation

## 6. Non-Goals

- network connectivity of any kind (Wi-Fi, MQTT, Home Assistant, cloud, smartphone app)
- support for desk models other than IKEA BEKANT unless explicitly validated later
- safety claims that require formal certification unless such certification is defined in a later project phase

## 7. Architectural Requirements

- AR-004: The controller shall own all timing-critical communication with the desk.
- AR-009: The controller board shall work as a complete desk controller without any additional controller or network.
- AR-001, AR-002, AR-003, AR-005, AR-006, AR-007, AR-008: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

## 8. Functional Requirements

### 8.1 Core Desk Control

- FR-001: The controller shall communicate with the IKEA BEKANT desk electronics and execute movement commands.
- FR-002: The controller shall support moving the desk upward, downward, and stopping motion.
- FR-003: The controller shall manage startup, initialization, and desk-ready state handling.
- FR-004: The controller shall detect and track relevant desk state, including current movement state and available limit information where technically possible.
- FR-005: The controller shall prevent invalid movement commands when the desk is not in a ready state.

### 8.2 Calibration and Limits

- FR-006: The system shall support a calibration procedure if required by the desk protocol or position model.
- FR-007: The controller shall maintain knowledge of the desk's usable movement range.
- FR-008: The controller shall prevent commanded motion beyond known or inferred safe limits.
- FR-009: If valid position information is unavailable, the controller shall enter a restricted or degraded mode rather than continue with unrestricted automatic movement.

### 8.3 Memory Positions

- FR-010: The system shall support configurable memory positions for common desk heights.
- FR-011: The number of stored memory positions shall be configurable in firmware or system configuration.
- FR-012: A user shall be able to store, overwrite, recall, and delete memory positions.
- FR-013: Invoking a memory position shall cause the desk to move automatically toward the stored target height.
- FR-014: Automatic motion to a memory position shall stop when the target is reached, a stop command is issued, an obstruction is detected, or a fault condition occurs.

### 8.4 Collision and Obstruction Detection

- FR-015: The system shall include a mechanism for detecting probable collision or obstruction events during powered motion.
- FR-016: Collision detection may be based on one or more indicators such as motor behavior, position drift, timing anomalies, current-related observations, or protocol-visible fault conditions.
- FR-017: On detection of a probable collision or obstruction, the controller shall stop desk motion immediately.
- FR-018: The controller shall record that a collision or obstruction event occurred and expose this information through diagnostics.
- FR-019: The detection strategy shall be configurable and tunable during development.

### 8.5 Local Operation

- FR-020: The system shall support local desk operation without any network or external device.
- FR-021: A local stop path shall always be available when the controller is operating normally.
- FR-022: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

### 8.6 Optional IoT Controller, 8.7 Wi-Fi API and Home Assistant Integration

- FR-023 to FR-033: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

### 8.8 Diagnostics and Telemetry

- FR-034: The system shall expose diagnostic information useful during development and maintenance.
- FR-035: Diagnostic data shall include controller status, communication health, recent fault conditions, and collision-related events where available.
- FR-036: The system should support telemetry outputs suitable for debugging and integration testing.
- FR-037: Diagnostic functionality shall not compromise the deterministic behavior of the control loop.

### 8.9 Persistence and Configuration

- FR-038: Configuration data required for normal operation shall persist across power cycles.
- FR-039: Persisted data may include memory positions, calibration data, configuration values, and selected thresholds.
- FR-040: The system shall detect invalid persisted configuration and fall back to a safe default or recovery path.

## 9. Safety and Fault Handling Requirements

- SR-001: Safety-related desk behavior shall be handled by the controller itself and shall not depend on anything connected to it.
- SR-002, SR-004: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).
- SR-003: Any detected controller communication failure that affects safe automatic motion shall result in a safe stop or a transition to a restricted mode.
- SR-005: Automatic movement shall be interruptible by a stop command at any time during normal operation.
- SR-006: Fault states shall be latched or recorded long enough to support diagnosis after the event.
- SR-007: The system shall prefer stopping motion over continuing movement when internal state confidence is insufficient.

## 10. Non-Functional Requirements

### 10.1 Reliability

- NFR-001: The controller shall be designed for predictable behavior under normal operation and foreseeable fault conditions.
- NFR-002: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

### 10.2 Maintainability

- NFR-003: Hardware and firmware boundaries shall be documented clearly enough to support future redesign and extension.
- NFR-004: The firmware logic shall be testable on a PC without the target hardware.
- NFR-005: The design should favor simple, inspectable interfaces over tightly coupled implementation shortcuts.

### 10.3 Performance and Determinism

- NFR-006: Timing-critical desk communication shall not be delayed by the display, the buttons, storage or USB.
- NFR-007: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

### 10.4 Security

- NFR-008: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).
- NFR-009: The system shall not require a network or internet connection.

### 10.5 Serviceability

- NFR-010: The design should support firmware updates and recovery procedures for the controller.
- NFR-011: The design should provide a practical method for observing internal state during bring-up and debugging.

## 11. External Interface Requirements

### 11.1 Desk Interface

- IF-001: The controller shall implement the physical and logical interface required to communicate with the BEKANT desk system.
- IF-002: The desk-facing interface shall be electrically compatible with the target desk hardware.

### 11.2 User Interface

- IF-005: The system shall provide local control with buttons and a display.
- IF-003, IF-004, IF-006: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

## 12. Assumptions and Constraints

- AC-001: The first implementation targets the IKEA BEKANT desk family and may need validation for specific desk revisions.
- AC-002: Some desk-internal signals and protocol details may need to be inferred through reverse engineering and testing.
- AC-003: Collision detection in the first version may be heuristic rather than based on certified safety sensing.
- AC-004: Exact hardware choices for the controller are not fixed by this document.
- AC-005: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

## 13. Verification and Acceptance Criteria

- VC-001: The controller shall be able to initialize and operate the desk on its own.
- VC-002: The system shall successfully execute local move up, move down, and stop commands.
- VC-003: Memory positions shall be stored, recalled, and executed repeatably within the tolerance defined during implementation.
- VC-004: A simulated or real obstruction event shall cause movement to stop and produce a diagnostic record.
- VC-005, VC-006, VC-007: withdrawn on 2026-12-19 (the networked secondary controller was removed, see section 1).

## 14. Open Items

The following items remain open and should be refined in later revisions:

- the exact physical user interface on the local controller
- the exact production pin assignment
- quantitative thresholds and validation strategy for collision detection
- acceptable target tolerance for position recall and repeatability
- preferred firmware update path (SWD or USB)

## 15. Summary

BekantX is a single-controller platform for local, safe control of the IKEA BEKANT desk: movement, limits, memory positions, obstruction detection, buttons and a display, without any network.
