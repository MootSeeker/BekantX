# Firmware STM32

Status (2026-12-19, Branch `feature/firmware-stm-only`): einziger Controller, siehe [[Entscheid - Nur Tischsteuerung]]. LIN-Master, Handfahrt mit Überwachung und Speicher sind geschrieben und auf dem PC getestet, Zielfahrt, Kalibrierung, Bedienung und Hardware-Teil fehlen. Auf dem STM32 lief noch nichts. Stand im Detail: [[Team-Briefing Firmware]], `PLAN.md`. Pinbelegung: `Firmware/ST/Bekanntx/Bekanntx.ioc`.

## Zu implementieren (aus Specs)
- LIN-Master (19200 Baud, Break/Sync/PID, klassisch/enhanced Checksum) → [[Protokolle]]
- Startup/Discovery (Diagnose 0x3C/0x3D), Laufzeit-Burst-Schedule (Nodes 17, 8, 9, 16, 1, 18)
- Motion-State-Machine, Limits, Kalibrierung, Memory-Slots, Kollisionsheuristik (Zustand `0x62` Blocked, Drift L/R)
- Persistenz (Flash/EEPROM) mit Validierung/Fallback (FR-040)
- HMI: OLED (SPI2), Status-LED, sechs Taster

Zurück: [[00 Index]], [[Architektur]]
