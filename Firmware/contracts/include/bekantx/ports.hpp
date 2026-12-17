// Hardware ports of the STM32 firmware. Implemented by Firmware/ST/target (B3) and by fakes in tests.
// No call may block, except where stated.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bekantx::port {

class IClock {
public:
    virtual ~IClock() = default;
    virtual uint32_t NowMs() const = 0;  // wraps; compare with unsigned subtraction only
};

// Raw LIN access. Protected identifier and checksum belong to core/lin.
class ILinPort {
public:
    virtual ~ILinPort() = default;
    // Sends break, sync 0x55 and then `data` (protected identifier, optional data bytes, checksum).
    // Discards bytes received earlier. Returns false only while a transmission is still running. A
    // shorted or dead bus must not block: the transmission ends and TakeBusError() reports it, so the
    // desk controller can show a fault instead of running into the watchdog.
    virtual bool Send(const uint8_t* data, size_t len) = 0;
    // Returns and removes the bytes a slave has sent since the last Send(). The port strips the echo
    // of our own transmission (the transceiver reads the bus back).
    virtual size_t Receive(uint8_t* out, size_t max) = 0;
    // True once if the echo did not match, or a framing error occurred, since the last call.
    virtual bool TakeBusError() = 0;
};

// Byte-wise non-volatile memory (24FC01: 128 bytes, 8-byte pages).
class IByteStore {
public:
    virtual ~IByteStore() = default;
    virtual bool Read(uint8_t address, uint8_t* out, size_t len) = 0;  // may block, only used at start
    // Starts writing at most one page (no page crossing). Returns false if busy or on a bad range.
    virtual bool StartWrite(uint8_t address, const uint8_t* data, size_t len) = 0;
    virtual bool Busy() = 0;
    virtual bool TakeError() = 0;  // true once if the last write failed
};

// Display with a 4-wire SPI controller (CH1115).
class IDisplayPort {
public:
    virtual ~IDisplayPort() = default;
    virtual void SetReset(bool asserted) = 0;
    // `data` must stay valid until Busy() returns false. Returns false if busy.
    virtual bool Write(bool is_command, const uint8_t* data, size_t len) = 0;
    virtual bool Busy() = 0;
};

class IButtonPort {
public:
    virtual ~IButtonPort() = default;
    virtual uint8_t ReadRaw() = 0;  // bit n = BTN_(n+1) is pressed, not debounced
};

class IStatusLed {
public:
    virtual ~IStatusLed() = default;
    virtual void Set(uint8_t red, uint8_t green, uint8_t blue) = 0;
};

}  // namespace bekantx::port
