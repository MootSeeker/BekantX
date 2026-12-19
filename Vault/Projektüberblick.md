# Projektüberblick

**Ziel:** Optimierte Tischsteuerung für den IKEA BEKANT mit eigener Elektronik, Firmware und Gehäuse. Inspiration: [LYFT mk2](https://github.com/mgkoenig/lyft_mk2) – eigener LIN-Controller, aber sauberere Hardware und nur die Tischsteuerung.

## Kernprinzip
Ein Controller (STM32G0B1) macht alles: LIN, Bewegung, Limits, Kollision, Memory, Tasten, Anzeige. Kein Netzwerk, siehe [[Entscheid - Nur Tischsteuerung]].

## Scope v1
- Auf/Ab/Stop, Memory-Positionen, Kalibrierung, Limits
- Kollisions-/Hinderniserkennung (heuristisch, keine Zertifizierung)
- Diagnose/Telemetrie, Persistenz

## Nicht-Ziele
Netzwerk (WLAN, MQTT, Home Assistant, Cloud, App), andere Tischmodelle, formale Safety-Zertifizierung.

Siehe [[Architektur]], [[Offene Punkte]]. Zurück: [[00 Index]]
