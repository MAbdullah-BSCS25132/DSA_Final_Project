// MockKnowledgeEngine (Person 2). In-memory fake of IKnowledgeEngine so the platform
// can run without the real engine. State is lost on restart (the real engine persists).
#include "KnowledgeEngine.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace {

struct MockChunk { uint32_t docId, roomId, topicId; std::string text; bool active; };
struct MockDoc   { uint32_t roomId; std::string title; uint32_t firstChunk, chunkCount; };
struct Stat      { float ema = 0.5f; uint32_t attempts = 0, correct = 0; int64_t lastSeen = 0; };

const char* kTopicNames[3] = {"Arrays", "Trees", "Graphs"};

std::string topicName(uint32_t id) {
    return (id >= 1 && id <= 3) ? kTopicNames[id - 1] : "Unknown";
}

bool isBlank(const std::string& s) {
    for (char c : s) if (!std::isspace(static_cast<unsigned char>(c))) return false;
    return true;
}

// Split on blank lines; each paragraph becomes one chunk.
std::vector<std::string> splitParagraphs(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string line, cur;
    while (std::getline(in, line)) {
        if (isBlank(line)) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else {
            if (!cur.empty()) cur += '\n';
            cur += line;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

class MockKnowledgeEngine : public IKnowledgeEngine {
public:
    bool open(const std::string&) override { return true; }

    void applyConfig(const EngineConfig& c) override {
        std::lock_guard<std::mutex> g(m_);
        cfg_ = c;
    }

    // ---------- WRITE ----------
    IngestResult ingest(uint32_t roomId, uint32_t docId,
                        const std::string& title, const std::string& text) override {
        std::lock_guard<std::mutex> g(m_);
        IngestResult r{};
        if (text.find('\0') != std::string::npos) { r.status = IngestStatus::NOT_TEXT; return r; }
        std::vector<std::string> paras = splitParagraphs(text);
        if (paras.empty()) { r.status = IngestStatus::EMPTY; return r; }
        for (const auto& kv : docs_) {
            if (kv.second.roomId == roomId && kv.second.title == title) {
                r.status = IngestStatus::DUPLICATE;
                return r;
            }
        }
        MockDoc d{roomId, title, static_cast<uint32_t>(chunks_.size()),
                  static_cast<uint32_t>(paras.size())};
        for (size_t i = 0; i < paras.size(); ++i)
            chunks_.push_back(MockChunk{docId, roomId, 1 + static_cast<uint32_t>(i % 3), paras[i], true});
        docs_[docId] = d;
        r.status = IngestStatus::OK;
        r.firstChunk = d.firstChunk;
        r.chunkCount = d.chunkCount;
        r.topicCount = std::min<uint32_t>(3, d.chunkCount);
        return r;
    }

    void setDocActive(uint32_t docId, bool active) override {
        std::lock_guard<std::mutex> g(m_);
        auto it = docs_.find(docId);
        if (it == docs_.end()) return;
        for (uint32_t i = 0; i < it->second.chunkCount; ++i)
            chunks_[it->second.firstChunk + i].active = active;
    }

    void recordResults(uint32_t userId, uint32_t roomId,
                       const Vec<AnswerResult>& r, int64_t now) override {
        std::lock_guard<std::mutex> g(m_);
        for (const AnswerResult& ar : r) {
            Stat& s = stats_[key(userId, roomId)][ar.topicId];
            s.ema = (1.0f - cfg_.beta) * s.ema + cfg_.beta * (ar.correct ? 1.0f : 0.0f);
            s.attempts++;
            if (ar.correct) s.correct++;
            s.lastSeen = now;
        }
    }

    void reembedAll() override {}

    // ---------- READ ----------
    std::string chunkText(uint32_t chunkId) override {
        std::lock_guard<std::mutex> g(m_);
        return chunkId < chunks_.size() ? chunks_[chunkId].text : std::string();
    }

    Vec<Source> related(uint32_t chunkId, int maxN) override {
        std::lock_guard<std::mutex> g(m_);
        Vec<Source> out;
        if (chunkId >= chunks_.size()) return out;
        uint32_t room = chunks_[chunkId].roomId;
        for (size_t i = 0; i < chunks_.size() && static_cast<int>(out.size()) < maxN; ++i) {
            if (i != chunkId && chunks_[i].roomId == room && chunks_[i].active)
                out.push_back(makeSource(i, 0.5f));
        }
        return out;
    }

    Vec<TopicInfo> topics(uint32_t) override {
        Vec<TopicInfo> out;
        for (uint32_t t = 1; t <= 3; ++t) out.push_back(TopicInfo{t, 0, topicName(t)});
        return out;
    }

    Vec<TopicMastery> mastery(uint32_t userId, uint32_t roomId) override {
        std::lock_guard<std::mutex> g(m_);
        Vec<TopicMastery> out;
        for (uint32_t t = 1; t <= 3; ++t) {
            Stat s = statFor(userId, roomId, t);
            out.push_back(TopicMastery{t, topicName(t), s.ema, s.attempts, s.correct, s.lastSeen});
        }
        return out;
    }

    Vec<uint32_t> pickQuizTopics(uint32_t userId, uint32_t roomId, int n) override {
        std::lock_guard<std::mutex> g(m_);
        std::vector<std::pair<float, uint32_t>> w;   // (weakness, topicId)
        for (uint32_t t = 1; t <= 3; ++t) w.push_back({1.0f - statFor(userId, roomId, t).ema, t});
        std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first > b.first;   // weakest first
            return a.second < b.second;
        });
        Vec<uint32_t> out;
        for (size_t i = 0; i < w.size() && static_cast<int>(i) < n; ++i) out.push_back(w[i].second);
        return out;
    }

    // ---------- MODEL ----------
    Answer ask(uint32_t roomId, const std::string& question) override {
        Answer a;
        a.text = "Mock answer: " + question;
        a.usedModel = true;
        {
            std::lock_guard<std::mutex> g(m_);
            for (size_t i = 0; i < chunks_.size(); ++i) {
                if (chunks_[i].roomId == roomId && chunks_[i].active) {
                    a.sources.push_back(makeSource(i, 1.0f));
                    break;
                }
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));   // pretend the model is slow
        return a;
    }

    Vec<Question> buildQuiz(uint32_t roomId, const Vec<uint32_t>& topicIds, int count) override {
        std::lock_guard<std::mutex> g(m_);
        std::vector<uint32_t> ts;
        for (uint32_t t : topicIds) ts.push_back(t);
        if (ts.empty()) ts = {1, 2, 3};
        Vec<Question> out;
        for (int i = 0; i < count; ++i) {
            uint32_t t = ts[static_cast<size_t>(i) % ts.size()];
            Question q{};
            q.topicId = t;
            for (size_t c = 0; c < chunks_.size(); ++c) {
                if (chunks_[c].roomId == roomId && chunks_[c].topicId == t && chunks_[c].active) {
                    q.chunkId = static_cast<uint32_t>(c);
                    break;
                }
            }
            std::snprintf(q.stem, sizeof q.stem, "Mock question %d about %s: which option is correct?",
                          i + 1, topicName(t).c_str());
            std::snprintf(q.options[0], sizeof q.options[0], "Option A (always correct)");
            std::snprintf(q.options[1], sizeof q.options[1], "Option B");
            std::snprintf(q.options[2], sizeof q.options[2], "Option C");
            std::snprintf(q.options[3], sizeof q.options[3], "Option D");
            q.correct = 0;   // always A
            q.origin = 0;    // "model"
            out.push_back(q);
        }
        return out;
    }

private:
    Source makeSource(size_t i, float score) const {
        const MockChunk& c = chunks_[i];
        Source s{};
        s.docId = c.docId;
        s.chunkId = static_cast<uint32_t>(i);
        s.topicId = c.topicId;
        s.topicPath = topicName(c.topicId);
        s.snippet = c.text.substr(0, 160);
        s.score = score;
        return s;
    }

    static uint64_t key(uint32_t user, uint32_t room) {
        return (static_cast<uint64_t>(user) << 32) | room;
    }

    Stat statFor(uint32_t user, uint32_t room, uint32_t topic) const {
        auto it = stats_.find(key(user, room));
        if (it == stats_.end()) return Stat();
        auto jt = it->second.find(topic);
        return jt == it->second.end() ? Stat() : jt->second;
    }

    std::mutex m_;
    EngineConfig cfg_;
    std::vector<MockChunk> chunks_;                 // chunkId = index
    std::map<uint32_t, MockDoc> docs_;              // docId -> doc
    std::map<uint64_t, std::map<uint32_t, Stat>> stats_;   // (user, room) -> topic -> stats
};

}  // namespace

IKnowledgeEngine* makeMockEngine() { return new MockKnowledgeEngine(); }