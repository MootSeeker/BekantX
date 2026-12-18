#include "mqtt/MqttDiscovery.hpp"

#include <cstdint>
#include <iterator>
#include <utility>

#include "Json.hpp"
#include "mqtt/IMqttPort.hpp"
#include "mqtt/MqttStatePublisher.hpp"

namespace mqtt {

namespace {

enum class Kind : uint8_t { kCover, kGotoPreset, kSavePreset, kClearFaults, kHeight, kFault };

struct Entity {
    Kind kind;
    uint8_t preset;
    const char* component;
    const char* key;
};

constexpr Entity kEntities[] = {
    {Kind::kCover, 0, "cover", "desk"},
    {Kind::kGotoPreset, 1, "button", "goto_m1"},
    {Kind::kGotoPreset, 2, "button", "goto_m2"},
    {Kind::kGotoPreset, 3, "button", "goto_m3"},
    {Kind::kGotoPreset, 4, "button", "goto_m4"},
    {Kind::kSavePreset, 1, "button", "save_m1"},
    {Kind::kSavePreset, 2, "button", "save_m2"},
    {Kind::kSavePreset, 3, "button", "save_m3"},
    {Kind::kSavePreset, 4, "button", "save_m4"},
    {Kind::kClearFaults, 0, "button", "clear_faults"},
    {Kind::kHeight, 0, "sensor", "height"},
    {Kind::kFault, 0, "sensor", "fault"},
};

/* Collects failures, so that a message with a missing field is never published. */
class ObjectWriter {
public:
    explicit ObjectWriter(cJSON* object) : object_(object), ok_(object != nullptr) {}

    ObjectWriter& Add(const char* name, const std::string& value)
    {
        ok_ = ok_ && cJSON_AddStringToObject(object_, name, value.c_str()) != nullptr;
        return *this;
    }
    ObjectWriter& Add(const char* name, int value)
    {
        ok_ = ok_ && cJSON_AddNumberToObject(object_, name, value) != nullptr;
        return *this;
    }
    ObjectWriter& AddNull(const char* name)
    {
        ok_ = ok_ && cJSON_AddNullToObject(object_, name) != nullptr;
        return *this;
    }
    template <typename Strings>
    ObjectWriter& AddArray(const char* name, const Strings& values)
    {
        cJSON* const array = ok_ ? cJSON_AddArrayToObject(object_, name) : nullptr;
        ok_ = array != nullptr;
        for (const char* value : values) {
            ok_ = ok_ && cJSON_AddItemToArray(array, cJSON_CreateString(value)) != 0;
        }
        return *this;
    }
    ObjectWriter AddObject(const char* name)
    {
        return ObjectWriter(ok_ ? cJSON_AddObjectToObject(object_, name) : nullptr);
    }
    bool ok() const { return ok_; }

private:
    cJSON* object_;
    bool ok_;
};

std::string Action(const char* name) { return std::string("{\"action\":\"") + name + "\"}"; }

std::string PresetAction(const char* name, uint8_t preset)
{
    return std::string("{\"action\":\"") + name + "\",\"preset\":" + std::to_string(preset) + "}";
}

}  // namespace

MqttDiscovery::MqttDiscovery(DiscoveryConfig config) : config_(std::move(config)) {}

size_t MqttDiscovery::EntityCount() { return std::size(kEntities); }

bool MqttDiscovery::Build(size_t index, DiscoveryMessage& out) const
{
    if (index >= EntityCount()) {
        return false;
    }
    const Entity& entity = kEntities[index];
    const MqttTopics topics(config_.topic_prefix, config_.device_id);
    const std::string device = "bekantx_" + config_.device_id;
    const std::string preset_name = "M" + std::to_string(entity.preset);

    const JsonPtr root(cJSON_CreateObject());
    ObjectWriter json(root.get());
    json.Add("unique_id", device + "_" + entity.key)
        .Add("default_entity_id", std::string(entity.component) + "." + device + "_" + entity.key)
        .Add("availability_topic", topics.available)
        .Add("qos", config_.qos);

    switch (entity.kind) {
        case Kind::kCover:
            /* The MQTT cover has no command_template, so its payloads have to be the JSON commands.
             * No name: it is the main entity and takes the name of the device. */
            json.AddNull("name")
                .Add("device_class", "blind")
                .Add("command_topic", topics.command)
                .Add("payload_open", Action("move_up"))
                .Add("payload_close", Action("move_down"))
                .Add("payload_stop", Action("stop"))
                .Add("set_position_topic", topics.command)
                .Add("set_position_template", "{\"action\":\"goto_position\",\"position\":{{ position }}}")
                .Add("state_topic", topics.state)
                .Add("value_template",
                     "{% if value_json.state == 'moving_up' %}opening"
                     "{% elif value_json.state == 'moving_down' %}closing"
                     "{% else %}stopped{% endif %}")
                .Add("position_topic", topics.state)
                /* An empty result leaves the position alone, "None" would not be a number. */
                .Add("position_template",
                     "{% if value_json.position_pct is not none %}{{ value_json.position_pct }}{% endif %}");
            break;
        case Kind::kGotoPreset:
            json.Add("name", "Move to " + preset_name)
                .Add("command_topic", topics.command)
                .Add("payload_press", PresetAction("goto_preset", entity.preset));
            break;
        case Kind::kSavePreset:
            json.Add("name", "Store " + preset_name)
                .Add("entity_category", "config")
                .Add("command_topic", topics.command)
                .Add("payload_press", PresetAction("save_preset", entity.preset));
            break;
        case Kind::kClearFaults:
            json.Add("name", "Clear faults")
                .Add("entity_category", "diagnostic")
                .Add("command_topic", topics.command)
                .Add("payload_press", Action("clear_faults"));
            break;
        case Kind::kHeight:
            json.Add("name", "Height")
                .Add("device_class", "distance")
                .Add("state_class", "measurement")
                .Add("unit_of_measurement", "cm")
                .Add("suggested_display_precision", 1)
                .Add("state_topic", topics.state)
                .Add("value_template", "{{ value_json.height_cm }}");
            break;
        case Kind::kFault:
            json.Add("name", "Fault")
                .Add("entity_category", "diagnostic")
                .Add("device_class", "enum")
                .AddArray("options", kFaultNames)
                .Add("state_topic", topics.state)
                .Add("value_template", "{{ value_json.fault }}");
            break;
    }

    ObjectWriter device_json = json.AddObject("device");
    const char* const identifiers[] = {device.c_str()};
    device_json.AddArray("identifiers", identifiers)
        .Add("name", "BekantX Standing Desk")
        .Add("manufacturer", "BekantX")
        .Add("model", "ESP32-C3 Coprocessor")
        .Add("sw_version", config_.sw_version);
    if (!json.ok() || !device_json.ok()) {
        return false;
    }

    out.topic = config_.discovery_prefix + "/" + entity.component + "/" + config_.device_id + "/" + entity.key + "/config";
    out.payload = PrintJson(root.get());
    return !out.payload.empty();
}

}  // namespace mqtt
