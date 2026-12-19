# Architektur

```
Tasten, OLED, RGB-LED ─► STM32G0B1 ◄─LIN 19200─► BEKANT Motoren
                            │ I2C: EEPROM (Memory, Einstellungen)
                            └ USB, SWD, UART-Testpunkte (nur Service)
```

Ein Controller für alles, seit 2026-12-19 ohne ESP32, siehe [[Entscheid - Nur Tischsteuerung]].

## Regeln
- Der gesamte Zustand und jeder Entscheid über Bewegung liegt im STM32.
- Stopp hat höchste Priorität und wird immer angenommen.
- Unklarer Zustand führt zu Stopp, Ablehnung oder eingeschränktem Betrieb, nie zum Weiterfahren.
- USB und UART dienen dem Service; keine Bewegung hängt davon ab.

Details: `Docs/architecture.md`, [[Protokolle]]. Zurück: [[00 Index]]
