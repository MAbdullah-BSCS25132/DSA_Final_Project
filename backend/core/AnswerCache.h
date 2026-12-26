#pragma once
#include <cctype>
#include <cstddef>
#include <list>
#include <mutex>
#include <string>

#include "KnowledgeEngine.h"
#include "ds/HashMap.h"

class AnswerCache {
public:
    explicit AnswerCache(size_t capacity) : cap_(capacity) {}

    static std::string normalize(const std::string& q) {
        std::string out;
        bool space = false;
        for (char ch : q) {
            unsigned char c = static_cast<unsigned char>(ch);
            if (std::isspace(c)) { space = !out.empty(); continue; }
            if (space) { out += ' '; space = false; }
            out += static_cast<char>(std::tolower(c));
        }
        while (!out.empty() && (out.back() == '?' || out.back() == '!' || out.back() == '.' || out.back() == ' '))
            out.pop_back();
        return out;
    }

    bool get(uint32_t roomId, const std::string& question, Answer& out) {
        std::string key = makeKey(roomId, question);
        if (key.empty()) return false;
        std::lock_guard<std::mutex> g(m_);
        auto* it = index_.find(key);
        if (!it) return false;
        items_.splice(items_.begin(), items_, *it);
        out = items_.front().answer;
        return true;
    }

    void put(uint32_t roomId, const std::string& question, const Answer& a) {
        std::string key = makeKey(roomId, question);
        if (key.empty() || cap_ == 0) return;
        std::lock_guard<std::mutex> g(m_);
        auto* it = index_.find(key);
        if (it) {
            (*it)->answer = a;
            items_.splice(items_.begin(), items_, *it);
            return;
        }
        items_.push_front(Entry{key, roomId, a});
        index_.put(key, items_.begin());
        if (items_.size() > cap_) {
            index_.erase(items_.back().key);
            items_.pop_back();
        }
    }

    void clearRoom(uint32_t roomId) {
        std::lock_guard<std::mutex> g(m_);
        for (auto it = items_.begin(); it != items_.end();) {
            if (it->roomId == roomId) {
                index_.erase(it->key);
                it = items_.erase(it);
            } else {
                ++it;
            }
        }
    }

    size_t size() {
        std::lock_guard<std::mutex> g(m_);
        return items_.size();
    }

private:
    struct Entry { std::string key; uint32_t roomId; Answer answer; };

    static std::string makeKey(uint32_t roomId, const std::string& question) {
        std::string n = normalize(question);
        if (n.empty()) return n;
        return std::to_string(roomId) + "|" + n;
    }

    std::mutex m_;
    size_t cap_;
    std::list<Entry> items_;
    HashMap<std::string, std::list<Entry>::iterator> index_;
};
