// Docs/mqtt-interface.md sections 1 and 3: content and timing of the state and availability topics.
#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

#include "json_helper.hpp"
#include "mqtt/MqttStatePublisher.hpp"

using bekantx::desk::MotionState;
using bekantx::desk::SystemState;
using mqtt::BuildStateJson;
using mqtt::DeskReport;
using mqtt::MqttStatePublisher;
using test::Json;

namespace {

DeskReport ReadyReport() {
    DeskReport report;
    report.system = SystemState::kReady;
    report.position_valid = true;
    report.position = 2430;  // 24.3 cm above the lower limit
    report.upper_limit = 6500;
    report.lower_limit_height = 6000;
    report.presets[0] = {true, 1000};
    report.presets[1] = {true, 5000};
    return report;
}

struct FakePort : mqtt::IMqttPort {
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<int> qos;
    bool fail = false;
    bool PublishRetained(const std::string& topic, const std::string& payload, int level) override {
        if (fail) return false;
        sent.emplace_back(topic, payload);
        qos.push_back(level);
        return true;
    }
};

const std::string kState = "bekantx/desk001/state";
const std::string kAvailable = "bekantx/desk001/available";

struct PublisherFixture {
    FakePort port;
    MqttStatePublisher publisher{port, mqtt::MqttTopics("bekantx", "desk001")};
    DeskReport report = ReadyReport();
    uint32_t now = 5000;

    size_t Update() {
        port.sent.clear();
        publisher.Update(&report, now);
        return port.sent.size();
    }
};

}  // namespace

TEST_CASE("State JSON has exactly the fields of the contract") {
    DeskReport report = ReadyReport();
    report.motion = MotionState::kMovingUp;
    CHECK(BuildStateJson(report) ==
          R"({"state":"moving_up","height_cm":84.3,"position_pct":37,"preset":0,"position_valid":true,)"
          R"("restricted":false,"fault":"none","presets":[true,true,false,false]})");
}

TEST_CASE("Without a valid position height and percentage are null and no preset is shown") {
    DeskReport report = ReadyReport();
    report.system = SystemState::kRestricted;
    report.position_valid = false;
    report.restricted = true;
    report.position = 1000;  // would match M1
    const Json json(BuildStateJson(report));
    CHECK(json.IsNull("height_cm"));
    CHECK(json.IsNull("position_pct"));
    CHECK(json.Number("preset") == 0);
    CHECK(cJSON_IsFalse(json.Get("position_valid")));
    CHECK(cJSON_IsTrue(json.Get("restricted")));
    CHECK(json.String("state") == "idle");
}

TEST_CASE("Percentage stays within 0 to 100 and survives a missing upper limit") {
    DeskReport report = ReadyReport();
    const auto percent = [&report](int32_t position) {
        report.position = position;
        return Json(BuildStateJson(report)).Number("position_pct");
    };
    CHECK(percent(0) == 0);
    CHECK(percent(6500) == 100);
    CHECK(percent(6600) == 100);
    CHECK(percent(-50) == 0);
    CHECK(percent(3250) == 50);

    report.upper_limit = 0;
    CHECK(Json(BuildStateJson(report)).IsNull("position_pct"));
}

TEST_CASE("Height is rounded to one decimal") {
    DeskReport report = ReadyReport();
    const auto height = [&report](int32_t position) {
        report.position = position;
        return Json(BuildStateJson(report)).Number("height_cm");
    };
    CHECK(height(0) == doctest::Approx(60.0));
    CHECK(height(14) == doctest::Approx(60.1));
    CHECK(height(15) == doctest::Approx(60.2));
}

TEST_CASE("State names") {
    const auto name = [](SystemState system, MotionState motion) {
        DeskReport report = ReadyReport();
        report.system = system;
        report.motion = motion;
        return Json(BuildStateJson(report)).String("state");
    };
    CHECK(name(SystemState::kReady, MotionState::kIdle) == "idle");
    CHECK(name(SystemState::kReady, MotionState::kMovingUp) == "moving_up");
    CHECK(name(SystemState::kRestricted, MotionState::kMovingDown) == "moving_down");
    CHECK(name(SystemState::kReady, MotionState::kStopping) == "idle");
    CHECK(name(SystemState::kCalibrating, MotionState::kMovingDown) == "calibrating");
    CHECK(name(SystemState::kReady, MotionState::kCalibrating) == "calibrating");
    CHECK(name(SystemState::kFault, MotionState::kIdle) == "error");
    CHECK(name(SystemState::kFault, MotionState::kMovingUp) == "error");
    CHECK(name(SystemState::kBoot, MotionState::kIdle) == "idle");
    CHECK(name(SystemState::kStartup, MotionState::kIdle) == "idle");
}

TEST_CASE("Every fault has its name, active and recorded") {
    using namespace bekantx::desk;
    const std::pair<uint16_t, std::string> faults[] = {
        {kFaultObstruction, "obstruction"},   {kFaultMotorError, "motor_error"},
        {kFaultDrift, "drift"},               {kFaultLinLost, "lin_lost"},
        {kFaultStartup, "startup_failed"},    {kFaultStorage, "storage_invalid"},
        {kFaultPosition, "position_invalid"}, {kFaultInternal, "internal"},
    };
    DeskReport report = ReadyReport();
    for (const auto& fault : faults) {
        CAPTURE(fault.second);
        report.active_faults = fault.first;
        report.latched_faults = 0;
        CHECK(Json(BuildStateJson(report)).String("fault") == fault.second);
        report.active_faults = 0;
        report.latched_faults = fault.first;
        CHECK(Json(BuildStateJson(report)).String("fault") == fault.second);
    }
    const auto name = [](unsigned active, unsigned latched) {
        return std::string(mqtt::FaultName(static_cast<uint16_t>(active), static_cast<uint16_t>(latched)));
    };
    CHECK(name(0, 0) == "none");
    // Lowest bit first, active before recorded.
    CHECK(name(kFaultLinLost | kFaultDrift, kFaultObstruction) == "drift");
    CHECK(name(0, kFaultInternal | kFaultStorage) == "storage_invalid");
    // A fault of a newer STM32 firmware must not look like "none".
    CHECK(name(1u << 8, 0) == "internal");
    CHECK(name(1u << 15, 0) == "internal");
}

TEST_CASE("The preset is shown within the tolerance, the closest one wins") {
    DeskReport report = ReadyReport();
    const auto preset = [&report](int32_t position) {
        report.position = position;
        return Json(BuildStateJson(report)).Number("preset");
    };
    CHECK(preset(1000) == 1);
    CHECK(preset(1100) == 1);
    CHECK(preset(900) == 1);
    CHECK(preset(1101) == 0);
    CHECK(preset(899) == 0);
    CHECK(preset(5000) == 2);
    CHECK(preset(0) == 0);  // M3 and M4 are empty, their position is 0

    report.presets[3] = {true, 1080};
    CHECK(preset(1030) == 1);
    CHECK(preset(1060) == 4);

    report.motion = MotionState::kMovingUp;
    CHECK(preset(1000) == 0);
}

TEST_CASE_FIXTURE(PublisherFixture, "Without a link only offline is published") {
    publisher.OnConnected();
    for (int i = 0; i < 1000; ++i) publisher.Update(nullptr, now += 100);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent[0].first == kAvailable);
    CHECK(port.sent[0].second == "offline");
}

TEST_CASE_FIXTURE(PublisherFixture, "The state comes before online, also after a link loss") {
    publisher.OnConnected();
    REQUIRE(Update() == 2);
    CHECK(port.sent[0].first == kState);
    CHECK(port.sent[1].first == kAvailable);
    CHECK(port.sent[1].second == "online");
    CHECK(Update() == 0);

    port.sent.clear();
    publisher.Update(nullptr, now);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent[0].first == kAvailable);
    CHECK(port.sent[0].second == "offline");

    // Same content as before, but the desk was unknown in between.
    REQUIRE(Update() == 2);
    CHECK(port.sent[0].first == kState);
    CHECK(port.sent[1].second == "online");
}

TEST_CASE_FIXTURE(PublisherFixture, "Everything is published again after a reconnect") {
    publisher.OnConnected();
    CHECK(Update() == 2);
    CHECK(Update() == 0);
    publisher.OnConnected();
    CHECK(Update() == 2);
}

TEST_CASE_FIXTURE(PublisherFixture, "State and availability use QoS 0, so nothing old is repeated later") {
    publisher.OnConnected();
    Update();
    publisher.Update(nullptr, now);
    REQUIRE(port.qos.size() == 3);
    for (const int level : port.qos) CHECK(level == 0);
}

TEST_CASE_FIXTURE(PublisherFixture, "The position is published every 500 ms during a motion") {
    publisher.OnConnected();
    Update();

    report.motion = MotionState::kMovingUp;
    CHECK(Update() == 1);  // the start immediately

    size_t published = 0;
    for (int i = 0; i < 100; ++i) {  // 10 s
        now += 100;
        report.position += 20;
        published += Update();
    }
    CHECK(published == 20);

    now += 100;
    report.position += 20;
    REQUIRE(Update() == 0);
    report.latched_faults = bekantx::desk::kFaultObstruction;
    CHECK(Update() == 1);  // a fault does not wait
    report.position += 20;
    report.motion = MotionState::kIdle;
    REQUIRE(Update() == 1);  // neither does the end
    CHECK(Json(port.sent[0].second).String("state") == "idle");
}

TEST_CASE_FIXTURE(PublisherFixture, "An unchanged state is refreshed every 60 s") {
    publisher.OnConnected();
    Update();
    now += 59999;
    CHECK(Update() == 0);
    now += 1;
    CHECK(Update() == 1);
    CHECK(Update() == 0);
}

TEST_CASE_FIXTURE(PublisherFixture, "A failed publish is repeated, and online waits for the state") {
    publisher.OnConnected();
    port.fail = true;
    CHECK(Update() == 0);
    port.fail = false;
    REQUIRE(Update() == 2);
    CHECK(port.sent[0].first == kState);

    port.fail = true;
    publisher.Update(nullptr, now);
    port.fail = false;
    port.sent.clear();
    publisher.Update(nullptr, now);
    REQUIRE(port.sent.size() == 1);
    CHECK(port.sent[0].second == "offline");
}
