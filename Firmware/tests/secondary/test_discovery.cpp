// Docs/mqtt-interface.md section 4: what Home Assistant learns about the desk.
#include <doctest/doctest.h>

#include <map>
#include <set>
#include <string>

#include "json_helper.hpp"
#include "mqtt/MqttCommandHandler.hpp"
#include "mqtt/MqttDiscovery.hpp"
#include "mqtt/MqttStatePublisher.hpp"

using mqtt::CommandResult;
using mqtt::DeskAction;
using mqtt::DeskCommand;
using mqtt::DiscoveryMessage;
using mqtt::MqttDiscovery;
using test::Json;

namespace {

const std::string kBase = "bekantx/desk001";

std::map<std::string, std::string> BuildAll() {
    mqtt::DiscoveryConfig config;
    config.discovery_prefix = "homeassistant";
    config.topic_prefix = "bekantx";
    config.device_id = "desk001";
    config.sw_version = "1.2.3";
    const MqttDiscovery discovery(config);

    std::map<std::string, std::string> messages;
    for (size_t i = 0; i < MqttDiscovery::EntityCount(); ++i) {
        DiscoveryMessage message;
        REQUIRE(discovery.Build(i, message));
        CHECK_MESSAGE(messages.emplace(message.topic, message.payload).second, message.topic);
    }
    DiscoveryMessage beyond;
    CHECK_FALSE(discovery.Build(MqttDiscovery::EntityCount(), beyond));
    return messages;
}

std::string Topic(const std::string& component, const std::string& key) {
    return "homeassistant/" + component + "/desk001/" + key + "/config";
}

// What Home Assistant sends has to be a command this firmware accepts.
DeskCommand Parsed(const std::string& payload) {
    DeskCommand command;
    CHECK_MESSAGE(mqtt::ParseCommand(payload.data(), payload.size(), command) == CommandResult::kAccepted, payload);
    return command;
}

std::string Replaced(std::string text, const std::string& what, const std::string& with) {
    const size_t at = text.find(what);
    REQUIRE(at != std::string::npos);
    return text.replace(at, what.size(), with);
}

}  // namespace

TEST_CASE("Discovery contains exactly the entities of the contract") {
    std::set<std::string> expected = {Topic("cover", "desk"), Topic("button", "clear_faults"),
                                      Topic("sensor", "height"), Topic("sensor", "fault")};
    for (int i = 1; i <= 4; ++i) {
        expected.insert(Topic("button", "goto_m" + std::to_string(i)));
        expected.insert(Topic("button", "save_m" + std::to_string(i)));
    }
    std::set<std::string> actual;
    for (const auto& message : BuildAll()) actual.insert(message.first);
    CHECK(actual == expected);
}

TEST_CASE("All entities share the device and the availability and have unique IDs") {
    std::set<std::string> ids;
    std::set<std::string> entity_ids;
    for (const auto& message : BuildAll()) {
        CAPTURE(message.first);
        const Json json(message.second);
        CHECK(ids.insert(json.String("unique_id")).second);
        CHECK(entity_ids.insert(json.String("default_entity_id")).second);
        CHECK(json.String("availability_topic") == kBase + "/available");
        CHECK(json.Number("qos") == 1);
        CHECK_FALSE(json.Has("retain"));  // a retained command would be ignored

        const cJSON* device = json.Get("device");
        REQUIRE(cJSON_IsObject(device));
        const cJSON* identifiers = cJSON_GetObjectItemCaseSensitive(device, "identifiers");
        REQUIRE(cJSON_GetArraySize(identifiers) == 1);
        CHECK(std::string(cJSON_GetArrayItem(identifiers, 0)->valuestring) == "bekantx_desk001");
        const cJSON* version = cJSON_GetObjectItemCaseSensitive(device, "sw_version");
        REQUIRE(cJSON_IsString(version));
        CHECK(std::string(version->valuestring) == "1.2.3");
    }
}

TEST_CASE("The cover sends valid commands") {
    const Json json(BuildAll().at(Topic("cover", "desk")));
    CHECK(json.String("command_topic") == kBase + "/command");
    CHECK(json.String("set_position_topic") == kBase + "/command");
    CHECK(json.String("state_topic") == kBase + "/state");
    CHECK(json.String("position_topic") == kBase + "/state");
    CHECK(json.IsNull("name"));
    // Home Assistant has no such option for a cover and would send a plain "OPEN".
    CHECK_FALSE(json.Has("command_template"));

    CHECK(Parsed(json.String("payload_open")).action == DeskAction::kMoveUp);
    CHECK(Parsed(json.String("payload_close")).action == DeskAction::kMoveDown);
    CHECK(Parsed(json.String("payload_stop")).action == DeskAction::kStop);

    const DeskCommand position = Parsed(Replaced(json.String("set_position_template"), "{{ position }}", "42"));
    CHECK(position.action == DeskAction::kGotoPosition);
    CHECK(int{position.position_pct} == 42);
}

TEST_CASE("The buttons send valid commands and have the right category") {
    const auto all = BuildAll();
    for (int i = 1; i <= 4; ++i) {
        CAPTURE(i);
        const Json recall(all.at(Topic("button", "goto_m" + std::to_string(i))));
        CHECK(recall.String("command_topic") == kBase + "/command");
        CHECK_FALSE(recall.Has("entity_category"));
        CHECK(recall.String("name") == "Move to M" + std::to_string(i));
        CHECK(Parsed(recall.String("payload_press")).action == DeskAction::kGotoPreset);
        CHECK(int{Parsed(recall.String("payload_press")).preset} == i);

        const Json save(all.at(Topic("button", "save_m" + std::to_string(i))));
        CHECK(save.String("command_topic") == kBase + "/command");
        CHECK(save.String("entity_category") == "config");
        CHECK(save.String("name") == "Store M" + std::to_string(i));
        CHECK(Parsed(save.String("payload_press")).action == DeskAction::kSavePreset);
        CHECK(int{Parsed(save.String("payload_press")).preset} == i);
    }
    const Json clear(all.at(Topic("button", "clear_faults")));
    CHECK(clear.String("command_topic") == kBase + "/command");
    CHECK(clear.String("entity_category") == "diagnostic");
    CHECK(Parsed(clear.String("payload_press")).action == DeskAction::kClearFaults);
}

TEST_CASE("The sensors read fields that exist in the state") {
    const auto all = BuildAll();
    const Json state(mqtt::BuildStateJson(mqtt::DeskReport{}));

    const Json height(all.at(Topic("sensor", "height")));
    CHECK(height.String("state_topic") == kBase + "/state");
    CHECK(height.String("unit_of_measurement") == "cm");
    CHECK(height.String("value_template") == "{{ value_json.height_cm }}");
    CHECK(state.Has("height_cm"));

    const Json fault(all.at(Topic("sensor", "fault")));
    CHECK(fault.String("state_topic") == kBase + "/state");
    CHECK(fault.String("entity_category") == "diagnostic");
    CHECK(fault.String("value_template") == "{{ value_json.fault }}");
    CHECK(state.Has("fault"));

    // Home Assistant rejects an enum value that is not among the options.
    std::set<std::string> options;
    const cJSON* option = nullptr;
    cJSON_ArrayForEach(option, fault.Get("options")) options.insert(option->valuestring);
    CHECK(options.size() == 9);
    CHECK(options.count(mqtt::FaultName(0, 0)) == 1);
    for (unsigned bit = 0; bit < 16; ++bit) {
        CHECK(options.count(mqtt::FaultName(static_cast<uint16_t>(1u << bit), 0)) == 1);
    }
}
