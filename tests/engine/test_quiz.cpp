#include <iostream>
#include "quiz/QuizMaker.h"
#include "storage/Storage.h"

int main() {
    vector<Chunk> chunks;
    if (!loadChunks("data/chunks.bin", chunks)) {
        cout << "Run test_storage first to create data/chunks.bin\n";
        return 1;
    }

    QuizMaker maker(chunks);
    vector<QuizItem> quiz = maker.makeQuiz(5);
    if (quiz.empty()) {
        cout << "These notes are too short for a quiz\n";
        return 1;
    }

    int score = 0;
    for (size_t i = 0; i < quiz.size(); i++) {
        const QuizItem& q = quiz[i];
        cout << "\nQ" << i + 1 << ". " << q.text << "\n";
        for (size_t j = 0; j < q.options.size(); j++)
            cout << "  " << (char)('A' + j) << ") " << q.options[j] << "\n";

        string reply;
        cout << "Your answer: ";
        if (!getline(cin, reply)) break;
        if (!reply.empty() && toupper((unsigned char)reply[0]) == 'A' + q.correct) {
            cout << "Correct!\n";
            score++;
        } else {
            cout << "Wrong. The answer is " << (char)('A' + q.correct) << ") "
                 << q.options[q.correct] << "\n";
        }
    }
    cout << "\nScore: " << score << "/" << quiz.size() << "\n";
}