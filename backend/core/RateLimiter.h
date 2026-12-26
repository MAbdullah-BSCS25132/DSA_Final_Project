#pragma once
#include <algorithm>
#include <cstdint>
#include <mutex>

#include "ds/HashMap.h"

class RateLimiter {
public:
    bool tryConsume(uint32_t userId, int64_t now, int limit, int64_t windowSec) {
        if (limit <= 0) return false;
        std::lock_guard<std::mutex> g(m_);
        Slot* s = slots_.find(userId);
        if (!s || expired(*s, now, windowSec)) {
            slots_.put(userId, Slot{now, 1});
            return true;
        }
        if (s->count >= limit) return false;
        ++s->count;
        return true;
    }

    void refund(uint32_t userId) {
        std::lock_guard<std::mutex> g(m_);
        Slot* s = slots_.find(userId);
        if (s && s->count > 0) --s->count;
    }

    int remaining(uint32_t userId, int64_t now, int limit, int64_t windowSec) {
        std::lock_guard<std::mutex> g(m_);
        Slot* s = slots_.find(userId);
        if (!s || expired(*s, now, windowSec)) return std::max(limit, 0);
        return std::max(limit - s->count, 0);
    }

    int64_t retryAfter(uint32_t userId, int64_t now, int64_t windowSec) {
        std::lock_guard<std::mutex> g(m_);
        Slot* s = slots_.find(userId);
        if (!s || expired(*s, now, windowSec)) return 0;
        return s->start + windowSec - now;
    }

private:
    struct Slot { int64_t start; int count; };

    static bool expired(const Slot& s, int64_t now, int64_t windowSec) {
        return now - s.start >= windowSec;
    }

    std::mutex m_;
    HashMap<uint32_t, Slot> slots_;
};
