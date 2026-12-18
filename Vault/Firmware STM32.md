# Firmware STM32 (Primary Controller)

Status (2026-12-18, Branch `feature/firmware-v1`): LIN-Master, Link-Server und Speicher sind geschrieben und auf dem PC getestet, Bewegung, Bedienung und Hardware-Teil fehlen. Auf dem STM32 lief noch nichts. Stand im Detail: [[Team-Briefing Firmware]], `PLAN.md`. Pinbelegung: `Firmware/ST/Bekanntx/Bekanntx.ioc`.

## Zu implementieren (aus Specs)
- LIN-Master (19200 Baud, Break/Sync/PID, klassisch/enhanced Checksum) → [[Protokolle]]
- Startup/Discovery (Diagnose 0x3C/0x3D), Laufzeit-Burst-Schedule (Nodes 17, 8, 9, 16, 1, 18)
- Motion-State-Machine, Limits, Kalibrierung, Memory-Slots, Kollisionsheuristik (Zustand `0x62` Blocked, Drift L/R)
- SPI-Slave-Mailbox, Lease-Verwaltung, Duplikat-Cache
- Persistenz (Flash/EEPROM) mit Validierung/Fallback (FR-040)
- HMI: OLED (I2C), 7-Segment, Taster

Zurück: [[00 Index]], [[Architektur]]
