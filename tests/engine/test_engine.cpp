#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include "KnowledgeEngine.h"
using namespace std;

int failed = 0;
void check(bool ok, const string& name) {
    cout << (ok ? "OK    " : "FAIL  ") << name << "\n";
    if (!ok) failed++;
}

string readFile(const string& path) {
    ifstream in(path);
    stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

int main() {
    const string folder = "/tmp/studyrag_test";
    filesystem::remove_all(folder);
    string dsa = readFile("data/text.txt"), os = readFile("data/os.txt");

    unique_ptr<IKnowledgeEngine> engine(makeEngine());
    check(engine->open(folder), "open");

    // Room 1 has two notes, room 2 has one
    IngestResult first = engine->ingest(1, 100, "dsa", dsa);
    check(first.status == IngestStatus::OK && first.chunkCount == 3, "add notes");
    check(engine->ingest(1, 101, "os", os).status == IngestStatus::OK, "add more notes");
    check(engine->ingest(2, 200, "os", os).status == IngestStatus::OK, "same notes in another room");
    check(engine->ingest(1, 102, "os", "new text").status == IngestStatus::DUPLICATE, "duplicate");
    check(engine->ingest(1, 103, "empty", " \n ").status == IngestStatus::EMPTY, "empty file");
    check(engine->ingest(1, 104, "bin", string("a\0b", 3)).status == IngestStatus::NOT_TEXT, "not text");
    check(!engine->chunkText(first.firstChunk).empty() && engine->chunkText(9999).empty(), "chunk text");
    check(engine->related(first.firstChunk, 2).size() == 2, "related notes");

    // turtle -> reef -> coral: the first and last share no words, only the graph connects them
    engine->ingest(3, 300, "one", "A turtle is an animal with one hard shell that swims near any reef.");
    engine->ingest(3, 301, "two", "A reef is a long ridge made from living coral.");
    uint32_t coral = engine->ingest(3, 302, "three", "A coral is a tiny sea creature.").firstChunk;
    engine->ingest(3, 303, "four", "A violin is an instrument played using a bow.");
    auto linked = engine->related(coral, 5);
    check(linked.size() == 2 && linked[0].docId == 301 && linked[1].docId == 300,
          "related notes use the topic graph");

    // Student 1 gets the weakest topic wrong
    uint32_t weak = engine->pickQuizTopics(1, 1, 3)[2];
    Vec<AnswerResult> wrong;
    wrong.push_back({weak, false});
    engine->recordResults(1, 1, wrong, 1000);
    check(engine->pickQuizTopics(1, 1, 1)[0] == weak, "weakest topic first");
    check(engine->pickQuizTopics(2, 1, 1)[0] != weak, "other student not affected");

    Vec<Question> quiz = engine->buildQuiz(1, engine->pickQuizTopics(1, 1, 3), 5);
    check(quiz.size() == 5 && quiz[0].topicId == weak, "quiz on weak topics");
    check(engine->buildQuiz(1, Vec<uint32_t>(), 4).size() == 4, "quiz on everything");

    // Delete and undo
    size_t before = engine->topics(1).size();
    engine->setDocActive(101, false);
    check(engine->topics(1).size() < before, "delete notes");
    check(engine->ask(1, "What is a deadlock?").sources.empty(), "deleted notes are not used");
    engine->setDocActive(101, true);
    check(engine->topics(1).size() == before, "undo delete");
        // Notes are compressed on disk
    string saved = readFile(folder + "/engine_docs.bin");
    check(saved.compare(0, 4, "HUF1") == 0 && saved.size() < dsa.size() + 2 * os.size(), "notes compressed");

    // Close and open again
    engine.reset(makeEngine());
    check(engine->open(folder) && engine->topics(1).size() == before, "notes saved");
    for (const TopicMastery& t : engine->mastery(1, 1))
        if (t.topicId == weak)
            check(t.attempts == 1 && fabs(t.ema - 0.35f) < 0.001f, "performance saved: " + t.path);

    Answer answer = engine->ask(1, "What is a deadlock?");
    cout << "\nAnswer: " << answer.text << "\n";
    for (const Source& s : answer.sources) cout << "Source: chunk " << s.chunkId << ", topic " << s.topicPath << "\n";
    cout << "\nExample question: " << quiz[0].stem << "\n";
    cout << (failed == 0 ? "\nEngine OK\n" : "\nSome checks failed\n");
    return failed;
}