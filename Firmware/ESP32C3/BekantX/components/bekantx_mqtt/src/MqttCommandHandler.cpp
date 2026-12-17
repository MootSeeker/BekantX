#include "mqtt/MqttCommandHandler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

#include "Json.hpp"

namespace mqtt {

using bekantx::desk::StopReason;

namespace {

/* A command is one flat object. cJSON parses recursively, so 255 opening brackets would overflow the
 * stack of the MQTT task. */
constexpr int kMaxBrackets = 8;

struct ActionName {
    const char* name;
    DeskAction action;
};

constexpr ActionName kActions[] = {
    {"move_up", DeskAction::kMoveUp},
    {"move_down", DeskAction::kMoveDown},
    {"stop", DeskAction::kStop},
    {"goto_position", DeskAction::kGotoPosition},
    {"goto_preset", DeskAction::kGotoPreset},
    {"save_preset", DeskAction::kSavePreset},
    {"delete_preset", DeskAction::kDeletePreset},
    {"clear_faults", DeskAction::kClearFaults},
};

/* cJSON's valueint truncates 2.7 to 2 and saturates, so only valuedouble is usable for validation. */
bool ReadInteger(const cJSON* object, const char* name, uint8_t min, uint8_t max, uint8_t& out)
{
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    const double value = item->valuedouble;
    if (!(value >= min && value <= max) || value != std::floor(value)) {
        return false;
    }
    out = static_cast<uint8_t>(value);
    return true;
}

bool SameCommand(const DeskCommand& a, const DeskCommand& b)
{
    return a.action == b.action && a.preset == b.preset && a.position_pct == b.position_pct;
}

bool IsJsonSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

}  // namespace

const char* ToString(CommandResult result)
{
    switch (result) {
        case CommandResult::kAccepted:      return "accepted";
        case CommandResult::kDuplicate:     return "duplicate";
        case CommandResult::kOtherTopic:    return "other topic";
        case CommandResult::kRetained:      return "retained message";
        case CommandResult::kFragmented:    return "fragmented message";
        case CommandResult::kTooLong:       return "message too long";
        case CommandResult::kInvalidJson:   return "invalid JSON";
        case CommandResult::kInvalidAction: return "missing or unknown action";
        case CommandResult::kInvalidField:  return "missing or invalid field";
        case CommandResult::kNotConnected:  return "network lost";
        case CommandResult::kLinkDown:      return "no link to the desk controller";
        case CommandResult::kQueueFull:     return "queue full";
    }
    return "?";
}

CommandResult ParseCommand(const char* data, size_t len, DeskCommand& out)
{
    if (len > kMaxCommandLength) {
        return CommandResult::kTooLong;
    }
    if (data == nullptr || len == 0) {
        return CommandResult::kInvalidJson;
    }
    const char* const end = data + len;
    if (std::count_if(data, end, [](char c) { return c == '{' || c == '['; }) > kMaxBrackets) {
        return CommandResult::kInvalidJson;
    }

    const char* parse_end = nullptr;
    const JsonPtr root(cJSON_ParseWithLengthOpts(data, len, &parse_end, 0));
    /* cJSON accepts anything behind the first value, the contract does not. */
    if (!cJSON_IsObject(root.get()) || !std::all_of(parse_end, end, IsJsonSpace)) {
        return CommandResult::kInvalidJson;
    }

    const cJSON* action = cJSON_GetObjectItemCaseSensitive(root.get(), "action");
    if (!cJSON_IsString(action)) {
        return CommandResult::kInvalidAction;
    }
    const auto* const known = std::find_if(std::begin(kActions), std::end(kActions), [action](const ActionName& a) {
        return std::strcmp(a.name, action->valuestring) == 0;
    });
    if (known == std::end(kActions)) {
        return CommandResult::kInvalidAction;
    }

    DeskCommand command;
    command.action = known->action;
    bool valid = true;
    switch (command.action) {
        case DeskAction::kGotoPosition:
            valid = ReadInteger(root.get(), "position", 0, 100, command.position_pct);
            break;
        case DeskAction::kGotoPreset:
        case DeskAction::kSavePreset:
        case DeskAction::kDeletePreset:
            valid = ReadInteger(root.get(), "preset", 1, kPresetCount, command.preset);
            break;
        case DeskAction::kMoveUp:
        case DeskAction::kMoveDown:
        case DeskAction::kStop:
        case DeskAction::kClearFaults:
            break;
    }
    if (!valid) {
        return CommandResult::kInvalidField;
    }
    out = command;
    return CommandResult::kAccepted;
}

MqttCommandHandler::MqttCommandHandler(std::string command_topic, size_t queue_depth)
    : command_topic_(std::move(command_topic))
    , depth_(std::clamp<size_t>(queue_depth, 1, kMaxQueueDepth))
{
}

CommandResult MqttCommandHandler::HandleMessage(const IncomingMessage& message, uint32_t now_ms)
{
    /* Later fragments carry no topic, so this check comes first. */
    if (message.offset != 0) {
        return CommandResult::kFragmented;
    }
    if (message.topic == nullptr ||
        command_topic_.compare(0, std::string::npos, message.topic, message.topic_len) != 0) {
        return CommandResult::kOtherTopic;
    }
    /* The broker replays a retained message on every connect. It says nothing about what the user wants
     * now, and the desk must not start because the router was restarted. */
    if (message.retained) {
        return CommandResult::kRetained;
    }
    if (message.total_len > kMaxCommandLength) {
        return CommandResult::kTooLong;
    }
    if (message.data_len != message.total_len) {
        return CommandResult::kFragmented;
    }

    DeskCommand command;
    const CommandResult parsed = ParseCommand(message.data, message.data_len, command);
    if (parsed != CommandResult::kAccepted) {
        return parsed;
    }

    const std::lock_guard<std::mutex> lock(mutex_);
    if (command.action == DeskAction::kStop) {
        _clear_queue();
        stop_pending_ = true;
        stop_reason_ = StopReason::kUser;
        return CommandResult::kAccepted;
    }
    if (!connected_) {
        return CommandResult::kNotConnected;
    }
    if (!link_up_) {
        return CommandResult::kLinkDown;
    }
    if (has_last_ && now_ms - last_.received_ms < kDedupWindowMs && SameCommand(command, last_.command)) {
        return CommandResult::kDuplicate;
    }
    if (count_ == depth_) {
        return CommandResult::kQueueFull;
    }
    queue_[(head_ + count_) % depth_] = {command, now_ms};
    ++count_;
    /* Only a command that was really queued makes the next identical one a duplicate. */
    last_ = {command, now_ms};
    has_last_ = true;
    return CommandResult::kAccepted;
}

bool MqttCommandHandler::Pop(DeskCommand& out, uint32_t now_ms)
{
    const std::lock_guard<std::mutex> lock(mutex_);
    if (stop_pending_) {
        stop_pending_ = false;
        out = DeskCommand{};
        out.action = DeskAction::kStop;
        out.stop_reason = stop_reason_;
        return true;
    }
    while (count_ > 0) {
        const Entry entry = queue_[head_];
        head_ = (head_ + 1) % depth_;
        --count_;
        if (now_ms - entry.received_ms <= kMaxCommandAgeMs) {
            out = entry.command;
            return true;
        }
    }
    return false;
}

void MqttCommandHandler::OnConnected()
{
    const std::lock_guard<std::mutex> lock(mutex_);
    connected_ = true;
}

void MqttCommandHandler::OnConnectionLost()
{
    const std::lock_guard<std::mutex> lock(mutex_);
    connected_ = false;
    _clear_queue();
    /* A pending user stop applies to every motion and must not be narrowed down to remote ones. */
    if (!stop_pending_) {
        stop_pending_ = true;
        stop_reason_ = StopReason::kNetworkLost;
    }
}

void MqttCommandHandler::SetLinkUp(bool up)
{
    const std::lock_guard<std::mutex> lock(mutex_);
    link_up_ = up;
    if (!up) {
        _clear_queue();
    }
}

void MqttCommandHandler::_clear_queue()
{
    head_ = 0;
    count_ = 0;
    /* "up, stop, up" within the window is a new request, not a repetition. */
    has_last_ = false;
}

}  // namespace mqtt
