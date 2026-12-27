#pragma once
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
#include "storage/Storage.h"
using namespace std;

struct TopicScore {
    string topic;
    uint32_t attempts = 0, correct = 0;
    float mastery = 0.5f;  // 0 = weak, 1 = strong; recent answers count more
    int64_t lastSeen = 0;

    bool isWeak() const { return mastery < 0.6f; }
};

class Performance {
    unordered_map<string, TopicScore> scores;  // topic -> score
    string path;

public:
    explicit Performance(const string& filePath) : path(filePath) { load(); }

    void record(const string& topic, bool isCorrect) {
        TopicScore& s = scores[topic];
        s.topic = topic;
        s.attempts++;
        if (isCorrect) s.correct++;
        s.mastery = 0.7f * s.mastery + 0.3f * (isCorrect ? 1.0f : 0.0f);
        s.lastSeen = (int64_t)time(nullptr);
    }

    // All practised topics, weakest first.
    vector<TopicScore> ranking() const {
        vector<TopicScore> list;
        for (auto& entry : scores) list.push_back(entry.second);
        sort(list.begin(), list.end(), [](const TopicScore& a, const TopicScore& b) {
            if (a.mastery != b.mastery) return a.mastery < b.mastery;
            return a.topic < b.topic;
        });
        return list;
    }

    vector<string> weakTopics() const {
        vector<string> weak;
        for (const TopicScore& s : ranking())
            if (s.isWeak()) weak.push_back(s.topic);
        return weak;
    }

    void print() const {
        if (scores.empty()) {
            cout << "No results yet. Take a quiz first.\n";
            return;
        }
        cout << "Your topics, weakest first:\n";
        for (const TopicScore& s : ranking())
            cout << "  " << s.topic << ": " << s.correct << "/" << s.attempts << " correct"
                 << (s.isWeak() ? "  <- weak" : "") << "\n";
    }

    // performance.bin = number of topics, then each topic's score
    bool save() const {
        ofstream out(path, ios::binary);
        if (!out) return false;
        uint32_t count = (uint32_t)scores.size();
        out.write((const char*)&count, sizeof(count));
        for (auto& entry : scores) {
            const TopicScore& s = entry.second;
            writeString(out, s.topic);
            out.write((const char*)&s.attempts, sizeof(s.attempts));
            out.write((const char*)&s.correct, sizeof(s.correct));
            out.write((const char*)&s.mastery, sizeof(s.mastery));
            out.write((const char*)&s.lastSeen, sizeof(s.lastSeen));
        }
        out.close();
        return !out.fail();
    }

    bool load() {
        scores.clear();
        ifstream in(path, ios::binary);
        uint32_t count = 0;
        if (!in.read((char*)&count, sizeof(count))) return false;  // no results saved yet
        for (uint32_t i = 0; i < count; i++) {
            TopicScore s;
            if (!readString(in, s.topic)) return false;
            in.read((char*)&s.attempts, sizeof(s.attempts));
            in.read((char*)&s.correct, sizeof(s.correct));
            in.read((char*)&s.mastery, sizeof(s.mastery));
            if (!in.read((char*)&s.lastSeen, sizeof(s.lastSeen))) return false;
            scores[s.topic] = s;
        }
        return true;
    }
};