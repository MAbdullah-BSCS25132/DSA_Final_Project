#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "ds/Vec.h"
#include "storage/BinaryFile.h"

struct EventRecord {
    int64_t  ts;
    uint32_t userId, roomId;
    uint8_t  type;
    uint8_t  pad[3];
    uint32_t refId;
    int32_t  value;
    char     detail[36];
};
static_assert(sizeof(EventRecord) == 64, "events.log record must be 64 bytes");

enum EventType : uint8_t {
    EV_UPLOAD = 1,
    EV_QUESTION = 2,
    EV_QUIZ = 3,
    EV_DELETE = 4,
    EV_RESTORE = 5
};

constexpr uint32_t eventBit(uint8_t type) {
    return 1u << type;
}

struct EventInfo {
    uint64_t seq = 0;
    int64_t ts = 0;
    uint32_t userId = 0, roomId = 0;
    uint8_t type = 0;
    uint32_t refId = 0;
    int32_t value = 0;
    std::string detail;
};

class EventLog {
public:
    bool open(const std::string& path) {
        std::lock_guard<std::mutex> g(m_);
        events_.clear();
        byUser_.clear();
        if (!file_.open(path, FileType::Events)) return false;

        for (uint32_t i = 0; i < file_.count(); ++i) {
            EventRecord r{};
            if (!file_.read(i, r)) return false;
            events_.push_back(r);
            byUser_[r.userId].insert({r.ts, i});
        }
        return true;
    }

    bool append(int64_t ts, uint32_t userId, uint32_t roomId, uint8_t type,
                uint32_t refId, int32_t value, const std::string& detail) {
        EventRecord r{};
        r.ts = ts;
        r.userId = userId;
        r.roomId = roomId;
        r.type = type;
        r.refId = refId;
        r.value = value;
        copyDetail(r.detail, sizeof r.detail, detail);

        std::lock_guard<std::mutex> g(m_);
        if (!file_.isOpen()) return false;

        uint32_t idx = file_.append(r);
        if (idx == 0xFFFFFFFFu) return false;

        file_.flush();
        events_.push_back(r);
        byUser_[userId].insert({ts, idx});
        return true;
    }

    Vec<EventInfo> forUser(uint32_t userId, uint32_t roomId,
                           int64_t from, int64_t to) {
        std::lock_guard<std::mutex> g(m_);
        Vec<EventInfo> out;

        auto it = byUser_.find(userId);
        if (it == byUser_.end()) return out;

        for (auto e = it->second.lower_bound(from);
             e != it->second.end() && e->first <= to; ++e) {
            const EventRecord& r = events_[e->second];
            if (roomId == 0 || r.roomId == roomId)
                out.push_back(toInfo(r, e->second + 1));
        }
        return out;
    }

    Vec<EventInfo> roomSince(uint32_t roomId, uint64_t sinceSeq,
                             uint32_t typeMask, size_t limit,
                             uint64_t& lastSeq) {
        std::lock_guard<std::mutex> g(m_);
        lastSeq = events_.size();

        Vec<EventInfo> newestFirst;
        for (size_t i = events_.size();
             i > sinceSeq && newestFirst.size() < limit; --i) {
            const EventRecord& r = events_[i - 1];
            if (r.roomId == roomId && (typeMask & eventBit(r.type)))
                newestFirst.push_back(toInfo(r, i));
        }

        Vec<EventInfo> out;
        for (size_t k = newestFirst.size(); k-- > 0;)
            out.push_back(newestFirst[k]);

        return out;
    }

    template <class F>
    void forEach(F f) {
        std::lock_guard<std::mutex> g(m_);
        for (size_t i = 0; i < events_.size(); ++i)
            f(toInfo(events_[i], i + 1));
    }

    size_t size() {
        std::lock_guard<std::mutex> g(m_);
        return events_.size();
    }

private:
    static void copyDetail(char* dst, size_t cap, const std::string& s) {
        size_t n = s.size() < cap - 1 ? s.size() : cap - 1;
        while (n > 0 && n < s.size() &&
               (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
            --n;
        std::memcpy(dst, s.data(), n);
    }

    static EventInfo toInfo(const EventRecord& r, uint64_t seq) {
        EventInfo e;
        e.seq = seq;
        e.ts = r.ts;
        e.userId = r.userId;
        e.roomId = r.roomId;
        e.type = r.type;
        e.refId = r.refId;
        e.value = r.value;
        e.detail.assign(r.detail, strnlen(r.detail, sizeof r.detail));
        return e;
    }

    std::mutex m_;
    BinaryFile<EventRecord> file_;
    Vec<EventRecord> events_;
    std::map<uint32_t, std::multimap<int64_t, uint32_t>> byUser_;
};
