#include <atomic>
#include <thread>
#include <vector>
#include "check.h"
#include "core/RateLimiter.h"

void test_ratelimiter() {
    const int limit = 20;
    const int64_t window = 3600;
    {
        RateLimiter r;
        int64_t t = 1000;
        CHECK(r.remaining(1, t, limit, window) == 20);
        for (int i = 0; i < 20; ++i) CHECK(r.tryConsume(1, t + i, limit, window));
        CHECK(!r.tryConsume(1, t + 30, limit, window));
        CHECK(!r.tryConsume(1, t + 3599, limit, window));
        CHECK(r.remaining(1, t + 30, limit, window) == 0);
        CHECK(r.retryAfter(1, t + 600, window) == 3600 - 600);

        CHECK(r.tryConsume(2, t + 30, limit, window));
        CHECK(r.remaining(2, t + 30, limit, window) == 19);

        CHECK(r.tryConsume(1, t + 3600, limit, window));
        CHECK(r.remaining(1, t + 3600, limit, window) == 19);
        CHECK(r.retryAfter(1, t + 7200, window) == 0);
    }
    {
        RateLimiter r;
        CHECK(r.tryConsume(5, 0, 2, 60));
        CHECK(r.tryConsume(5, 1, 2, 60));
        CHECK(!r.tryConsume(5, 2, 2, 60));
        r.refund(5);
        CHECK(r.remaining(5, 3, 2, 60) == 1);
        CHECK(r.tryConsume(5, 3, 2, 60));
        r.refund(5); r.refund(5); r.refund(5);
        CHECK(r.remaining(5, 4, 2, 60) == 2);
        r.refund(77);
        CHECK(!r.tryConsume(6, 0, 0, 60));
        CHECK(r.remaining(6, 0, 0, 60) == 0);
    }
    {
        RateLimiter r;
        std::atomic<int> ok{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < 8; ++t)
            ts.emplace_back([&] {
                for (int i = 0; i < 100; ++i)
                    if (r.tryConsume(9, 500, 300, 3600)) ++ok;
            });
        for (auto& th : ts) th.join();
        CHECK(ok == 300);
    }
}
