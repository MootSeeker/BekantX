#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "bekantx/desk_api.hpp"
#include "bekantx/storage_layout.hpp"
#include "mqtt/IMqttPort.hpp"

namespace mqtt {

/**
 * Everything the STM32 has reported, in the units of the link protocol (0.1 mm above the lower limit).
 * Filled from GET_STATUS_SUMMARY, GET_EXTENDED_STATUS, GET_FAULTS and the memory commands.
 */
struct DeskReport {
    struct Preset {
        bool used = false;
        int32_t position = 0;
    };

    bekantx::desk::SystemState system = bekantx::desk::SystemState::kBoot;
    bekantx::desk::MotionState motion = bekantx::desk::MotionState::kIdle;
    uint16_t active_faults = 0;
    uint16_t latched_faults = 0;
    bool position_valid = false;
    bool restricted = false;
    int32_t position = 0;
    int32_t upper_limit = 0;
    int32_t lower_limit_height = 0;  /**< above the floor */
    std::array<Preset, bekantx::storage::kMemorySlotCount> presets = {};
};

/** Fault names of the state topic. Index 0 is "none", index n + 1 belongs to fault bit n. */
extern const std::array<const char*, 9> kFaultNames;

/** The fault to show: the lowest active bit, otherwise the lowest recorded one. */
const char* FaultName(uint16_t active, uint16_t latched);

/** Payload of the state topic, Docs/mqtt-interface.md section 3. Empty on lack of memory. */
std::string BuildStateJson(const DeskReport& report);

/**
 * @class MqttStatePublisher
 * @brief Decides when the state and the availability are published.
 *
 * No ESP-IDF or FreeRTOS dependency. Not thread-safe, used by the MQTT service task only.
 */
class MqttStatePublisher {
public:
    static constexpr uint32_t kMotionIntervalMs = 500;
    static constexpr uint32_t kRefreshIntervalMs = 60000;

    MqttStatePublisher(IMqttPort& port, const MqttTopics& topics);

    /** Call after every (re)connect: what the broker holds is unknown again. */
    void OnConnected();

    /**
     * Publishes whatever is due. Call periodically while connected; a failed publish is repeated.
     * @param report  Latest report, or nullptr while the STM32 does not answer.
     */
    void Update(const DeskReport* report, uint32_t now_ms);

private:
    enum class Availability : uint8_t { kUnknown, kOffline, kOnline };

    void _publish_availability(Availability value);
    bool _state_due(const DeskReport& report, const std::string& json, uint32_t now_ms) const;

    IMqttPort& port_;
    const MqttTopics topics_;
    Availability availability_ = Availability::kUnknown;
    bool state_known_ = false;  /* the broker holds last_json_ */
    std::string last_json_;
    DeskReport last_report_ = {};
    uint32_t last_publish_ms_ = 0;
};

}  // namespace mqtt
