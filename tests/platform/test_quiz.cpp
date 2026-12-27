#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include "check.h"
#include "core/Quiz.h"

static Question makeQuestion(const char* stem, uint8_t correct, uint32_t topic, uint32_t chunk) {
    Question q{};
    q.chunkId = chunk;
    q.topicId = topic;
    std::snprintf(q.stem, sizeof q.stem, "%s", stem);
    std::snprintf(q.options[0], sizeof q.options[0], "first");
    std::snprintf(q.options[1], sizeof q.options[1], "second");
    std::snprintf(q.options[2], sizeof q.options[2], "third");
    std::snprintf(q.options[3], sizeof q.options[3], "fourth");
    q.correct = correct;
    q.origin = 1;
    return q;
}

static long long fileSize(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    return static_cast<long long>(in.tellg());
}

void test_quiz() {
    const char* qp = "srag_test_quizzes.bin";
    const char* sp = "srag_test_questions.bin";
    std::remove(qp); std::remove(sp);
    {
        QuizStore s;
        CHECK(s.open(qp, sp));

        Vec<Question> qs;
        qs.push_back(makeQuestion("Q one", 0, 1, 10));
        qs.push_back(makeQuestion("Q two", 2, 2, 11));
        qs.push_back(makeQuestion("Q three", 3, 1, 12));
        uint32_t id = 0;
        CHECK(s.create(5, 9, qs, 1000, id) == QuizStatus::OK);
        CHECK(id == 1);

        QuizInfo info;
        CHECK(s.getQuiz(1, info));
        CHECK(info.userId == 5 && info.roomId == 9 && info.count == 3 && !info.submitted && info.createdAt == 1000);
        CHECK(!s.getQuiz(0, info)); CHECK(!s.getQuiz(2, info));

        Vec<QuestionRecord> got;
        CHECK(s.getQuestions(1, got));
        CHECK(got.size() == 3);
        CHECK(std::string(got[1].stem) == "Q two" && got[1].correct == 2 && got[1].chunkId == 11);
        CHECK(std::string(got[2].options[3]) == "fourth" && got[0].chosen == kUnanswered);

        Vec<Question> bad;
        bad.push_back(makeQuestion("Bad", 4, 1, 1));
        CHECK(s.create(5, 9, bad, 1001, id) == QuizStatus::BAD_INPUT);
        CHECK(s.create(5, 9, Vec<Question>(), 1001, id) == QuizStatus::BAD_INPUT);

        QuizGrade grade;
        Vec<uint8_t> two;  two.push_back(0); two.push_back(1);
        CHECK(s.submit(1, 5, two, grade) == QuizStatus::BAD_ANSWERS);
        Vec<uint8_t> weird;  weird.push_back(0); weird.push_back(7); weird.push_back(0);
        CHECK(s.submit(1, 5, weird, grade) == QuizStatus::BAD_ANSWERS);
        Vec<uint8_t> ans;  ans.push_back(0); ans.push_back(1); ans.push_back(kUnanswered);
        CHECK(s.submit(1, 6, ans, grade) == QuizStatus::NOT_OWNER);
        CHECK(s.submit(99, 5, ans, grade) == QuizStatus::NOT_FOUND);
        CHECK(s.getQuiz(1, info) && !info.submitted);

        CHECK(s.submit(1, 5, ans, grade) == QuizStatus::OK);
        CHECK(grade.info.submitted && grade.info.score == 1 && grade.info.count == 3);
        CHECK(grade.questions.size() == 3);
        CHECK(grade.questions[0].chosen == 0 && grade.questions[1].chosen == 1 && grade.questions[2].chosen == kUnanswered);
        CHECK(s.submit(1, 5, ans, grade) == QuizStatus::ALREADY_SUBMITTED);

        Vec<Question> qs2;
        qs2.push_back(makeQuestion("Second quiz", 1, 3, 20));
        CHECK(s.create(6, 9, qs2, 2000, id) == QuizStatus::OK);
        CHECK(id == 2);
        CHECK(s.getQuiz(2, info) && info.count == 1 && !info.submitted);
    }
    CHECK(fileSize(qp) == 16 + 2 * 28);
    CHECK(fileSize(sp) == 16 + 4 * 536);
    {
        QuizStore s;
        CHECK(s.open(qp, sp));
        QuizInfo info;
        CHECK(s.getQuiz(1, info) && info.submitted && info.score == 1);
        CHECK(s.getQuiz(2, info) && !info.submitted);
        Vec<QuestionRecord> got;
        CHECK(s.getQuestions(1, got));
        CHECK(got[1].chosen == 1 && got[0].chosen == 0 && got[2].chosen == kUnanswered);
        CHECK(s.getQuestions(2, got) && got.size() == 1 && std::string(got[0].stem) == "Second quiz");
        Vec<uint8_t> a;  a.push_back(1);
        QuizGrade grade;
        CHECK(s.submit(2, 6, a, grade) == QuizStatus::OK);
        CHECK(grade.info.score == 1);
        Vec<Question> qs3;
        qs3.push_back(makeQuestion("Third quiz", 0, 1, 1));
        uint32_t id = 0;
        CHECK(s.create(5, 9, qs3, 3000, id) == QuizStatus::OK);
        CHECK(id == 3);
    }
    std::remove(qp); std::remove(sp);
}
