#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

#include "bekantx/desk_api.hpp"

namespace mqtt {

enum class DeskAction : uint8_t {
    kMoveUp,
    kMoveDown,
    kStop,
    kGotoPosition,
    kGotoPreset,
    kSavePreset,
    kDeletePreset,
    kClearFaults,
};

struct DeskCommand {
    DeskAction action = DeskAction::kStop;
    uint8_t preset = 0;        /**< 1..4, only for the preset actions */
    uint8_t position_pct = 0;  /**< 0..100, only for kGotoPosition */
    /**
     * Only for kStop. kNetworkLost means: stop a motion started remotely and release the lease. The
     * consumer must not forward it while no remote motion runs, it would stop a local key press.
     */
    bekantx::desk::StopReason stop_reason = bekantx::desk::StopReason::kUser;
};

/** One MQTT data event as the client library delivers it. Pointers are only read during the call. */
struct IncomingMessage {
    const char* topic = nullptr;  /**< null for the later fragments of a message */
    size_t topic_len = 0;
    const char* data = nullptr;
    size_t data_len = 0;          /**< length of this fragment */
    size_t total_len = 0;         /**< length of the whole message */
    size_t offset = 0;            /**< position of this fragment in the message */
    bool retained = false;
};

enum class CommandResult : uint8_t {
    kAccepted,
    kDuplicate,
    kOtherTopic,
    kRetained,
    kFragmented,
    kTooLong,
    kInvalidJson,
    kInvalidAction,
    kInvalidField,
    kNotConnected,  /**< arrived after the network was reported lost */
    kLinkDown,
    kQueueFull,
};

const char* ToString(CommandResult result);

inline constexpr size_t kMaxCommandLength = 255;
inline constexpr uint8_t kPresetCount = 4;

/** Parses and validates one JSON command. `out` is only written when the result is kAccepted. */
CommandResult ParseCommand(const char* data, size_t len, DeskCommand& out);

/**
 * @class MqttCommandHandler
 * @brief Validates incoming messages and buffers the commands for the link to the STM32.
 *
 * Contract: Docs/mqtt-interface.md section 2. A stop is kept outside of the queue, so it can neither be
 * lost to a full queue nor wait behind other commands. It also discards everything queued before it.
 *
 * No ESP-IDF or FreeRTOS dependency. Thread-safe: the MQTT task writes, the link task reads. The lock is
 * only held for a few copies, never while parsing.
 */
class MqttCommandHandler {
public:
    static constexpr size_t kMaxQueueDepth = 32;
    static constexpr uint32_t kDedupWindowMs = 500;
    /** A command the link could not take for this long is stale and must not move the desk anymore. */
    static constexpr uint32_t kMaxCommandAgeMs = 1000;

    MqttCommandHandler(std::string command_topic, size_t queue_depth);

    CommandResult HandleMessage(const IncomingMessage& message, uint32_t now_ms);

    /** Next command, a stop always first. Returns false if there is none. */
    bool Pop(DeskCommand& out, uint32_t now_ms);

    void OnConnected();

    /** Wi-Fi or broker lost: discards the queue and issues a stop with reason kNetworkLost. */
    void OnConnectionLost();

    /** While the link is down everything except a stop is discarded. Initially down. */
    void SetLinkUp(bool up);

private:
    struct Entry {
        DeskCommand command;
        uint32_t received_ms = 0;
    };

    void _clear_queue();

    const std::string command_topic_;
    const size_t depth_;

    std::mutex mutex_;  /* guards everything below */
    std::array<Entry, kMaxQueueDepth> queue_ = {};
    size_t head_ = 0;
    size_t count_ = 0;

    bool stop_pending_ = false;
    bekantx::desk::StopReason stop_reason_ = bekantx::desk::StopReason::kUser;

    bool connected_ = false;
    bool link_up_ = false;

    bool has_last_ = false;  /* last_ is the command a repetition is compared with */
    Entry last_ = {};
};

}  // namespace mqtt
