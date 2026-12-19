---
name: firmware-coding
description: Write or change BekantX firmware for the STM32G0B1, the only controller (C++17). Use for any change under Firmware/, including the LIN protocol implementation.
---

# Firmware coding

Read first: `Vault/Team-Briefing Firmware.md`, `Vault/Firmware STM32.md`, `Docs/bekant-lin-protocol.md`, `Firmware/contracts/README.md`.

## STM32
- Pin/peripheral config from `Bekanntx.ioc` (CubeMX). Keep generated code separate from application code (USER CODE sections only, or a separate `App/` layer).
- Hard real-time LIN schedule must not depend on the display, EEPROM writes or logging. Deterministic loop, watchdog enabled, safe state on reset: motors idle.
- Pure logic (position model, LIN framing, state machines, settings record) in hardware-independent modules so they run in host unit tests (`test-engineering`).

## Protocol work
- Change `Docs/bekant-lin-protocol.md` first, then the code. A frame with a wrong checksum or length has no side effects and is counted.
- LIN constants (node IDs, commands, states) are reverse-engineered and **unverified on the real desk**; keep them in one header with a comment saying so.

## Style
Small functions, explicit error handling, no dynamic allocation in steady state, `const`/`constexpr`, comments explain why. Match the surrounding code.

## Done when
Builds (or "not built" stated), unit tests for the pure logic pass, pin map consistent with schematic, docs/vault updated, `code-reviewer` reviewed.
