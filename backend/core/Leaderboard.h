#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <set>

#include "ds/Vec.h"

struct LeaderboardEntry {
    uint32_t userId = 0;
    int32_t points = 0;
};

class Leaderboard {
    struct Compare {
        bool operator()(const LeaderboardEntry& a,
                        const LeaderboardEntry& b) const {
            if (a.points != b.points) return a.points > b.points;
            return a.userId < b.userId;
        }
    };

    using Board = std::set<LeaderboardEntry, Compare>;

public:
    void add(uint32_t roomId, uint32_t userId, int32_t points) {
        std::lock_guard<std::mutex> lock(mutex_);

        Board& board = boards_[roomId];
        auto& scores = scores_[roomId];

        auto old = scores.find(userId);
        if (old != scores.end())
            board.erase({userId, old->second});

        scores[userId] = old == scores.end()
            ? points : old->second + points;

        board.insert({userId, scores[userId]});
    }

    Vec<LeaderboardEntry> top(uint32_t roomId, size_t limit) const {
        std::lock_guard<std::mutex> lock(mutex_);

        Vec<LeaderboardEntry> result;
        auto it = boards_.find(roomId);
        if (it == boards_.end()) return result;

        for (const auto& entry : it->second) {
            if (result.size() >= limit) break;
            result.push_back(entry);
        }
        return result;
    }

    uint32_t rankOf(uint32_t roomId, uint32_t userId) const {
        std::lock_guard<std::mutex> lock(mutex_);

        auto it = boards_.find(roomId);
        if (it == boards_.end()) return 0;

        uint32_t rank = 1;
        for (const auto& entry : it->second) {
            if (entry.userId == userId) return rank;
            ++rank;
        }
        return 0;
    }

    int32_t scoreOf(uint32_t roomId, uint32_t userId) const {
        std::lock_guard<std::mutex> lock(mutex_);

        auto room = scores_.find(roomId);
        if (room == scores_.end()) return 0;

        auto user = room->second.find(userId);
        return user == room->second.end() ? 0 : user->second;
    }

    size_t size(uint32_t roomId) const {
        std::lock_guard<std::mutex> lock(mutex_);

        auto room = scores_.find(roomId);
        return room == scores_.end() ? 0 : room->second.size();
    }

private:
    mutable std::mutex mutex_;
    std::map<uint32_t, Board> boards_;
    std::map<uint32_t, std::map<uint32_t, int32_t>> scores_;
};