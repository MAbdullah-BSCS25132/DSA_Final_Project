#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_set>
#include <vector>
#include "rag/SearchIndex.h"
using namespace std;

struct QuizRequest {
    bool isQuiz = false;
    int count = 5;
    bool onlyWeak = false;  // "quiz me on my weak topics"
    bool isShort = false;   // "ask me short questions on stack"
    vector<string> topics;  // empty means all the notes
};

// "Make 3 questions on linked list and stack" -> quiz, 3 questions, {"linked list", "stack"}
inline QuizRequest readQuizRequest(const string& message) {
    static const unordered_set<string> actions = {
        "ask", "make", "create", "generate", "give", "start", "take", "test", "want", "need"};
    static const unordered_set<string> fillers = {
        "quiz", "quizzes", "question", "questions", "mcq", "mcqs", "please", "now", "some",
        "topic", "topics", "related", "all", "everything", "notes", "let", "s", "us",
        "area", "areas", "short", "written", "answer", "answers", "evaluate", "check", "mark"};

    QuizRequest request;
    bool saysQuiz = false, saysQuestion = false, hasAction = false, saysShort = false;
    string topic;
    for (const string& word : tokenize(message)) {
        if (word == "quiz" || word == "quizzes" || word == "mcq" || word == "mcqs") saysQuiz = true;
        if (word == "question" || word == "questions") saysQuestion = true;
        if (word == "short" || word == "written") saysShort = true;

        if (word == "and" || word == "or") {  // the next words are another topic
            if (!topic.empty()) request.topics.push_back(topic);
            topic.clear();
        } else if (all_of(word.begin(), word.end(), [](unsigned char c) { return isdigit(c); })) {
            if (word.size() <= 2) request.count = max(1, min(20, stoi(word)));
        } else if (word == "weak" || word == "weakest") {
            request.onlyWeak = true;
        } else if (actions.count(word)) {
            hasAction = true;
        } else if (!fillers.count(word) && !isStopWord(word)) {
            topic += (topic.empty() ? "" : " ") + word;
        }
    }
    if (!topic.empty()) request.topics.push_back(topic);
    request.isShort = saysShort && saysQuestion;
    request.isQuiz = saysQuiz || request.isShort || (saysQuestion && hasAction);
    return request;
}

// "Show my performance", "What are my weak topics?"
inline bool isPerformanceRequest(const string& message) {
    static const unordered_set<string> names = {
        "performance", "progress", "score", "scores", "results", "weak", "weakest"};
    bool saysMy = false, saysName = false;
    for (const string& word : tokenize(message)) {
        if (word == "my") saysMy = true;
        if (names.count(word)) saysName = true;
    }
    return saysMy && saysName;
}