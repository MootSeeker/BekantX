#pragma once

#include <string>

namespace mqtt {

/** Outgoing side of the MQTT client. Implemented by MqttService and by a fake broker in the tests. */
class IMqttPort {
public:
    virtual ~IMqttPort() = default;
    /** Publishes a retained message. Returns false if the client did not take it. */
    virtual bool PublishRetained(const std::string& topic, const std::string& payload, int qos) = 0;
};

/** Topics of one desk, Docs/mqtt-interface.md section 1. */
struct MqttTopics {
    std::string command;
    std::string state;
    std::string available;

    MqttTopics(const std::string& prefix, const std::string& device_id)
        : command(prefix + "/" + device_id + "/command")
        , state(prefix + "/" + device_id + "/state")
        , available(prefix + "/" + device_id + "/available")
    {
    }
};

}  // namespace mqtt
