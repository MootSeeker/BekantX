// Random transactions against an independent model of the lease and duplicate rules: the desk may only
// receive a motion command that came in a valid frame with a valid lease.
#include "link_fixture.hpp"

#include <random>

using namespace link_test;
using Kind = FakeDesk::Kind;

namespace {

// Lease and last request as the document describes them, updated from undamaged frames and answers only.
struct Model {
    uint16_t id = 0;
    uint32_t refreshed = 0;
    uint32_t timeout = 0;
    bool active = false;
    std::optional<Frame> last;

    bool Valid(uint32_t now) const { return active && now - refreshed < timeout; }
    bool Repeated(const Frame& f) const {
        return last && last->seq == f.seq && last->code == f.code && last->len == f.len &&
               std::equal(f.payload, f.payload + f.len, last->payload);
    }
};

struct Command {
    uint8_t opcode, len;
};
// Frequent ones are listed twice; 0x35 does not exist.
constexpr Command kCommands[] = {{0x01, 4}, {0x02, 0}, {0x03, 0}, {0x04, 0}, {0x05, 0}, {0x06, 2}, {0x10, 6}, {0x10, 6},
                                 {0x11, 2}, {0x11, 2}, {0x11, 2}, {0x12, 2}, {0x20, 2}, {0x20, 2}, {0x21, 2},
                                 {0x22, 3}, {0x23, 6}, {0x23, 6}, {0x24, 0}, {0x25, 3}, {0x30, 0}, {0x31, 1},
                                 {0x32, 8}, {0x33, 1}, {0x34, 3}, {0x34, 3}, {0x35, 2}};

uint16_t LeaseField(const Frame& f) { return static_cast<uint16_t>(f.payload[0] | (f.payload[1] << 8)); }

// Payload length of the motion commands, 0 for everything else.
int MotionLength(uint8_t opcode) {
    switch (opcode) {
        case 0x20:
        case 0x21: return 2;
        case 0x23: return 6;
        case 0x25:
        case 0x34: return 3;
        default: return 0;
    }
}

}  // namespace

TEST_CASE("300000 random transactions: no motion without a valid frame and a valid lease") {
    std::mt19937 rng(4242);
    const auto below = [&rng](unsigned n) { return static_cast<unsigned>(rng() % n); };
    const auto byte = [&rng] { return static_cast<uint8_t>(rng()); };

    Link link;
    link.clock.now = UINT32_MAX - 100000;  // the clock wraps during the run
    for (size_t i = 0; i < 4; ++i) link.memory.slots[i] = 1000;
    Model model;
    std::deque<Frame> sent;
    int executed = 0, refused = 0, repeated = 0, damaged = 0, expired = 0, stops = 0;
    int forbidden = 0, missing = 0, wrong_stop = 0, missed_stop = 0, outlived = 0, unanswered = 0;

    for (int i = 0; i < 300000; ++i) {
        // Time, and sometimes a user at the desk.
        link.clock.now += below(20) == 0 ? below(700) : below(40);
        const uint32_t now = link.clock.now;
        desk::Snapshot& desk = link.desk.snapshot;
        if (below(50) == 0) link.desk.StartLocalMotion();
        if (below(50) == 0 && desk.motion_source == desk::Source::kLocal) {
            desk.motion = desk::MotionState::kIdle;
            desk.motion_source = desk::Source::kNone;
        }
        const bool local_motion = desk.motion_source == desk::Source::kLocal;

        link.desk.calls.clear();
        if (below(3) != 0) {
            link.server.Tick();
            if (model.active && !model.Valid(now)) ++expired;
            if (!model.Valid(now) && link.desk.Moving() && desk.motion_source == desk::Source::kRemote) ++outlived;
            if (local_motion && !link.desk.Moving()) ++wrong_stop;
            if (link.desk.Motions() > 0) ++forbidden;
        }
        link.desk.calls.clear();
        if (!model.Valid(now)) model.active = false;

        // A request: a new one, or one of the last few again.
        Frame f;
        if (!sent.empty() && below(5) == 0) {
            f = sent[below(static_cast<unsigned>(sent.size()))];
        } else {
            const Command& command = kCommands[below(std::size(kCommands))];
            f.type = FrameType::kRequest;
            f.code = command.opcode;
            f.len = command.len;
            f.seq = static_cast<uint8_t>(below(8));  // few numbers: 0 and repetitions are common
            for (uint8_t& b : f.payload) b = below(4) == 0 ? byte() : uint8_t{0};
            if (MotionLength(f.code) > 0 || f.code == 0x11 || f.code == 0x12) {
                const uint16_t ids[] = {model.id, model.id, model.id, model.id, static_cast<uint16_t>(model.id - 1),
                                        0,        static_cast<uint16_t>(rng())};
                const uint16_t id = ids[below(std::size(ids))];
                f.payload[0] = static_cast<uint8_t>(id & 0xFF);
                f.payload[1] = static_cast<uint8_t>(id >> 8);
            }
            if (f.code == 0x10) f.payload[1] = static_cast<uint8_t>(below(5));  // up to 1.3 s
            if (below(20) == 0) f.len = static_cast<uint8_t>(below(55));
            if (below(30) == 0) f.type = below(2) == 0 ? FrameType::kResponse : FrameType::kPoll;
            sent.push_back(f);
            if (sent.size() > 3) sent.pop_front();
        }
        const Bytes good = Encode(f);
        Bytes wire = good;
        const unsigned fault = below(12);
        if (fault == 0) {
            for (unsigned n = 1 + below(4); n > 0; --n) wire[below(kTransactionSize)] ^= byte();
        } else if (fault == 1) {
            for (uint8_t& b : wire) b = byte();
        } else if (fault == 2) {
            std::rotate(wire.begin(), wire.begin() + 1, wire.end());
        }
        const bool intact = wire == good && below(15) != 0;

        uint8_t miso[kTransactionSize];
        link.server.PrepareTx(miso);
        link.server.OnTransaction(wire.data(), intact || wire != good);

        // What should have happened.
        const bool request = intact && f.type == FrameType::kRequest && f.seq != 0;
        const bool repeat = request && model.Repeated(f);
        const bool is_new = request && !repeat;
        if (!intact) ++damaged;
        if (repeat) ++repeated;

        const bool motion = is_new && MotionLength(f.code) > 0 && f.len == MotionLength(f.code);
        const bool my_lease = model.Valid(now) && LeaseField(f) == model.id;
        bool expect = motion && my_lease;
        if (f.code == 0x25 && f.payload[2] != 0) expect = false;                                        // mode
        if (f.code == 0x34 && (f.payload[2] >= 4 || !link.memory.slots[f.payload[2]])) expect = false;  // slot
        const size_t motions = link.desk.Motions();
        if (motions > (expect ? 1u : 0u)) ++forbidden;
        if (motions < (expect ? 1u : 0u)) ++missing;
        if (motions > 0) {
            ++executed;
            const FakeDesk::Call& call = link.desk.calls.back();
            const uint32_t rest = model.timeout - (now - model.refreshed);
            if (call.source != desk::Source::kRemote || call.hold_ms != rest) ++forbidden;
        } else if (motion) {
            ++refused;
        }

        if (request && f.code == 0x22 && f.len == 3) {  // repeated or not
            ++stops;
            if (link.desk.Moving()) ++missed_stop;
        } else if (local_motion && !link.desk.Moving()) {
            ++wrong_stop;  // nothing but a stop command ends a local motion
        }

        if (request) {
            link.server.PrepareTx(miso);
            Frame answer;
            if (DecodeFrame(miso, sizeof miso, answer) != DecodeResult::kOk || answer.type != FrameType::kResponse ||
                answer.seq != f.seq || answer.arg != f.code) {
                ++unanswered;
            }
            AcquireLeaseResponse granted{};
            if (is_new && f.code == 0x10 && Get(answer, granted)) {
                model.active = true;
                model.id = granted.lease_id;
                model.timeout = granted.granted_timeout_ms;
                model.refreshed = now;
            }
        }
        if (is_new) {
            model.last = f;
            if (f.code == 0x11 && f.len == 2 && my_lease) model.refreshed = now;
            if (f.code == 0x12 && f.len == 2 && my_lease) model.active = false;
        }
    }

    CHECK(forbidden == 0);
    CHECK(missing == 0);
    CHECK(wrong_stop == 0);
    CHECK(missed_stop == 0);
    CHECK(outlived == 0);
    CHECK(unanswered == 0);
    // The run must have visited the interesting cases.
    MESSAGE("executed " << executed << ", refused " << refused << ", repeated " << repeated << ", damaged " << damaged
                        << ", expired " << expired << ", stops " << stops);
    CHECK(executed > 5000);
    CHECK(refused > 5000);
    CHECK(repeated > 1000);
    CHECK(damaged > 30000);
    CHECK(expired > 1000);
    CHECK(stops > 2000);
}
