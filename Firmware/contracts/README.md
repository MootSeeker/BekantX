# Shared contracts

Interfaces between the firmware packages. Owned by the lead (see `PLAN.md`): request a change, do not edit.

| Header | Content | Implemented by |
| --- | --- | --- |
| `link_protocol.hpp` | Opcodes, codes, payload types of the SPI link | - |
| `link_codec.hpp` | CRC, frame and payload encoding | `Firmware/common` |
| `desk_api.hpp` | `IDeskController`, `IMemorySlots`, states and faults | `core/desk`, `core/storage` |
| `ports.hpp` | Clock, LIN, EEPROM, display, keys, LED | `ST/target`, fakes in tests |
| `storage_layout.hpp` | EEPROM record | `core/storage` |
| `config.hpp` | Tunable parameters | - |
| `buttons.hpp` | Key assignment | - |

## Agreed concrete classes

Other packages construct these, so names, headers and signatures are part of the contract.

```cpp
// core/desk/include/desk/desk_controller.hpp   (A)
class bekantx::desk::DeskController final : public IDeskController {
    DeskController(port::ILinPort&, port::IClock&, const DeskConfig& = {});
    void Tick();                 // call at least once per millisecond, never blocks
    uint32_t CompletedCycles() const;  // increases while LIN schedule and control loop run (watchdog)
};

// core/hmi/include/hmi/ui_controller.hpp   (A)
class bekantx::ui::UiController final {
    UiController(port::IButtonPort&, port::IDisplayPort&, port::IStatusLed&, port::IClock&,
                 desk::IDeskController&, desk::IMemorySlots&, const desk::UiConfig& = {});
    void Tick();
};

// core/link/include/link/link_server.hpp   (B)
class bekantx::link::LinkServer final {
    LinkServer(desk::IDeskController&, desk::IMemorySlots&, port::IClock&);
    // One chip-select period. `rx` holds kTransactionSize bytes if `complete`, otherwise it is ignored.
    void OnTransaction(const uint8_t* rx, bool complete);
    // Frame for the next chip-select period. It is consumed when OnTransaction(.., true) follows.
    void PrepareTx(uint8_t (&tx)[kTransactionSize]);
    void Tick();                 // lease expiry, events
};

// core/storage/include/storage/settings_store.hpp   (B)
class bekantx::storage::SettingsStore final : public desk::IMemorySlots {
    SettingsStore(port::IByteStore&, port::IClock&);
    bool Load();                 // false: no valid record, defaults active
    void Tick();                 // writes pending changes page by page
    bool WriteFailed() const;
};

// ESP32C3/BekantX/components/bekantx_link/include/bekantx_link/link_client.hpp   (C)
// Hardware-independent, no ESP-IDF include, so the end-to-end tests can run it on the PC.
```

## Threading on the STM32

Single main loop, no RTOS. Interrupts only move bytes and set flags. Every class above is called from
the main loop only. The SPI slave interrupt swaps prepared buffers; the main loop calls `OnTransaction`
and then `PrepareTx`. The master leaves at least 2 ms between transactions.
