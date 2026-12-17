#include "mqtt/MqttStatePublisher.hpp"

#include <algorithm>
#include <cstdlib>

#include "Json.hpp"
#include "bekantx/config.hpp"

namespace mqtt {

using bekantx::desk::MotionState;
using bekantx::desk::SystemState;

const std::array<const char*, 9> kFaultNames = {
    "none",           "obstruction",     "motor_error",      "drift",    "lin_lost",
    "startup_failed", "storage_invalid", "position_invalid", "internal",
};

namespace {

/* Availability and state are published with QoS 0 on purpose. With QoS 1 the client keeps unconfirmed
 * messages and repeats them after a reconnect, where an old "online" or an old state could overwrite the
 * current one. Nothing gets lost: both are published again after every connect. */
constexpr int kStateQos = 0;

const char* StateName(const DeskReport& report)
{
    if (report.system == SystemState::kFault) {
        return "error";
    }
    if (report.system == SystemState::kCalibrating) {
        return "calibrating";
    }
    switch (report.motion) {
        case MotionState::kMovingUp:    return "moving_up";
        case MotionState::kMovingDown:  return "moving_down";
        case MotionState::kCalibrating: return "calibrating";
        case MotionState::kIdle:
        case MotionState::kStopping:    break;  /* the contract has no value for the short coasting */
    }
    return "idle";
}

/* 1..4 if the desk stands at a memory position, otherwise 0. The closest one wins. */
int CurrentPreset(const DeskReport& report)
{
    if (!report.position_valid || report.motion != MotionState::kIdle) {
        return 0;
    }
    int best = 0;
    int64_t best_distance = int64_t{bekantx::desk::DeskConfig{}.target_tolerance_0_1mm} + 1;
    for (size_t i = 0; i < report.presets.size(); ++i) {
        const int64_t distance = std::llabs(int64_t{report.presets[i].position} - report.position);
        if (report.presets[i].used && distance < best_distance) {
            best = static_cast<int>(i) + 1;
            best_distance = distance;
        }
    }
    return best;
}

double HeightCm(const DeskReport& report)
{
    const int64_t height = int64_t{report.lower_limit_height} + report.position;  /* 0.1 mm */
    const int64_t millimetres = (height + (height >= 0 ? 5 : -5)) / 10;
    return static_cast<double>(millimetres) / 10.0;
}

int PositionPercent(const DeskReport& report)
{
    const int64_t upper = report.upper_limit;
    const int64_t position = std::clamp<int64_t>(report.position, 0, upper);
    return static_cast<int>((position * 100 + upper / 2) / upper);
}

bool SameExceptPosition(const DeskReport& a, const DeskReport& b)
{
    const bool same_presets = std::equal(a.presets.begin(), a.presets.end(), b.presets.begin(),
                                         [](const auto& x, const auto& y) { return x.used == y.used; });
    return a.system == b.system && a.motion == b.motion && a.active_faults == b.active_faults &&
           a.latched_faults == b.latched_faults && a.position_valid == b.position_valid &&
           a.restricted == b.restricted && same_presets;
}

}  // namespace

const char* FaultName(uint16_t active, uint16_t latched)
{
    const uint16_t shown = active != 0 ? active : latched;
    if (shown == 0) {
        return kFaultNames[0];
    }
    size_t bit = 0;
    while ((shown & (1u << bit)) == 0) {
        ++bit;
    }
    /* A bit this firmware does not know is still a fault and must not read as "none". */
    return bit + 1 < kFaultNames.size() ? kFaultNames[bit + 1] : "internal";
}

std::string BuildStateJson(const DeskReport& report)
{
    const JsonPtr root(cJSON_CreateObject());
    cJSON* const json = root.get();
    bool ok = json != nullptr;
    ok = ok && cJSON_AddStringToObject(json, "state", StateName(report)) != nullptr;
    ok = ok && (report.position_valid ? cJSON_AddNumberToObject(json, "height_cm", HeightCm(report))
                                      : cJSON_AddNullToObject(json, "height_cm")) != nullptr;
    ok = ok && (report.position_valid && report.upper_limit > 0
                    ? cJSON_AddNumberToObject(json, "position_pct", PositionPercent(report))
                    : cJSON_AddNullToObject(json, "position_pct")) != nullptr;
    ok = ok && cJSON_AddNumberToObject(json, "preset", CurrentPreset(report)) != nullptr;
    ok = ok && cJSON_AddBoolToObject(json, "position_valid", report.position_valid) != nullptr;
    ok = ok && cJSON_AddBoolToObject(json, "restricted", report.restricted) != nullptr;
    ok = ok && cJSON_AddStringToObject(json, "fault", FaultName(report.active_faults, report.latched_faults)) != nullptr;
    cJSON* const presets = ok ? cJSON_AddArrayToObject(json, "presets") : nullptr;
    ok = ok && presets != nullptr;
    for (const auto& preset : report.presets) {
        ok = ok && cJSON_AddItemToArray(presets, cJSON_CreateBool(preset.used)) != 0;
    }
    return ok ? PrintJson(json) : std::string();
}

MqttStatePublisher::MqttStatePublisher(IMqttPort& port, const MqttTopics& topics)
    : port_(port)
    , topics_(topics)
{
}

void MqttStatePublisher::OnConnected()
{
    availability_ = Availability::kUnknown;
    state_known_ = false;
}

void MqttStatePublisher::Update(const DeskReport* report, uint32_t now_ms)
{
    if (report == nullptr) {
        _publish_availability(Availability::kOffline);
        state_known_ = false;
        return;
    }

    const std::string json = BuildStateJson(*report);
    if (json.empty()) {
        return;
    }
    if (_state_due(*report, json, now_ms)) {
        if (!port_.PublishRetained(topics_.state, json, kStateQos)) {
            return;
        }
        state_known_ = true;
        last_json_ = json;
        last_report_ = *report;
        last_publish_ms_ = now_ms;
    }
    /* After the state: the broker may still hold one from before the link went down. */
    _publish_availability(Availability::kOnline);
}

void MqttStatePublisher::_publish_availability(Availability value)
{
    if (availability_ != value &&
        port_.PublishRetained(topics_.available, value == Availability::kOnline ? "online" : "offline", kStateQos)) {
        availability_ = value;
    }
}

bool MqttStatePublisher::_state_due(const DeskReport& report, const std::string& json, uint32_t now_ms) const
{
    const uint32_t elapsed = now_ms - last_publish_ms_;
    if (!state_known_ || elapsed >= kRefreshIntervalMs) {
        return true;
    }
    if (json == last_json_) {
        return false;
    }
    /* Only the running position is throttled. Start, end and faults are worth an immediate message. */
    const bool only_position_changed = report.motion != MotionState::kIdle && SameExceptPosition(report, last_report_);
    return !only_position_changed || elapsed >= kMotionIntervalMs;
}

}  // namespace mqtt
