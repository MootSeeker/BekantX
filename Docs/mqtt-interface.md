# BekantX MQTT Interface

Contract between the ESP32-C3 firmware and Home Assistant or any other MQTT client. The ESP32-C3 only forwards
requests; the STM32 decides whether the desk moves (FR-033).

## 1. Topics

`<base>` is `<prefix>/<device_id>`, by default `bekantx/desk001`.

| Topic | Direction | Retained | Content |
| --- | --- | --- | --- |
| `<base>/command` | to the desk | no, retained messages are ignored | JSON command |
| `<base>/state` | from the desk | yes | JSON state |
| `<base>/available` | from the desk | yes, also the last will | `online` or `offline` |

`online` means that the ESP32-C3 is connected **and** the STM32 answers on the SPI link. If the link is down, the
ESP32-C3 publishes `offline`. It never publishes a state that the STM32 has not reported.

## 2. Commands

```json
{"action": "goto_preset", "preset": 2}
```

| `action` | Extra field | Effect |
| --- | --- | --- |
| `move_up`, `move_down` | - | moves until `stop`, the limit, a local key, a fault or loss of the connection |
| `stop` | - | stops; never dropped, never filtered as a duplicate, overtakes queued commands |
| `goto_position` | `position`: integer 0 to 100 | moves to this percentage of the travel range |
| `goto_preset` | `preset`: integer 1 to 4 | moves to memory position M1 to M4 |
| `save_preset` | `preset`: integer 1 to 4 | stores the current position |
| `delete_preset` | `preset`: integer 1 to 4 | clears a memory position |
| `clear_faults` | - | acknowledges and clears recorded faults |

Invalid JSON, unknown actions, missing or out-of-range fields, non-integer numbers and messages longer than 255 bytes
are rejected without any effect. A message that arrives in several fragments is rejected as a whole. Commands other than
`stop` received while the link to the STM32 is down are discarded, not queued. A command that could not be forwarded within one second is dropped as
well, `stop` excepted. An identical command within 500 ms counts as a repetition.

If Wi-Fi or MQTT is lost during a remote motion, the ESP32-C3 sends `STOP` to the STM32 and releases the lease. A broker
that goes silent without closing the connection is only noticed through the MQTT keepalive (10 s by default); until then the
motion continues to its target or the limit.

## 3. State

```json
{"state":"moving_up","height_cm":84.3,"position_pct":37,"preset":0,"position_valid":true,"restricted":false,"fault":"none","presets":[true,true,false,false]}
```

| Field | Values |
| --- | --- |
| `state` | `idle`, `moving_up`, `moving_down`, `calibrating`, `error`. Braking and the start-up of the STM32 count as `idle` |
| `height_cm` | height above the floor with one decimal, `null` if the position is not valid |
| `position_pct` | 0 to 100, `null` if the position is not valid |
| `preset` | 1 to 4 if the desk stands within the tolerance of a memory position, otherwise 0 |
| `position_valid`, `restricted` | `true` or `false` |
| `fault` | `none`, `obstruction`, `motor_error`, `drift`, `lin_lost`, `startup_failed`, `storage_invalid`, `position_invalid`, `internal`; the lowest active bit wins, then the lowest recorded one |
| `presets` | which memory positions are in use |

The state is published on every change and at least every 60 s. Changes of the position alone are published at most every
500 ms; start, end and faults at once.

## 4. Home Assistant Discovery

All entities belong to one device and use `<base>/available`.

| Entity | Purpose |
| --- | --- |
| `cover` | up, down, stop, position in percent |
| `button` × 4 | move to M1 to M4 |
| `button` × 4 | store M1 to M4 (category `config`) |
| `button` | clear faults (category `diagnostic`) |
| `sensor` | height in cm |
| `sensor` | fault (category `diagnostic`) |

## 5. Security

The broker's user name and password protect access (NFR-008). Anyone who may publish to the command topic can move the
desk. TLS is an open item.
