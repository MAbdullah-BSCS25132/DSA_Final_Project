#pragma once
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

#include "KnowledgeEngine.h"
#include "ds/Vec.h"
#include "storage/BinaryFile.h"

#pragma pack(push, 1)
struct QuizRecord {
    uint32_t quizId, userId, roomId;
    int64_t  createdAt;
    uint32_t firstQuestion;
    uint16_t count;
    uint16_t score;
};
#pragma pack(pop)
static_assert(sizeof(QuizRecord) == 28, "quizzes.bin record must be 28 bytes");

struct QuestionRecord {
    uint32_t quizId, chunkId, topicId;
    char     stem[200];
    char     options[4][80];
    uint8_t  correct;
    uint8_t  origin;
    uint8_t  chosen;
    uint8_t  pad;
};
static_assert(sizeof(QuestionRecord) == 536, "questions.bin record must be 536 bytes");

constexpr uint16_t kNotSubmitted = 0xFFFF;
constexpr uint8_t kUnanswered = 255;

struct QuizInfo {
    uint32_t quizId = 0, userId = 0, roomId = 0;
    int64_t createdAt = 0;
    uint32_t count = 0, score = 0;
    bool submitted = false;
};

struct QuizGrade {
    QuizInfo info;
    Vec<QuestionRecord> questions;
};

enum class QuizStatus { OK, NOT_FOUND, NOT_OWNER, ALREADY_SUBMITTED, BAD_ANSWERS, BAD_INPUT, IO_ERROR };

class QuizStore {
public:
    bool open(const std::string& quizzesPath, const std::string& questionsPath) {
        std::lock_guard<std::mutex> g(m_);
        quizzes_.clear();
        questions_.clear();
        if (!quizFile_.open(quizzesPath, FileType::Quizzes)) return false;
        if (!questionFile_.open(questionsPath, FileType::Questions)) return false;
        for (uint32_t i = 0; i < questionFile_.count(); ++i) {
            QuestionRecord q{};
            if (!questionFile_.read(i, q)) return false;
            questions_.push_back(q);
        }
        for (uint32_t i = 0; i < quizFile_.count(); ++i) {
            QuizRecord r{};
            if (!quizFile_.read(i, r) || r.quizId != i + 1) return false;
            if (static_cast<uint64_t>(r.firstQuestion) + r.count > questions_.size()) return false;
            quizzes_.push_back(r);
        }
        return true;
    }

    QuizStatus create(uint32_t userId, uint32_t roomId, const Vec<Question>& qs, int64_t now,
                      uint32_t& quizId) {
        if (qs.size() == 0 || qs.size() > 100) return QuizStatus::BAD_INPUT;
        for (size_t i = 0; i < qs.size(); ++i)
            if (qs[i].correct > 3 || qs[i].stem[0] == '\0') return QuizStatus::BAD_INPUT;
        std::lock_guard<std::mutex> g(m_);
        if (!quizFile_.isOpen() || !questionFile_.isOpen()) return QuizStatus::IO_ERROR;

        uint32_t id = static_cast<uint32_t>(quizzes_.size()) + 1;
        uint32_t first = static_cast<uint32_t>(questions_.size());
        for (size_t i = 0; i < qs.size(); ++i) {
            QuestionRecord r{};
            r.quizId = id;
            r.chunkId = qs[i].chunkId;
            r.topicId = qs[i].topicId;
            std::memcpy(r.stem, qs[i].stem, sizeof r.stem);
            std::memcpy(r.options, qs[i].options, sizeof r.options);
            r.stem[sizeof r.stem - 1] = '\0';
            for (auto& o : r.options) o[sizeof o - 1] = '\0';
            r.correct = qs[i].correct;
            r.origin = qs[i].origin;
            r.chosen = kUnanswered;
            if (questionFile_.append(r) == 0xFFFFFFFFu) return QuizStatus::IO_ERROR;
            questions_.push_back(r);
        }
        QuizRecord q{};
        q.quizId = id;
        q.userId = userId;
        q.roomId = roomId;
        q.createdAt = now;
        q.firstQuestion = first;
        q.count = static_cast<uint16_t>(qs.size());
        q.score = kNotSubmitted;
        if (quizFile_.append(q) == 0xFFFFFFFFu) return QuizStatus::IO_ERROR;
        questionFile_.flush();
        quizFile_.flush();
        quizzes_.push_back(q);
        quizId = id;
        return QuizStatus::OK;
    }

    bool getQuiz(uint32_t quizId, QuizInfo& out) {
        std::lock_guard<std::mutex> g(m_);
        if (quizId == 0 || quizId > quizzes_.size()) return false;
        out = toInfo(quizzes_[quizId - 1]);
        return true;
    }

    bool getQuestions(uint32_t quizId, Vec<QuestionRecord>& out) {
        std::lock_guard<std::mutex> g(m_);
        if (quizId == 0 || quizId > quizzes_.size()) return false;
        const QuizRecord& q = quizzes_[quizId - 1];
        out.clear();
        for (uint32_t i = 0; i < q.count; ++i) out.push_back(questions_[q.firstQuestion + i]);
        return true;
    }

    QuizStatus submit(uint32_t quizId, uint32_t userId, const Vec<uint8_t>& chosen, QuizGrade& out) {
        std::lock_guard<std::mutex> g(m_);
        if (quizId == 0 || quizId > quizzes_.size()) return QuizStatus::NOT_FOUND;
        QuizRecord& q = quizzes_[quizId - 1];
        if (q.userId != userId) return QuizStatus::NOT_OWNER;
        if (q.score != kNotSubmitted) return QuizStatus::ALREADY_SUBMITTED;
        if (chosen.size() != q.count) return QuizStatus::BAD_ANSWERS;
        for (size_t i = 0; i < chosen.size(); ++i)
            if (chosen[i] > 3 && chosen[i] != kUnanswered) return QuizStatus::BAD_ANSWERS;

        uint16_t score = 0;
        for (uint32_t i = 0; i < q.count; ++i) {
            QuestionRecord& r = questions_[q.firstQuestion + i];
            r.chosen = chosen[i];
            if (r.chosen == r.correct) ++score;
            if (!questionFile_.write(q.firstQuestion + i, r)) return QuizStatus::IO_ERROR;
        }
        q.score = score;
        if (!quizFile_.write(quizId - 1, q)) return QuizStatus::IO_ERROR;
        questionFile_.flush();
        quizFile_.flush();

        out.info = toInfo(q);
        out.questions.clear();
        for (uint32_t i = 0; i < q.count; ++i) out.questions.push_back(questions_[q.firstQuestion + i]);
        return QuizStatus::OK;
    }

private:
    static QuizInfo toInfo(const QuizRecord& r) {
        QuizInfo i;
        i.quizId = r.quizId;
        i.userId = r.userId;
        i.roomId = r.roomId;
        i.createdAt = r.createdAt;
        i.count = r.count;
        i.submitted = r.score != kNotSubmitted;
        i.score = i.submitted ? r.score : 0;
        return i;
    }

    std::mutex m_;
    BinaryFile<QuizRecord> quizFile_;
    BinaryFile<QuestionRecord> questionFile_;
    Vec<QuizRecord> quizzes_;
    Vec<QuestionRecord> questions_;
};
