#pragma once
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>
using namespace std;

struct Chunk {
    string title;  // which notes this chunk came from
    string text;
};

inline vector<Chunk> chunkText(const string& title, const string& text,
                               int chunkWords = 200, int overlap = 30) {
    if (chunkWords < 1) chunkWords = 200;
    if (overlap < 0 || overlap >= chunkWords) overlap = 0;

    // 1. Split the text into words
    vector<string> words;
    istringstream in(text);
    string w;
    while (in >> w) words.push_back(w);

    // 2. Group the words into overlapping chunks
    vector<Chunk> chunks;
    size_t step = chunkWords - overlap;
    for (size_t start = 0; start < words.size(); start += step) {
        size_t end = min(start + chunkWords, words.size());
        string piece;
        for (size_t i = start; i < end; i++) {
            if (i > start) piece += ' ';
            piece += words[i];
        }
        chunks.push_back({title, piece});
        if (end == words.size()) break;
    }
    return chunks;
}