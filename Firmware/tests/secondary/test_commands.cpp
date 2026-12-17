// Docs/mqtt-interface.md section 2: what reaches the link to the STM32, and what must not.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "mqtt/MqttCommandHandler.hpp"

using bekantx::desk::StopReason;
using mqtt::CommandResult;
using mqtt::DeskAction;
using mqtt::DeskCommand;
using mqtt::IncomingMessage;
using mqtt::MqttCommandHandler;

namespace {

constexpr size_t kDepth = 4;
const std::string kTopic = "bekantx/desk001/command";

const char* const kUp = R"({"action":"move_up"})";
const char* const kDown = R"({"action":"move_down"})";
const char* const kStop = R"({"action":"stop"})";

IncomingMessage Message(const std::string& payload, const std::string& topic = kTopic) {
    IncomingMessage message;
    message.topic = topic.data();
    message.topic_len = topic.size();
    message.data = payload.data();
    message.data_len = payload.size();
    message.total_len = payload.size();
    return message;
}

struct Fixture {
    MqttCommandHandler handler{kTopic, kDepth};
    uint32_t now = 10000;

    Fixture() {
        handler.OnConnected();
        handler.SetLinkUp(true);
    }
    CommandResult Send(const std::string& payload) { return handler.HandleMessage(Message(payload), now); }
    std::vector<DeskCommand> PopAll() {
        std::vector<DeskCommand> commands;
        DeskCommand command;
        while (handler.Pop(command, now)) commands.push_back(command);
        return commands;
    }
    void FillQueue() {
        for (size_t i = 0; i < kDepth; ++i) REQUIRE(Send(i % 2 == 0 ? kUp : kDown) == CommandResult::kAccepted);
        REQUIRE(Send(R"({"action":"goto_preset","preset":1})") == CommandResult::kQueueFull);
    }
};

// Padded with a legal unknown field, so only the length can be the reason for a rejection.
std::string PaddedMoveUp(size_t length) {
    const std::string head = R"({"action":"move_up","pad":")";
    const std::string tail = R"("})";
    return head + std::string(length - head.size() - tail.size(), 'x') + tail;
}

}  // namespace

TEST_CASE("Every action of the contract is accepted with its field") {
    struct Case {
        const char* payload;
        DeskAction action;
        int preset;
        int position;
    };
    const Case cases[] = {
        {kUp, DeskAction::kMoveUp, 0, 0},
        {kDown, DeskAction::kMoveDown, 0, 0},
        {kStop, DeskAction::kStop, 0, 0},
        {R"({"action":"goto_position","position":0})", DeskAction::kGotoPosition, 0, 0},
        {R"({"action":"goto_position","position":37})", DeskAction::kGotoPosition, 0, 37},
        {R"({"action":"goto_position","position":100})", DeskAction::kGotoPosition, 0, 100},
        {R"({"action":"goto_preset","preset":1})", DeskAction::kGotoPreset, 1, 0},
        {R"( { "preset" : 4 , "action" : "goto_preset" } )", DeskAction::kGotoPreset, 4, 0},
        {R"({"action":"save_preset","preset":2})", DeskAction::kSavePreset, 2, 0},
        {R"({"action":"delete_preset","preset":3})", DeskAction::kDeletePreset, 3, 0},
        {R"({"action":"clear_faults"})", DeskAction::kClearFaults, 0, 0},
    };
    for (const Case& c : cases) {
        CAPTURE(c.payload);
        Fixture f;
        CHECK(f.Send(c.payload) == CommandResult::kAccepted);
        const auto commands = f.PopAll();
        REQUIRE(commands.size() == 1);
        CHECK(commands[0].action == c.action);
        CHECK(int{commands[0].preset} == c.preset);
        CHECK(int{commands[0].position_pct} == c.position);
    }
}

TEST_CASE("Invalid messages have no effect") {
    struct Case {
        std::string payload;
        CommandResult result;
    };
    const Case cases[] = {
        {"", CommandResult::kInvalidJson},
        {"OPEN", CommandResult::kInvalidJson},
        {"null", CommandResult::kInvalidJson},
        {R"("move_up")", CommandResult::kInvalidJson},
        {R"([{"action":"move_up"}])", CommandResult::kInvalidJson},
        {R"({"action":"move_up")", CommandResult::kInvalidJson},
        {R"({"action":"move_up"} x)", CommandResult::kInvalidJson},
        {R"({"action":"move_up"}{"action":"move_up"})", CommandResult::kInvalidJson},
        {std::string(R"({"action":"move_up"})") + '\0', CommandResult::kInvalidJson},
        {"{}", CommandResult::kInvalidAction},
        {R"({"Action":"move_up"})", CommandResult::kInvalidAction},
        {R"({"action":1})", CommandResult::kInvalidAction},
        {R"({"action":null})", CommandResult::kInvalidAction},
        {R"({"action":""})", CommandResult::kInvalidAction},
        {R"({"action":"MOVE_UP"})", CommandResult::kInvalidAction},
        {R"({"action":"move_up "})", CommandResult::kInvalidAction},
        {R"({"action":"calibrate"})", CommandResult::kInvalidAction},
        {R"({"action":"goto_preset"})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":0})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":5})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":-1})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":257})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":2.7})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":"2"})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":true})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","preset":null})", CommandResult::kInvalidField},
        {R"({"action":"goto_preset","position":2})", CommandResult::kInvalidField},
        {R"({"action":"save_preset"})", CommandResult::kInvalidField},
        {R"({"action":"save_preset","preset":5})", CommandResult::kInvalidField},
        {R"({"action":"delete_preset","preset":0})", CommandResult::kInvalidField},
        {R"({"action":"goto_position"})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":-1})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":-0.4})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":101})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":100.5})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":49.999})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":4294967296})", CommandResult::kInvalidField},
        {R"({"action":"goto_position","position":1e999})", CommandResult::kInvalidField},
    };
    for (const Case& c : cases) {
        CAPTURE(c.payload);
        Fixture f;
        CHECK(f.Send(c.payload) == c.result);
        CHECK(f.PopAll().empty());
    }
}

TEST_CASE("Deeply nested JSON is rejected before the recursive parser sees it") {
    Fixture f;
    CHECK(f.Send(std::string(255, '[')) == CommandResult::kInvalidJson);
    const std::string nested = R"({"action":"move_up","x":)" + std::string(20, '[') + std::string(20, ']') + "}";
    CHECK(f.Send(nested) == CommandResult::kInvalidJson);
    CHECK(f.PopAll().empty());
}

TEST_CASE("A retained message is ignored") {
    Fixture f;
    const std::string payload = kUp;
    IncomingMessage message = Message(payload);
    message.retained = true;
    CHECK(f.handler.HandleMessage(message, f.now) == CommandResult::kRetained);
    CHECK(f.PopAll().empty());
    // It must not make the live command a duplicate either.
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
}

TEST_CASE("Messages longer than 255 bytes are rejected") {
    Fixture f;
    CHECK(f.Send(PaddedMoveUp(256)) == CommandResult::kTooLong);
    CHECK(f.Send(PaddedMoveUp(5000)) == CommandResult::kTooLong);
    CHECK(f.PopAll().empty());
    CHECK(f.Send(PaddedMoveUp(255)) == CommandResult::kAccepted);

    const std::string too_long = PaddedMoveUp(256);
    DeskCommand command;
    CHECK(mqtt::ParseCommand(too_long.data(), too_long.size(), command) == CommandResult::kTooLong);
}

TEST_CASE("A fragmented message is rejected as a whole") {
    Fixture f;

    SUBCASE("the first fragment is a valid command on its own") {
        const std::string payload = std::string(kUp) + "   ";
        IncomingMessage first = Message(payload);
        first.data_len = std::string(kUp).size();
        CHECK(f.handler.HandleMessage(first, f.now) == CommandResult::kFragmented);
    }
    SUBCASE("a later fragment is a valid command on its own") {
        const std::string payload = kUp;
        IncomingMessage later = Message(payload);
        later.offset = 10;
        CHECK(f.handler.HandleMessage(later, f.now) == CommandResult::kFragmented);
        // The client library sends later fragments without a topic.
        later.topic = nullptr;
        later.topic_len = 0;
        CHECK(f.handler.HandleMessage(later, f.now) == CommandResult::kFragmented);
    }
    CHECK(f.PopAll().empty());
}

TEST_CASE("Only the exact command topic counts") {
    Fixture f;
    const std::string payload = kUp;
    const std::string topics[] = {"bekantx/desk001/state", kTopic + "/x", kTopic.substr(0, kTopic.size() - 1), "",
                                  "x" + kTopic};
    for (const std::string& topic : topics) {
        CAPTURE(topic);
        CHECK(f.handler.HandleMessage(Message(payload, topic), f.now) == CommandResult::kOtherTopic);
    }
    CHECK(f.PopAll().empty());
}

TEST_CASE("A stop gets through a full queue and nothing queued before it runs") {
    Fixture f;
    f.FillQueue();
    CHECK(f.Send(kStop) == CommandResult::kAccepted);
    const auto commands = f.PopAll();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].action == DeskAction::kStop);
    CHECK(commands[0].stop_reason == StopReason::kUser);
}

TEST_CASE("A repeated stop is never a duplicate") {
    Fixture f;
    for (int i = 0; i < 5; ++i) {
        CHECK(f.Send(kStop) == CommandResult::kAccepted);
        const auto commands = f.PopAll();
        REQUIRE(commands.size() == 1);
        CHECK(commands[0].action == DeskAction::kStop);
        f.now += 1;
    }
}

TEST_CASE("Commands after a stop run after it, also the same motion as before") {
    Fixture f;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    CHECK(f.Send(kStop) == CommandResult::kAccepted);
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    const auto commands = f.PopAll();
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].action == DeskAction::kStop);
    CHECK(commands[1].action == DeskAction::kMoveUp);
}

TEST_CASE("Identical commands within 500 ms are one command") {
    Fixture f;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    f.now += 499;
    CHECK(f.Send(kUp) == CommandResult::kDuplicate);
    f.now += 1;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    CHECK(f.Send(R"({"action":"goto_preset","preset":1})") == CommandResult::kAccepted);
    CHECK(f.Send(R"({"action":"goto_preset","preset":2})") == CommandResult::kAccepted);
    CHECK(f.Send(R"({"action":"goto_preset","preset":2})") == CommandResult::kDuplicate);
}

TEST_CASE("Deduplication works while the millisecond counter wraps") {
    Fixture f;
    f.now = 0xFFFFFF00u;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    f.now += 0x180;
    CHECK(f.Send(kUp) == CommandResult::kDuplicate);
    CHECK(f.PopAll().size() == 1);
}

TEST_CASE("A command that did not fit into the queue may be repeated") {
    Fixture f;
    f.FillQueue();
    CHECK(f.PopAll().size() == kDepth);
    CHECK(f.Send(R"({"action":"goto_preset","preset":1})") == CommandResult::kAccepted);
}

TEST_CASE("The queue keeps the order across its wrap-around") {
    Fixture f;
    for (int round = 0; round < 10; ++round) {
        CHECK(f.Send(kUp) == CommandResult::kAccepted);
        CHECK(f.Send(R"({"action":"goto_preset","preset":3})") == CommandResult::kAccepted);
        CHECK(f.Send(kDown) == CommandResult::kAccepted);
        const auto commands = f.PopAll();
        REQUIRE(commands.size() == 3);
        CHECK(commands[0].action == DeskAction::kMoveUp);
        CHECK(int{commands[1].preset} == 3);
        CHECK(commands[2].action == DeskAction::kMoveDown);
    }
}

TEST_CASE("A command that waited too long does not run, a stop does") {
    Fixture f;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    f.now += MqttCommandHandler::kMaxCommandAgeMs;
    CHECK(f.Send(kDown) == CommandResult::kAccepted);
    f.now += 1;
    const auto commands = f.PopAll();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].action == DeskAction::kMoveDown);

    CHECK(f.Send(kStop) == CommandResult::kAccepted);
    f.now += 1000000;
    CHECK(f.PopAll().size() == 1);
}

TEST_CASE("Without a link commands are discarded, not queued") {
    SUBCASE("link never came up") {
        MqttCommandHandler handler(kTopic, kDepth);
        handler.OnConnected();
        const std::string commands[] = {kUp, kDown, R"({"action":"goto_position","position":5})",
                                        R"({"action":"goto_preset","preset":1})",
                                        R"({"action":"save_preset","preset":1})"};
        for (const std::string& payload : commands) {
            CAPTURE(payload);
            CHECK(handler.HandleMessage(Message(payload), 0) == CommandResult::kLinkDown);
        }
        handler.SetLinkUp(true);
        DeskCommand command;
        CHECK_FALSE(handler.Pop(command, 0));
    }
    SUBCASE("link lost with commands in the queue") {
        Fixture f;
        CHECK(f.Send(kUp) == CommandResult::kAccepted);
        f.handler.SetLinkUp(false);
        f.handler.SetLinkUp(true);
        CHECK(f.PopAll().empty());
    }
    SUBCASE("a stop survives the link loss") {
        Fixture f;
        f.handler.SetLinkUp(false);
        CHECK(f.Send(kDown) == CommandResult::kLinkDown);
        CHECK(f.Send(kStop) == CommandResult::kAccepted);
        f.handler.SetLinkUp(true);
        const auto commands = f.PopAll();
        REQUIRE(commands.size() == 1);
        CHECK(commands[0].action == DeskAction::kStop);
    }
}

TEST_CASE("Losing the network stops a remote motion and discards the queue") {
    Fixture f;
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
    f.handler.OnConnectionLost();

    // Data that was still in a buffer when the connection broke.
    CHECK(f.Send(kDown) == CommandResult::kNotConnected);
    const auto commands = f.PopAll();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].action == DeskAction::kStop);
    CHECK(commands[0].stop_reason == StopReason::kNetworkLost);

    f.handler.OnConnected();
    CHECK(f.PopAll().empty());
    CHECK(f.Send(kUp) == CommandResult::kAccepted);
}

TEST_CASE("Losing the network does not weaken a pending user stop") {
    Fixture f;
    CHECK(f.Send(kStop) == CommandResult::kAccepted);
    f.handler.OnConnectionLost();
    const auto commands = f.PopAll();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].stop_reason == StopReason::kUser);
}
