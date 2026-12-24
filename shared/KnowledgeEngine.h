
// FROZEN. Change only if both agree, then bump KNOWLEDGE_ENGINE_VERSION.
#pragma once
#include <cstdint>
#include <string>
#include "ds/Vec.h"

#define KNOWLEDGE_ENGINE_VERSION 1

enum class IngestStatus { OK, DUPLICATE, NOT_TEXT, EMPTY };

struct IngestResult {
    IngestStatus status;
    uint32_t firstChunk = 0, chunkCount = 0, topicCount = 0;
};

struct Source {
    uint32_t docId, chunkId, topicId;
    std::string topicPath;
    std::string snippet;
    float score;
};

struct Answer {
    std::string text;
    Vec<Source> sources;
    bool usedModel;
};

struct Question {
    uint32_t chunkId, topicId;
    char stem[200];
    char options[4][80];
    uint8_t correct;
    uint8_t origin;
};

struct TopicInfo { uint32_t topicId, parentId; std::string path; };

struct TopicMastery {
    uint32_t topicId;
    std::string path;
    float ema;
    uint32_t attempts, correct;
    int64_t lastSeen;
};

struct AnswerResult { uint32_t topicId; bool correct; };

struct EngineConfig {
    int chunkWords = 200, chunkOverlap = 30, topK = 4, contextTokens = 1024;
    float hybridAlpha = 0.6f, beta = 0.3f;
    std::string llmProvider = "python_bridge";
    std::string llmEndpoint = "http://127.0.0.1:9000";
};

struct IKnowledgeEngine {
    virtual bool open(const std::string& dataDir) = 0;
    virtual void applyConfig(const EngineConfig& c) = 0;

    virtual IngestResult ingest(uint32_t roomId, uint32_t docId,
                                const std::string& title, const std::string& text) = 0;
    virtual void setDocActive(uint32_t docId, bool active) = 0;
    virtual void recordResults(uint32_t userId, uint32_t roomId,
                               const Vec<AnswerResult>& r, int64_t now) = 0;
    virtual void reembedAll() = 0;

    virtual std::string chunkText(uint32_t chunkId) = 0;
    virtual Vec<Source> related(uint32_t chunkId, int maxN) = 0;
    virtual Vec<TopicInfo> topics(uint32_t roomId) = 0;
    virtual Vec<TopicMastery> mastery(uint32_t userId, uint32_t roomId) = 0;
    virtual Vec<uint32_t> pickQuizTopics(uint32_t userId, uint32_t roomId, int n) = 0;

    virtual Answer ask(uint32_t roomId, const std::string& question) = 0;
    virtual Vec<Question> buildQuiz(uint32_t roomId,
                                    const Vec<uint32_t>& topicIds, int count) = 0;

    virtual ~IKnowledgeEngine() = default;
};

IKnowledgeEngine* makeEngine();
IKnowledgeEngine* makeMockEngine();
