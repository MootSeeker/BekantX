#include <doctest/doctest.h>

#include "application/wifi/WifiRetryPolicy.hpp"

using application::WifiRetryPolicy;

TEST_CASE("Proven credentials are retried without limit and with a bounded backoff") {
    WifiRetryPolicy policy(5);
    policy.Reset(true);

    const uint32_t expected[] = {1000, 2000, 4000, 8000, 16000, 32000, 60000, 60000};
    for (const uint32_t delay : expected) {
        const auto next = policy.OnFailure();
        CHECK_FALSE(next.open_portal);
        CHECK(next.delay_ms == delay);
    }
    // More than two months of outage.
    for (int i = 0; i < 100000; ++i) {
        const auto next = policy.OnFailure();
        REQUIRE_FALSE(next.open_portal);
        REQUIRE(next.delay_ms == 60000);
    }

    policy.Reset(true);
    CHECK(policy.OnFailure().delay_ms == 1000);
}

TEST_CASE("New credentials that do not work lead back to the portal") {
    WifiRetryPolicy policy(3);
    policy.Reset(false);
    CHECK_FALSE(policy.OnFailure().open_portal);
    CHECK_FALSE(policy.OnFailure().open_portal);
    CHECK(policy.OnFailure().open_portal);

    policy.Reset(false);
    CHECK_FALSE(policy.OnFailure().open_portal);
}
