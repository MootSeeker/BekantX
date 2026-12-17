#include <doctest/doctest.h>

#include <utility>
#include <vector>

#include "rig.hpp"

using namespace bekantx;
using namespace bekantx::lin;
using test::Rig;

namespace {

std::vector<std::vector<uint8_t>> Requests(const Rig& rig) {
    std::vector<std::vector<uint8_t>> out;
    for (const auto& frame : rig.desk.Frames()) {
        if (frame.id == kNodeDiagRequest) {
            out.push_back(frame.data);
        }
    }
    return out;
}

std::vector<uint8_t> Request(std::vector<uint8_t> head) {
    head.resize(8, 0xFF);
    return head;
}

}  // namespace

TEST_CASE("discovery sends the documented sequence and reads the limits") {
    sim::SimConfig sc;
    sc.lower_limit = {162, 0x0203};
    sc.upper_limit = {6537, 0x1904};
    Rig rig(0, sc);
    REQUIRE(rig.RunToPhase(Phase::kRunning));

    const std::vector<std::vector<uint8_t>> expected = {
        Request({0xFF, 0x07}), Request({0xFF, 0x07}), Request({0xFF, 0x01, 0x07}), Request({0xD0, 0x02, 0x07}),
        Request({0, 0x02, 0x07, 0xFF}), Request({1, 0x02, 0x07, 0xFF}), Request({2, 0x02, 0x07, 0xFF}),
        Request({2, 0x06, 0x09, 0}), Request({2, 0x06, 0x0A, 0}), Request({2, 0x06, 0x0B, 0}),
        Request({2, 0x06, 0x0C, 0}), Request({2, 0x06, 0x0D, 0}), Request({2, 0x04, 0x00, 0}),
        Request({3, 0x02, 0x00, 0x00}), Request({4, 0x02, 0x00, 0x00}), Request({5, 0x02, 0x00, 0x00}),
        Request({5, 0x06, 0x09, 0}), Request({5, 0x06, 0x0A, 0}), Request({5, 0x06, 0x0B, 0}),
        Request({5, 0x06, 0x0C, 0}), Request({5, 0x06, 0x0D, 0}), Request({5, 0x04, 0x01, 0}),
        Request({6, 0x02, 0x01, 0x00}), Request({7, 0x02, 0x01, 0x00}),
        Request({0xD0, 0x01, 0x07, 0x00}), Request({0xD0, 0x02, 0x07, 0x00}),
    };
    CHECK(Requests(rig) == expected);
    CHECK(rig.master.Limits(Side::kLeft).valid);
    CHECK(rig.master.Limits(Side::kLeft).lower == 162);
    CHECK(rig.master.Limits(Side::kLeft).upper == 6537);
    CHECK(rig.master.Limits(Side::kLeft).property == 0x11);
    CHECK(rig.master.Limits(Side::kRight).valid);
    CHECK(rig.master.Limits(Side::kRight).lower == 0x0203);
    CHECK(rig.master.Limits(Side::kRight).upper == 0x1904);
    CHECK(rig.master.StartupFailures() == 0);
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("startup keeps the pauses between request, read and next request") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kReleasing));
    const auto& frames = rig.desk.Frames();
    REQUIRE(frames.size() == 52);  // 26 exchanges
    for (size_t i = 0; i < frames.size(); i += 2) {
        CAPTURE(i);
        CHECK(frames[i].id == kNodeDiagRequest);
        CHECK(frames[i + 1].id == kNodeDiagAnswer);
        CHECK(frames[i + 1].time_ms - frames[i].time_ms == 10);
        if (i + 2 < frames.size()) {
            CHECK(frames[i + 2].time_ms - frames[i + 1].time_ms == 25);
        }
    }
}

TEST_CASE("no motor found: retry after the configured time, later success") {
    Rig rig;
    rig.desk.Faults(Side::kLeft).absent = true;
    rig.desk.Faults(Side::kRight).absent = true;
    REQUIRE(rig.RunToPhase(Phase::kRetryWait));
    CHECK(rig.master.LastStartupError() == StartupError::kNoMotor);
    CHECK(rig.master.StartupFailures() == 1);
    CHECK_FALSE(rig.master.SetCommand(MotorCommand::kUp, 0));

    rig.desk.ClearRecords();
    const uint32_t failed_at = rig.clock.NowMs();
    rig.Run(rig.config.startup_retry_ms - 1);
    CHECK(rig.desk.Frames().empty());
    REQUIRE(rig.RunToPhase(Phase::kStartup, 10));
    CHECK(rig.clock.NowMs() - failed_at >= rig.config.startup_retry_ms);

    REQUIRE(rig.RunToPhase(Phase::kRetryWait));
    CHECK(rig.master.StartupFailures() == 2);

    rig.desk.Faults(Side::kLeft).absent = false;
    rig.desk.Faults(Side::kRight).absent = false;
    REQUIRE(rig.RunToPhase(Phase::kRunning, 5000));
    CHECK(rig.master.LastStartupError() == StartupError::kNone);
    CHECK(rig.master.Limits(Side::kRight).upper == 6537);
    rig.Run(100);
    REQUIRE_FALSE(rig.desk.Commands().empty());
    CHECK(rig.desk.Commands().front().command == MotorCommand::kIdle);
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("one motor alone never reaches the runtime") {
    Rig rig;
    SUBCASE("left missing") { rig.desk.Faults(Side::kLeft).absent = true; }
    SUBCASE("right missing") { rig.desk.Faults(Side::kRight).absent = true; }
    REQUIRE(rig.RunToPhase(Phase::kRetryWait));
    CHECK(rig.master.LastStartupError() == StartupError::kOneMotor);
    rig.Run(6000);
    CHECK(rig.master.StartupFailures() >= 3);
    CHECK(rig.desk.Commands().empty());
}

TEST_CASE("a third node fails the startup instead of guessing which two are the motors") {
    sim::SimConfig sc;
    sc.extra_node = uint8_t{6};
    Rig rig(0, sc);
    REQUIRE(rig.RunToPhase(Phase::kRetryWait));
    CHECK(rig.master.LastStartupError() == StartupError::kExtraNode);
    CHECK(rig.desk.Commands().empty());
}

TEST_CASE("a damaged or missing answer is repeated a bounded number of times") {
    Rig rig;
    const auto reading_registers = [&] {
        const auto r = Requests(rig);
        return !r.empty() && r.back()[1] == kOpReadRegister;
    };
    REQUIRE(sim::RunUntil(rig.clock, 1000, [&] { rig.master.Tick(); }, reading_registers));

    SUBCASE("two wrong checksums") {
        rig.desk.Bus().corrupt_answers = 2;
        REQUIRE(rig.RunToPhase(Phase::kRunning));
        CHECK(rig.master.StartupFailures() == 0);
        CHECK(rig.master.Limits(Side::kLeft).lower == 162);
    }
    SUBCASE("two missing answers") {
        rig.desk.Bus().dropped_answers = 2;
        REQUIRE(rig.RunToPhase(Phase::kRunning));
        CHECK(rig.master.StartupFailures() == 0);
    }
    SUBCASE("bus error") {
        rig.desk.Bus().damaged_frames = 2;
        REQUIRE(rig.RunToPhase(Phase::kRunning));
        CHECK(rig.master.StartupFailures() == 0);
        CHECK(rig.master.BusErrors() == 2);
    }
    SUBCASE("three wrong checksums fail the attempt, the next one works") {
        rig.desk.Bus().corrupt_answers = 3;
        REQUIRE(rig.RunToPhase(Phase::kRetryWait));
        CHECK(rig.master.LastStartupError() == StartupError::kBadAnswer);
        CHECK_FALSE(rig.master.Limits(Side::kLeft).valid);
        REQUIRE(rig.RunToPhase(Phase::kRunning));
    }
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("a correct frame that answers something else is not used") {
    Rig rig;
    const auto last_request = [&](std::vector<uint8_t> wanted) {
        return sim::RunUntil(rig.clock, 1000, [&] { rig.master.Tick(); }, [&] {
            const auto r = Requests(rig);
            return !r.empty() && r.back() == wanted;
        });
    };
    SUBCASE("register") { REQUIRE(last_request(Request({2, 0x02, 0x07, 0xFF}))); }
    SUBCASE("identifier") { REQUIRE(last_request(Request({2, 0x06, 0x0D, 0}))); }
    rig.desk.Bus().wrong_echoes = 3;
    REQUIRE(rig.RunToPhase(Phase::kRetryWait));
    CHECK(rig.master.LastStartupError() == StartupError::kBadAnswer);
    CHECK(rig.desk.Bus().wrong_echoes == 0);
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("a damaged scan answer is not taken for a missing motor") {
    Rig rig;
    const auto scanning_first_motor = [&] {
        const auto r = Requests(rig);
        return !r.empty() && r.back() == Request({2, 0x02, 0x07, 0xFF});
    };
    REQUIRE(sim::RunUntil(rig.clock, 1000, [&] { rig.master.Tick(); }, scanning_first_motor));
    rig.desk.Bus().corrupt_answers = 1;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(rig.master.StartupFailures() == 0);
}

TEST_CASE("implausible limits are reported as invalid") {
    sim::SimConfig sc;
    sc.lower_limit[1] = 3000;
    SUBCASE("upper below lower") { sc.upper_limit[1] = 2000; }
    SUBCASE("upper equals lower") { sc.upper_limit[1] = 3000; }
    Rig rig(0, sc);
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    CHECK(rig.master.Limits(Side::kLeft).valid);
    CHECK_FALSE(rig.master.Limits(Side::kRight).valid);
}

TEST_CASE("a motor in a limit state gets the matching release command until the state changes") {
    const std::vector<std::pair<uint8_t, MotorCommand>> cases = {
        {kRawStateLimitA, MotorCommand::kReleaseLimitA}, {kRawStateLimitB, MotorCommand::kReleaseLimitB}};
    for (const auto& c : cases) {
        const uint8_t state = c.first;
        CAPTURE(static_cast<int>(state));
        Rig rig;
        rig.desk.SetLimitState(Side::kRight, state);
        REQUIRE(rig.RunToPhase(Phase::kReleasing));
        rig.Run(250);
        CHECK(rig.master.CurrentPhase() == Phase::kReleasing);
        REQUIRE(rig.RunToPhase(Phase::kRunning));
        rig.Run(200);
        const auto& commands = rig.desk.Commands();
        REQUIRE(commands.size() >= 4);
        for (size_t i = 0; i < 3; ++i) {
            CHECK(commands[i].command == c.second);
            CHECK(commands[i].position == 0xFFF6);
        }
        CHECK(commands[3].command == MotorCommand::kIdle);
        // Later the same state belongs to the controller, not to the startup.
        rig.desk.SetLimitState(Side::kRight, state);
        rig.Run(500);
        CHECK(rig.desk.Commands().back().command == MotorCommand::kIdle);
    }
}

TEST_CASE("a command of the user replaces the release command") {
    Rig rig;
    rig.desk.SetLimitState(Side::kLeft, kRawStateLimitA);
    REQUIRE(rig.RunToPhase(Phase::kReleasing));
    REQUIRE(rig.master.SetCommand(MotorCommand::kStop, 1234));
    rig.Run(100);
    REQUIRE_FALSE(rig.desk.Commands().empty());
    CHECK(rig.desk.Commands().front().command == MotorCommand::kStop);
    CHECK(rig.desk.Commands().front().position == 1234);
    rig.master.SetIdle();
    rig.Run(100);
    CHECK(rig.desk.Commands().back().command == MotorCommand::kReleaseLimitA);
}

TEST_CASE("a restart drops command, motor data and limits") {
    Rig rig;
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    REQUIRE(rig.master.SetCommand(MotorCommand::kAnnounce, 2000));
    rig.Run(100);
    REQUIRE(rig.master.SetCommand(MotorCommand::kUp, 2000));
    rig.Run(300);
    rig.master.Restart();
    CHECK(rig.master.CurrentPhase() == Phase::kStartup);
    CHECK_FALSE(rig.master.Motor(Side::kLeft).has_data);
    CHECK_FALSE(rig.master.Motor(Side::kLeft).valid);
    CHECK_FALSE(rig.master.Limits(Side::kLeft).valid);
    CHECK_FALSE(rig.master.SetCommand(MotorCommand::kUp, 2000));
    rig.desk.ClearRecords();
    REQUIRE(rig.RunToPhase(Phase::kRunning));
    rig.Run(500);
    CHECK(rig.desk.Commands().size() >= 5);
    for (const auto& c : rig.desk.Commands()) {
        CHECK(c.command == MotorCommand::kIdle);
    }
    CHECK(rig.desk.Violations() == 0);
}

TEST_CASE("the schedule counter runs during startup and while waiting") {
    Rig rig;
    rig.desk.Faults(Side::kLeft).absent = true;
    for (int i = 0; i < 40; ++i) {
        const uint32_t before = rig.master.CompletedCycles();
        rig.Run(105);
        CHECK(rig.master.CompletedCycles() > before);
    }
    CHECK(rig.master.StartupFailures() >= 2);
}
