#include <iostream>
#include "rag/SearchIndex.h"
#include "storage/Storage.h"

int main() {
    vector<Chunk> chunks;
    if (!loadChunks("data/chunks.bin", chunks)) {
        cout << "Run test_storage first to create data/chunks.bin\n";
        return 1;
    }

    SearchIndex index;
    index.build(chunks);

    string question;
    cout << "Ask a question: ";
    getline(cin, question);

    vector<SearchResult> results = index.search(question, 2);
    if (results.empty()) cout << "No matching chunk found\n";
    for (const SearchResult& r : results) {
        cout << "\nChunk " << r.chunkId << " (score " << r.score << ")\n"
             << chunks[r.chunkId].text << "\n";
    }
}