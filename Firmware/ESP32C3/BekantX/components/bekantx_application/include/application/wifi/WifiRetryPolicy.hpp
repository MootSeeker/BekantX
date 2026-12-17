#pragma once

#include <cstdint>

namespace application {

/**
 * @class WifiRetryPolicy
 * @brief Decides what follows a failed connection attempt.
 *
 * Proven credentials have worked before. If they fail, the router is away, so the device keeps trying
 * without limit. New credentials may contain a typo, so after a few attempts the portal opens again.
 *
 * No ESP-IDF or FreeRTOS dependency.
 */
class WifiRetryPolicy {
public:
    static constexpr uint32_t kFirstDelayMs = 1000;
    static constexpr uint32_t kMaxDelayMs   = 60000;

    struct Decision {
        bool     open_portal;
        uint32_t delay_ms;  /**< wait before the next attempt, 0 if the portal opens */
    };

    explicit WifiRetryPolicy(uint32_t max_unproven_attempts) : max_unproven_attempts_(max_unproven_attempts) {}

    /** Start of a new series of attempts. */
    void Reset(bool proven)
    {
        proven_        = proven;
        failures_      = 0;
        next_delay_ms_ = kFirstDelayMs;
    }

    Decision OnFailure()
    {
        if (!proven_ && ++failures_ >= max_unproven_attempts_) {
            return {true, 0};
        }
        const uint32_t delay_ms = next_delay_ms_;
        next_delay_ms_ = delay_ms < kMaxDelayMs / 2 ? delay_ms * 2 : kMaxDelayMs;
        return {false, delay_ms};
    }

private:
    const uint32_t max_unproven_attempts_;
    bool           proven_        = false;
    uint32_t       failures_      = 0;
    uint32_t       next_delay_ms_ = kFirstDelayMs;
};

}  // namespace application
