#pragma once
#include <string>
#include "core/Quiz.h"
#include "KnowledgeEngine.h"
#include "core/AnswerCache.h"
#include "core/Auth.h"
#include "core/Config.h"
#include "core/Docs.h"
#include "core/Events.h"
#include "core/Leaderboard.h"
#include "core/RateLimiter.h"
#include "core/Rooms.h"
#include "core/Worker.h"

struct AppContext {
    Config config;
    AuthService auth;
    RoomService rooms;
    DocService docs;
    QuizStore quizzes;
    EventLog events;
    Leaderboard leaderboard;
    RateLimiter limiter;
    AnswerCache cache{200};
    JobWorker writer{256};
    JobWorker modelWorker{64};
    IKnowledgeEngine* engine = nullptr;

    bool open(const std::string& dataDir, IKnowledgeEngine* eng) {
        engine = eng;
        if (!config.open(dataDir + "/config.bin")) return false;
        if (!auth.open(dataDir + "/users.bin")) return false;
        if (!rooms.open(dataDir + "/rooms.bin", dataDir + "/members.bin")) return false;
        docs.init(engine, &rooms, &config);
        if (!docs.open(dataDir + "/docs.bin")) return false;
        if (!quizzes.open(dataDir + "/quizzes.bin", dataDir + "/questions.bin")) return false;
        if (!events.open(dataDir + "/events.log")) return false;
        events.forEach([this](const EventInfo& e) {
            if (e.type == EV_QUIZ) leaderboard.add(e.roomId, e.userId, e.value);
        });
        if (engine) {
            if (!engine->open(dataDir)) return false;
            engine->applyConfig(config.toEngineConfig());
        }
        return true;
    }
};
