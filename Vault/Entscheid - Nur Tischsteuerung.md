# Entscheid: nur Tischsteuerung, ohne ESP32

**Datum:** 2026-12-19 · **Status:** beschlossen (Nutzer), Umsetzung läuft

## Entscheid
Der ESP32-C3 mit WLAN, MQTT und Home Assistant entfällt ganz: Schaltplan, Platine, Firmware, Anforderungen. Das Projekt konzentriert sich auf die Steuerung des Tisches mit **einem** Controller (STM32G0B1). Der letzte Stand mit ESP32 liegt im Git-Tag `archive/with-esp32`.

Gleichzeitig beschlossen:
- **Elkos:** nur noch C40 (22 µF) an VCC, C50–C52 entfallen. Das Datenblatt des LMR51610 nennt 10 oder 22 µF als typisch; der Elko dämpft Kabel und Keramikkondensatoren. Ohne ESP32 gibt es keine Sendestromspitzen mehr.
- **J10** kommt an die hintere Platinenkante. Hinter der Kante sind im Gehäuse nur 4.5 mm frei (am Modell r3 gemessen), deshalb ein Stecker mit seitlichem Einschub statt einer Stiftleiste.
- **USB-C** bleibt und geht direkt an den STM32, der Umschalter entfällt.
- **Lagen:** zuerst 4 versuchen, 6 nur, wenn es nicht aufgeht.
- **12-V-Regler** für LIN bleibt, bis der Tisch gemessen ist.

## Folgen
- Kein Home Assistant, keine Fernbedienung, keine Updates über Funk.
- Viele offene Punkte fallen weg: Antenne, Quarz, Flash (abgekündigt), SK6812 an 3.3 V, SPI-Link, MQTT-Sicherheit.
- Der frühere Grundsatz «der Tisch läuft ohne den Secondary» ist damit automatisch erfüllt.

Verlinkt: [[Entscheidungen]], [[Architektur]], [[Hardware]], [[Offene Punkte]]. Zurück: [[00 Index]]
