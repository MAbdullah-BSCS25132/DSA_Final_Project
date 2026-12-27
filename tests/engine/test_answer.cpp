#include <iostream>
#include "rag/AnswerEngine.h"
#include "storage/Storage.h"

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

    string question;
    while (cout << "\nAsk a question (or exit): " && getline(cin, question) && question != "exit") {
        RagAnswer answer = engine.ask(question);
        cout << "Answer: " << answer.text << "\nSources:";
        for (int id : answer.sources) cout << " chunk " << id;
        cout << "\n";
    }
}