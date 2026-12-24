#include <iostream>
#include "quiz/Performance.h"
#include "quiz/QuizMaker.h"
#include "quiz/QuizRequest.h"
#include "rag/AnswerEngine.h"
#include "storage/Storage.h"

void runQuiz(QuizMaker& maker, Performance& performance, const QuizRequest& request) {
    vector<string> weak = performance.weakTopics();
    if (request.onlyWeak && weak.empty()) {
        cout << "You have no weak topics yet. Say \"quiz me\" to practise everything.\n";
        return;
    }
    vector<Question> quiz = maker.makeQuiz(request.count, request.topics, weak, request.onlyWeak);
    if (quiz.empty()) {
        cout << "Your notes do not have enough about this for a quiz.\n";
        return;
    }
    if ((int)quiz.size() < request.count)
        cout << "Your notes have enough for " << quiz.size() << " question(s) on this.\n";

    int score = 0;
    for (size_t i = 0; i < quiz.size(); i++) {
        const Question& q = quiz[i];
        cout << "\nQ" << i + 1 << ". " << q.text << "\n";
        for (size_t j = 0; j < q.options.size(); j++)
            cout << "  " << (char)('A' + j) << ") " << q.options[j] << "\n";

        string reply;
        cout << "Your answer: ";
        if (!getline(cin, reply)) return;
        bool isCorrect = !reply.empty() && toupper((unsigned char)reply[0]) == 'A' + q.correct;
        performance.record(q.topic, isCorrect);
        if (!performance.save()) cout << "Could not save your result.\n";
        if (isCorrect) {
            cout << "Correct!\n";
            score++;
        } else {
            cout << "Wrong. The answer is " << (char)('A' + q.correct) << ") "
                 << q.options[q.correct] << "\n";
        }
    }
    cout << "\nScore: " << score << "/" << quiz.size() << "\n\n";
    performance.print();
}

int main() {
    vector<Chunk> chunks;
    if (!loadChunks("data/chunks.bin", chunks)) {
        cout << "Run test_storage first to create data/chunks.bin\n";
        return 1;
    }
    SearchIndex index;
    index.build(chunks);
    PythonModel model;
    AnswerEngine engine(chunks, index, model);
    QuizMaker maker(chunks);
    Performance performance("data/performance.bin");

    cout << "Ask a question, or say something like: make a quiz on linked list\n";
    string message;
    while (cout << "\nYou: " && getline(cin, message) && message != "exit") {
        QuizRequest request = readQuizRequest(message);
        if (request.isQuiz) {
            runQuiz(maker, performance, request);
        } else if (isPerformanceRequest(message)) {
            performance.print();
        } else {
            Answer answer = engine.ask(message);
            cout << "StudyRAG: " << answer.text << "\n";
        }
    }
}