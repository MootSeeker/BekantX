# PLAN: Firmware STM32

**Stand:** 2026-12-19 · **Phase:** 2 (Umsetzung) · **Grundlage:** [Spec.md](Spec.md), [CLAUDE.md](CLAUDE.md), [Docs/description.md](Docs/description.md)

> **Änderung vom 2026-12-19:** Der ESP32-C3 entfällt. Pakete B1, C1, C2 und C3 (SPI-Link, MQTT, Home Assistant) sind
> damit gestrichen, ihre Nummern bleiben frei. Letzter Stand mit beiden Controllern: Tag `archive/with-esp32`.

## 1. Ziel dieser Runde

Die Firmware des STM32 entsteht neu. Das ist der Software-Anteil des Meilensteins M3. Die Logik wird auf dem PC gegen
einen simulierten Tisch getestet, und die Firmware wird für das Zielsystem gebaut.

**Was diese Runde nicht belegen kann:** Es gibt weder eine Platine noch Messwerte vom Tisch. «Fertig» heisst hier
«in der Simulation belegt und für das Zielsystem gebaut». Die Kriterien der Spec gelten erst nach dem Test am echten
Tisch als erfüllt.

### Deine Entscheide vom 2026-12-17

| Thema | Entscheid |
| --- | --- |
| Toleranz Memory-Position | ± 10 mm, als Parameter |
| Werkzeuge | Installation in der vorhandenen WSL-Ubuntu erlaubt |

### Nicht in dieser Runde

Messen am Tisch, Bestellung und Aufbau der Platine, Änderungen an Schaltplan, Layout oder Gehäuse, CI-Workflows,
Firmware-Updates (NFR-010), USB-Diagnose.

## 2. Mit der Freigabe bestätigst du diese Festlegungen

Die Spec lässt diese Punkte offen. Ohne Einwand setze ich sie so um:

1. **Ein Stopp wird nie abgelehnt** (SR-005, SR-007).
2. **Tasten:** Hoch und Runter fahren nur, solange sie gedrückt sind. Kurzer Druck auf M1 bis M4 fährt die Position an,
   3 Sekunden halten speichert sie. Während einer automatischen Fahrt stoppt jede Taste.
3. **Eingeschränkter Modus:** Ohne gültige Position geht nur Hoch/Runter per gedrückter Taste. Memory ist
   gesperrt (FR-009).
4. **Hindernis:** Der Tisch stoppt sofort und speichert den Fehler. Er fährt nicht von selbst zurück.
5. **STM32-Code ohne CubeMX.** Die Initialisierung wird von Hand auf Basis der ST-HAL geschrieben. Die `.ioc` bleibt die
   Quelle der Pinbelegung; ein Skript vergleicht beide.

## 3. Befunde aus der Codebasis, die der Plan berücksichtigt

| Befund | Folge | Paket |
| --- | --- | --- |
| Die Tasten sind gegenläufig nummeriert: BTN_1 = Runter, BTN_2 = Hoch, BTN_3 = M4, BTN_4 = M3, BTN_5 = M2, BTN_6 = M1 (aus Platine und Gehäuseskript abgeleitet) | Die naheliegende Zuordnung BTN_1 = M1 wäre falsch | A3 |
| Node.js ist auf Windows nicht auffindbar, die Hooks in `.claude/hooks/` brauchen es | Die Git-Regeln stehen deshalb ausdrücklich in jedem Briefing | alle |

## 4. Team und Arbeitsweise (seit 2026-12-18)

Die erste Fassung mit drei parallelen Umsetzern hat das Kontingent zu schnell verbraucht, und der Nutzer sah Ergebnisse
erst am Ende grosser Pakete. Neu gilt:

| Rolle | Modell | Aufgabe |
| --- | --- | --- |
| Lead | Hauptsession | Schritte schneiden, Verhalten mit dem Nutzer klären, Schnittstellen, Ergebnis prüfen, committen |
| `firmware-coder` | Sonnet | schreibt genau einen Schritt mit Tests, höchstens etwa 300 Zeilen; immer nur einer gleichzeitig |
| `reader` | Haiku | liest Dokumente, Code, Logs und Befehlsausgaben und antwortet kurz mit Fundstellen |

1. Der Lead beschreibt das Verhalten des nächsten Schritts und die offenen Fragen. Der Nutzer entscheidet.
2. Ein `firmware-coder` setzt den Schritt direkt auf `feature/firmware-v1` um, ohne Commit.
3. Der Lead prüft und zeigt Diff und Testergebnis. Committet wird nach dem Okay des Nutzers.
4. Pro Schritt laufen nur die betroffenen Tests, die Gesamtprüfung und ein Review einmal am Ende.

Gemeinsames Wissen steht in `Vault/Team-Briefing Firmware.md`. Alle Agents lesen zuerst nur diese Notiz. Nach GitHub oder
`main` geht nichts ohne Freigabe.

## 5. Tabu für Agents

`Pcb_Controller/`, `CAD/`, `tools/` und `Firmware/ST/Bekanntx/Bekanntx.ioc`. `Firmware/contracts/`, `Firmware/tools/`, `Docs/`,
`Vault/` und dieser Plan gehören dem Lead.

## 6. Gemeinsame Schnittstellen

Ich lege sie in Paket V an und committe sie, bevor jemand startet. Änderungen laufen nur über mich.

| Schnittstelle | Datei | Inhalt |
| --- | --- | --- |
| Tischsteuerung | `contracts/desk_api.hpp` | Befehle mit Quelle, Statusabbild, Ergebniscodes |
| Hardware-Ports | `contracts/ports.hpp` | Uhr, LIN-Bus, Speicher, Display, Tasten; in Tests durch Simulation ersetzt |
| Gespeicherte Daten | `contracts/storage_layout.hpp` | Aufbau des EEPROM (128 Byte): zwei Kopien mit Version, Zähler und CRC |
| Parameter | `contracts/config.hpp` | Toleranz, Schwellen, Zeiten, Höhenumrechnung; ungemessene Werte mit `ASSUMPTION` markiert |

**Technische Vorgaben:** C++17 ohne Exceptions und RTTI. Auf dem STM32 kein Heap im Betrieb und kein RTOS, sondern
Hauptschleife plus Interrupts mit Watchdog. Testframework ist doctest. LIN-Konstanten stehen in genau einer Datei.

## 7. Arbeitspakete

Alle Befehle laufen über ein Skript, das in Paket V entsteht. `CHECK` steht für
`wsl -d Ubuntu -- bash Firmware/tools/check.sh`.

| Paket | Wer | Braucht | Status |
| --- | --- | --- | --- |
| V Vorbereitung und Schnittstellen | Lead | Freigabe | **fertig** |
| A1 LIN-Master und Tischsimulator | A | V | **fertig** |
| A2 Bewegung und Sicherheit | A | A1 | in Arbeit: Schritte 1 (Hoch, Runter, Stopp) und 2 (Hindernis, Motorfehler, Schieflage) **fertig**, es folgen seltene Fehlerfälle, Zielfahrt, Kalibrierung |
| A3 Bedienung: Tasten und Anzeige | A | A2 | offen |
| B2 Speicher (bis 2026-12-19 auch der Link-Server) | B | V | **fertig** |
| B3 STM32-Zielsystem | B | A3, B2 | offen |
| R Review und Gesamtprüfung | Reviewer, Lead | B3 | offen |
| D Doku und Vault | Lead | R | offen |

### V: Vorbereitung und Schnittstellen

Werkzeuge installieren, Schnittstellen aus Abschnitt 6 anlegen, Build-Gerüst und Prüfskript schreiben. Deine Entscheide
in `Spec.md` und Vault eintragen. `Spec.md`, `PLAN.md` und die Vault-Notizen committen.

- [x] `CHECK host` baut das Gerüst und läuft mit einem Beispieltest grün
- [x] `CHECK lint` läuft über alle Schnittstellen ohne Befund

### A1: LIN-Master und Tischsimulator

Prüfsummen, Kennungen, Startsequenz und zyklischer Ablauf nach `Docs/bekant-lin-protocol.md`. Dazu ein simulierter
Tisch mit zwei Motoren, Limits und einschaltbaren Störungen.

- [x] `CHECK host lin` ist grün
- [x] Referenzwert: Knoten `0x3D` ergibt die Kennung `0x7D`
- [x] Tests für falsche Prüfsumme, fehlende Antwort, keinen gefundenen Knoten und unbekannten Motorzustand

### A2: Bewegung und Sicherheit

Zustandsmaschine für Hoch, Runter, Stopp, Zielfahrt und Kalibrierung. Limits, Hinderniserkennung, eingeschränkter Modus,
gespeicherte Fehler, Vorrang der lokalen Bedienung.

- [ ] `CHECK host desk` ist grün
- [ ] Zielfahrten aus beiden Richtungen enden im Simulator innerhalb von ± 10 mm, auch mit Nachlauf
- [ ] Stopp aus jedem Bewegungszustand: Der nächste LIN-Befehl ist ein Stoppbefehl
- [ ] Je ein Test für blockierten Motor, ausbleibenden Fortschritt, Schieflage zwischen links und rechts, LIN-Ausfall und abgelaufene Haltezeit; alle enden im Stopp mit Fehlereintrag
- [ ] Ohne gültige Position werden Memory-Fahrten abgelehnt

### A3: Bedienung

Entprellung und Auswertung der sechs Tasten nach Abschnitt 2 und 3, Anzeige von Höhe, Status und Fehler, Befehlsfolge
für das Display CH1115 mit um 180° gedrehtem Bild.

- [ ] `CHECK host hmi` ist grün
- [ ] Tests für Prellen, kurzen und langen Druck, zwei Tasten gleichzeitig und Tastendruck während einer Automatikfahrt
- [ ] Ein Test legt die Zuordnung BTN_1 bis BTN_6 fest

### B2: Speicher

Speichern im EEPROM mit Rückfall auf sichere Standardwerte.

- [ ] `CHECK host storage` ist grün
- [ ] Stromausfall an jeder Stelle eines Schreibvorgangs: Danach ist die alte oder die neue Fassung gültig

### B3: STM32-Zielsystem

Start, Takt, Treiber (LIN, EEPROM, Display, Tasten, RGB-LED), Watchdog und Hauptprogramm.

- [ ] `CHECK stm32` baut ohne Warnung; der Bericht zeigt Flash- und RAM-Belegung
- [ ] `CHECK pins` meldet keine Abweichung zwischen Code und `.ioc`
- [ ] Im Code belegt und im Review geprüft: `LIN_TX` ist beim Start high, kein Fahrbefehl nach einem Reset
- [ ] Der Watchdog wird nur bedient, wenn LIN-Ablauf und Steuerung beide laufen

### R: Review und Gesamtprüfung

- [ ] Der Reviewer ordnet jede AR-, FR-, SR-, NFR- und IF-Nummer einem Codeteil und einem Test zu oder meldet eine Lücke
- [ ] `CHECK all` ist grün: alle Tests, Lint (clang-tidy, cppcheck), Warnungen als Fehler, Firmware-Build
- [ ] Gemeldete Lücken sind vom zuständigen Umsetzer behoben oder dir als offen gemeldet

### D: Doku und Vault

- [ ] Architektur, README und Vault stimmen mit dem Code überein
- [ ] Neue Notiz `Vault/Verifikation.md`: je VC-Nummer, was simuliert ist und was am Tisch noch zu prüfen ist

## 8. Reihenfolge

1. A2 in kleinen Schritten: Hoch/Runter/Stopp, Überwachung und Fehler, Zielfahrt, Kalibrierung
2. B3: lauffähige STM32-Firmware für erste Versuche auf der Platine. Ist die Platine schon da, kommt eine Firmware, die am LIN nur mithört, zuerst
3. A3: Tasten und Display
4. R und D: Gesamtprüfung, Review, Doku

Der Entwurf von A2 (`feature/fw-desk-logic`, `59e067e`) ist ungeprüft. Er dient als Vorlage und wird nie als Ganzes
übernommen. Die Branches `feature/fw-*` sind sonst erledigt.

## 9. Werkzeuge

Installation in WSL-Ubuntu in Paket V, verfügbar geprüft am 2026-12-17:

| Werkzeug | Quelle |
| --- | --- |
| g++, cmake, ninja, clang-tidy, cppcheck, doctest | Ubuntu-Paketquellen |
| gcc-arm-none-eabi mit newlib und libstdc++ | Ubuntu-Paketquellen |
| STM32CubeG0 v1.6.3 (Version aus der `.ioc`) | GitHub, STMicroelectronics |

Die Hersteller-Pakete liegen ausserhalb des Repos. Die Versionen stehen im Prüfskript.

## 10. Risiken

| Risiko | Umgang |
| --- | --- |
| Das LIN-Protokoll ist nur aus fremden Projekten bekannt. Der Simulator bildet unser Verständnis ab, nicht den Tisch | Konstanten an einer Stelle; Messung in M1 vor dem ersten Anschluss |
| Die Zeitabstände im LIN-Ablauf stehen nicht in unserer Doku | Parameter mit `ASSUMPTION`; ich suche vorab den Wert in den öffentlichen LYFT-Quellen und übernehme nur die Zahl, keinen Code |
| Umrechnung von Motorschritten in Millimeter ist unbekannt | Parameter; ± 10 mm ist damit nur in der Simulation belegt |
| Unklar ist, ob der Tisch von selbst stoppt, wenn die LIN-Befehle ausbleiben | Am Tisch prüfen; gehört in `Vault/Offene Punkte.md` |
| Schwellen der Hinderniserkennung sind geschätzt | Einstellbar (FR-019), Abgleich am Tisch |
| Treiber sind ohne Platine nur gebaut, nicht getestet | Möglichst wenig Logik in den Treibern; Inbetriebnahme als eigener Schritt in M2 |

## 11. Statusprotokoll

| Datum | Eintrag |
| --- | --- |
| 2026-12-17 | Plan erstellt |
| 2026-12-17 | Plan vom Nutzer freigegeben, Phase 2 begonnen |
| 2026-12-17 | Paket V fertig: Werkzeuge in WSL, Schnittstellen, Build-Gerüst, Protokoll-Spec ergänzt, `Docs/mqtt-interface.md` neu (beide am 2026-12-19 wieder entfernt). Die LYFT-Quellen liefern 5-ms-Raster, 100 ms Zyklus, rund 100 Schritte pro Zentimeter (nicht selbst gemessen) |
| 2026-12-17 | B1, A1 und C1 zusammengeführt. B1 fand eine Lücke: Ein gekipptes Bit im Längenfeld kann die CRC-Prüfung überstehen, deshalb müssen Füllbytes jetzt null sein. C1 fand, dass Home Assistant mit der alten Discovery keine gültigen Cover-Befehle gesendet hätte |
| 2026-12-18 | Parallelarbeit auf Wunsch des Nutzers beendet, neue Arbeitsweise (Abschnitt 4). Entwürfe von A2 und C2 gesichert, B2 zusammengeführt |
| 2026-12-19 | Entscheid des Nutzers: ESP32-C3 entfällt. ESP-Firmware, SPI-Link, MQTT und ihre Tests entfernt, Plan auf den STM32 gekürzt |
