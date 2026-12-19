# Team-Briefing Firmware

Gemeinsames Wissen für alle Agents, die an der Firmware arbeiten. **Zuerst lesen, dann nur noch die Dateien der eigenen Aufgabe.** Wer etwas Neues lernt, das andere brauchen, meldet es dem Lead; der Lead trägt es hier ein. Stand: 2026-12-19, Branch `feature/firmware-stm-only`.

## System
- **STM32G0B1**, der einzige Controller: LIN, Bewegung, Sicherheit, Tasten, Display, Speicher. Der ESP32-Teil ist seit 2026-12-19 weg ([[Entscheid - Nur Tischsteuerung]]).
- Noch nichts lief auf Hardware. Werte mit `ASSUMPTION` in `config.hpp` sind ungemessen.

## Wo was liegt (`Firmware/`)

| Ordner | Inhalt | Stand |
| --- | --- | --- |
| `contracts/include/bekantx/` | Schnittstellen; nur der Lead ändert sie. Klassennamen und Signaturen: `contracts/README.md` | fertig |
| `common/` | `Crc16` für den gespeicherten Datensatz | fertig |
| `ST/core/lin/` | `LinMaster`: Startsequenz und Zyklus, urteilt nicht über Motordaten | fertig |
| `ST/core/storage/` | `SettingsStore`: Memory-Positionen im EEPROM | fertig |
| `ST/core/desk/` | `DeskController`: Hoch, Runter, Stopp, Limits, Vorrang lokal. Dazu Hindernis, Motorfehler, Schieflage, LIN-Ausfall. Es fehlen Positionssprung, falsche Richtung, Fahrzeitgrenze, Zielfahrt, Kalibrierung | **in Arbeit**, Entwurf der fehlenden Teile auf `feature/fw-desk-logic` |
| `ST/core/hmi/`, `ST/target/` | Bedienung; Hardware, Takt, Treiber | offen |
| `tests/sim/` | `FakeClock`, `SimulatedDesk` mit schaltbaren Fehlern | fertig |
| `tests/<modul>/` | doctest, ein Label pro Modul | |

Entwürfe sind ungeprüft. Lesen mit `git show feature/fw-desk-logic:Firmware/ST/core/desk/src/desk_controller.cpp`, nie als Ganzes übernehmen.

## Prüfen (aus der Repo-Wurzel, Bash-Tool)
- `wsl -d Ubuntu -- bash Firmware/tools/check.sh host <label>`: Tests eines Moduls (`lin`, `desk`, `storage`, `common`, `smoke`)
- `... check.sh lint`: clang-tidy und cppcheck. `stm32` und `pins` kommen mit `ST/target`.
- `host`, `lint` nicht gleichzeitig starten: gleiches Build-Verzeichnis. Auf Windows selbst gibt es weder Compiler noch Python oder Node im PATH.
- Neues Modul: `CMakeLists.txt` mit Bibliothek `bekantx_<modul>`, Tests mit `bekantx_add_test(<name> LABEL .. SOURCES .. LIBS ..)`.

## Code-Regeln
- C++17, keine Exceptions, kein RTTI, im STM32-Kern kein Heap, nichts Blockierendes, Ganzzahlen statt Gleitkomma.
- `-Werror` mit `-Wconversion`, dazu ASan/UBSan. Prüfungen nie abschwächen; `NOLINT` nur mit Begründung.
- Zeit nur über `port::IClock` (`uint32_t` ms), immer als Differenz vergleichen, damit der Überlauf nicht stört.
- Code, Kommentare, Commits englisch. Kommentare erklären das Warum.

## Regeln für die Bewegung
- Stopp gilt immer und wird nie verworfen.
- Hoch/Runter läuft nur, solange die Haltezeit erneuert wird (`RefreshHold`). Der Controller erzwingt das selbst.
- Gegenrichtung während der Fahrt hält nur an; gefahren wird erst nach neuem Tastendruck.
- `Source::kRemote` (Aufrufer, der keine Taste der Platine ist) hat seit dem Wegfall des ESP32 keinen Benutzer. Die strengeren Regeln bleiben getestet. Ein Stopp davon hält auch eine lokale Fahrt an.
- Nach einem Hindernis oder einer Schieflage ist nur die Gegenrichtung frei, bis sich der Tisch wirklich wegbewegt hat (und wieder gerade steht) oder `ClearFaults()` kam. Nie sind beide Richtungen gesperrt. Klemmt nur eine Seite, meldet sich mit den Standardwerten zuerst die Schieflage (nach rund 0,4 s). Motorfehler und unbekannte Zustände sperren alles, solange sie anliegen.
- Lokal geht vor Fern. Ohne gültige Position gibt es nur lokalen Handbetrieb.
- Hindernis: sofort Stopp und Fehlereintrag, keine automatische Gegenfahrt. Nach einem Neustart nie eine alte Fahrt fortsetzen.
- Ziel ± 10 mm. Positionen: `int32` in 0,1 mm über dem unteren Limit.

## LIN in Kürze (Details: `Docs/bekant-lin-protocol.md` 7 und 8)
- 19200 Baud, Schlitz 5 ms, 20 Schlitze = 100 ms Zyklus. Motoren: Node 8 und 9, Befehl: Node 18.
- 10 Rohschritte pro mm, Rohwert 0 ≈ 600 mm Höhe, Nachlauf rund 140 Schritte (aus LYFT, nicht gemessen).
- Befehle: `0xC4` ankündigen, `0x86` hoch, `0x85` runter, `0x87` langsam, `0x84` Stopp, `0xFC` Ruhe.
- Motorzustand `0x62` = blockiert, `0x65` = Motorfehler; Unbekanntes gilt als Fehler, nie als Ruhe.
- Reihenfolge pro Tick: erst Zeitentscheide (Haltezeit), dann `LinMaster::Tick()`, dann neue Motordaten auswerten.

## Fallen
- `SimulatedDesk` stempelt einen Befehl erst, wenn der Frame fertig ist. Tests auf «nächster Befehl nach Stopp» brauchen rund 8 ms Toleranz. Die Event-Warteschlange fasst 8 Einträge, in Tests zwischendurch leeren.
- Die Position hinkt einen Zyklus nach, Bremsen dauert etwa einen weiteren. Deshalb bremst der Controller um den Weg mehrerer Zyklen früher als `limit_margin_raw`.
- doctest: Ein `return` in der ersten `SUBCASE` überspringt alle weiteren still.
- Zugangsdaten und `Pcb_Controller/BekantX.kicad_pro` nie committen.

Zurück: [[00 Index]], [[Firmware STM32]]
