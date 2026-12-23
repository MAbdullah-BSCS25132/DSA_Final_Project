#include <cmath>
#include <memory>
#include <string>
#include "check.h"
#include "KnowledgeEngine.h"

static bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

void test_mock_engine() {
    std::unique_ptr<IKnowledgeEngine> e(makeMockEngine());
    CHECK(e != nullptr);
    if (!e) return;
    CHECK(e->open("data/"));

    const std::string text =
        "Arrays are contiguous.\nThey index fast.\n\nTrees have nodes.\n\nGraphs have edges.\n";

    // ingest
    IngestResult r = e->ingest(10, 100, "notes.md", text);
    CHECK(r.status == IngestStatus::OK);
    CHECK(r.chunkCount == 3); CHECK(r.topicCount == 3);
    CHECK(e->chunkText(r.firstChunk) == "Arrays are contiguous.\nThey index fast.");
    CHECK(e->chunkText(9999).empty());

    // duplicate title, empty text, binary data
    CHECK(e->ingest(10, 101, "notes.md", text).status == IngestStatus::DUPLICATE);
    CHECK(e->ingest(10, 102, "blank.md", "  \n\n ").status == IngestStatus::EMPTY);
    CHECK(e->ingest(10, 103, "bin.md", std::string("ab\0cd", 5)).status == IngestStatus::NOT_TEXT);

    // ask: mock answer plus the room's first chunk as source
    Answer a = e->ask(10, "What is an array?");
    CHECK(a.text == "Mock answer: What is an array?");
    CHECK(a.usedModel);
    CHECK(a.sources.size() == 1);
    CHECK(a.sources[0].chunkId == r.firstChunk);

    // delete and undo
    e->setDocActive(100, false);
    CHECK(e->ask(10, "again").sources.size() == 0);
    e->setDocActive(100, true);
    CHECK(e->ask(10, "again").sources.size() == 1);

    // related
    CHECK(e->related(r.firstChunk, 5).size() == 2);
    CHECK(e->related(r.firstChunk, 1).size() == 1);

    // topics
    CHECK(e->topics(10).size() == 3);

    // quiz: right answer is always option A
    Vec<uint32_t> ts; ts.push_back(1); ts.push_back(2);
    Vec<Question> quiz = e->buildQuiz(10, ts, 5);
    CHECK(quiz.size() == 5);
    bool allA = true;
    for (const Question& q : quiz) allA = allA && q.correct == 0;
    CHECK(allA);
    CHECK(quiz[0].topicId == 1); CHECK(quiz[1].topicId == 2); CHECK(quiz[2].topicId == 1);

    // mastery really changes (beta 0.3): 0.5 -> 0.35 -> 0.545
    Vec<AnswerResult> wrong; wrong.push_back(AnswerResult{2, false});
    e->recordResults(1, 10, wrong, 1000);
    float ema2 = -1;
    for (const TopicMastery& t : e->mastery(1, 10)) if (t.topicId == 2) ema2 = t.ema;
    CHECK(near(ema2, 0.35f));
    Vec<uint32_t> pick = e->pickQuizTopics(1, 10, 1);
    CHECK(pick.size() == 1); CHECK(pick[0] == 2);        // weakest topic first

    Vec<AnswerResult> right; right.push_back(AnswerResult{2, true});
    e->recordResults(1, 10, right, 2000);
    for (const TopicMastery& t : e->mastery(1, 10)) {
        if (t.topicId == 2) {
            CHECK(near(t.ema, 0.545f)); CHECK(t.attempts == 2); CHECK(t.correct == 1);
            CHECK(t.lastSeen == 2000);
        }
    }
    // another user is unaffected
    for (const TopicMastery& t : e->mastery(2, 10)) CHECK(near(t.ema, 0.5f));
}
