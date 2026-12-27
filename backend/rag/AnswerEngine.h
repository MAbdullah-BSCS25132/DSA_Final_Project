#pragma once
#include <string>
#include <vector>
#include "ai/LanguageModel.h"
#include "rag/SearchIndex.h"
using namespace std;

struct RagAnswer {
    string text;
    vector<int> sources;  // chunk ids the answer came from
};

// A completion model keeps writing, so keep only the first line and at most 2 sentences.
inline string trimAnswer(const string& raw, int maxSentences = 2) {
    size_t start = raw.find_first_not_of(" \n\r\t");
    if (start == string::npos) return "";
    string line = raw.substr(start, raw.find('\n', start) - start);

    int sentences = 0;
    for (size_t i = 0; i < line.size(); i++) {
        bool endsHere = i + 1 == line.size() || line[i + 1] == ' ';
        if ((line[i] == '.' || line[i] == '!' || line[i] == '?') && endsHere)
            if (++sentences == maxSentences) return line.substr(0, i + 1);
    }
    return line;
}

class AnswerEngine {
    const vector<Chunk>& chunks;
    const SearchIndex& index;
    LanguageModel& model;

public:
    AnswerEngine(const vector<Chunk>& chunks, const SearchIndex& index, LanguageModel& model)
        : chunks(chunks), index(index), model(model) {}

    RagAnswer ask(const string& question, int topK = 2) {
        RagAnswer answer;
        vector<SearchResult> results = index.search(question, topK);
        if (results.empty()) {
            answer.text = "Your notes do not cover this.";
            return answer;
        }

        // The model only continues text, so the prompt ends where the answer should begin.
        string prompt = "Answer the question using only the notes.\n\nNotes:\n";
        for (const SearchResult& r : results) {
            prompt += chunks[r.chunkId].text + "\n\n";
            answer.sources.push_back(r.chunkId);
        }
        prompt += "Question: " + question + "\nAnswer:";

        if (!model.complete(prompt, answer.text)) {
            answer.text = "The AI model is not running. Start bridge/server.py first.";
            answer.sources.clear();
            return answer;
        }
        answer.text = trimAnswer(answer.text);
        return answer;
    }
};