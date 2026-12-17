# BekantX ESP32-C3 firmware (secondary controller)

ESP-IDF C++ firmware of the optional network coprocessor of [BekantX](../../../README.md). It connects the desk
to Wi-Fi and Home Assistant. Desk motion and every safety rule stay on the STM32 primary controller; this
firmware only forwards requests, and the primary validates them (see [`Docs/architecture.md`](../../../Docs/architecture.md)).

## Features

- Wi-Fi manager: captive-portal provisioning with DNS redirect. New credentials are stored once they have worked;
  stored ones are retried without limit (backoff up to 60 s), so the device recovers from any router outage
- MQTT client after [`Docs/mqtt-interface.md`](../../../Docs/mqtt-interface.md): validated commands, stop with
  priority, state and availability
- Home Assistant MQTT discovery (retained config, switchable in Kconfig)
- Status LED (WS2812/SK6812) with animations, GPIO and count in Kconfig

There is no deep sleep: the ESP32-C3 wakes up only through GPIO 0 to 5, and the board has no wake signal there.

Planned: the SPI mailbox link to the STM32 ([`Docs/inter-controller-protocol.md`](../../../Docs/inter-controller-protocol.md)).
Until it calls `MqttService::OnDeskReport()`, the desk is `offline` and every motion command is discarded.
The development plan is in [`APPLICATION_PLAN.md`](APPLICATION_PLAN.md).

## Layout

```
main/main.c                       thin C entry point, starts the C++ application
components/bekantx_application    application, Wi-Fi manager, status indicator
components/bekantx_mqtt           MQTT service, discovery, command handler, state publisher
components/bekantx_contracts      include path of the interfaces shared with the STM32 (Firmware/contracts)
components/bekantx_drivers        LED driver and animator (WS2812 transport)
components/bekantx_libs           provisioning (captive portal, DNS hijack)
components/bekantx_utils          C/C++ bridge
```

`MqttCommandHandler`, `MqttStatePublisher`, `MqttDiscovery` and `WifiRetryPolicy` contain the logic and do not depend
on ESP-IDF or FreeRTOS. They are tested on the PC (`Firmware/tests/secondary`); `MqttService` and `WifiManager`
connect them with the hardware.

## Build

From the repository root, with the tools in WSL: `bash Firmware/tools/check.sh esp` builds the firmware,
`bash Firmware/tools/check.sh host secondary` runs the tests. An `sdkconfig` from an earlier build keeps its values
when `sdkconfig.defaults` changes; delete it in that case.

Directly with `idf.py`: requires ESP-IDF 6 (the dev container in `.devcontainer/` provides one).

```bash
idf.py set-target esp32c3
idf.py menuconfig             # "BekantX WiFi Manager", "BekantX MQTT Service", "BekantX Status LED"
idf.py build flash monitor
```

Defaults live in `sdkconfig.defaults`. Never commit an `sdkconfig` with credentials: it is ignored on purpose,
and Wi-Fi and MQTT credentials are entered at runtime through the captive portal and stored in NVS.

> [!NOTE]
> The firmware has been built and its logic tested on the PC, but it has not run on the controller board yet.

## License

[GPL-3.0-or-later](../../../LICENSES/GPL-3.0-or-later.txt)
