#pragma once

#include <cstddef>
#include <string>

namespace mqtt {

struct DiscoveryConfig {
    std::string discovery_prefix;  /**< "homeassistant" unless changed in Home Assistant */
    std::string topic_prefix;
    std::string device_id;
    std::string sw_version;
    int qos = 1;                   /**< used by Home Assistant to send commands */
};

struct DiscoveryMessage {
    std::string topic;
    std::string payload;
};

/**
 * @class MqttDiscovery
 * @brief Builds the retained Home Assistant discovery messages, Docs/mqtt-interface.md section 4.
 *
 * One message per entity, built one at a time to keep the heap usage low.
 * No ESP-IDF or FreeRTOS dependency.
 */
class MqttDiscovery {
public:
    explicit MqttDiscovery(DiscoveryConfig config);

    static size_t EntityCount();

    /** Returns false if `index` is not below EntityCount() or on lack of memory. */
    bool Build(size_t index, DiscoveryMessage& out) const;

private:
    const DiscoveryConfig config_;
};

}  // namespace mqtt
