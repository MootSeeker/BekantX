# Shared contracts

Interfaces between the firmware packages. Owned by the lead (see `PLAN.md`): request a change, do not edit.

| Header | Content | Implemented by |
| --- | --- | --- |
| `crc16.hpp` | CRC-16 of the stored settings | `Firmware/common` |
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

// core/storage/include/storage/settings_store.hpp   (B)
class bekantx::storage::SettingsStore final : public desk::IMemorySlots {
    SettingsStore(port::IByteStore&, port::IClock&);
    bool Load();                 // false: no valid record, defaults active
    void Tick();                 // writes pending changes page by page
    bool WriteFailed() const;
};
```

## Threading on the STM32

Single main loop, no RTOS. Interrupts only move bytes and set flags. Every class above is called from
the main loop only.
