#pragma once
#include <cctype>
#include <cmath>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "rag/Chunker.h"
using namespace std;

struct SearchResult {
    int chunkId;
    double score;
};

// "What is a Stack?" -> what, is, a, stack
inline vector<string> tokenize(const string& text) {
    vector<string> tokens;
    string word;
    for (unsigned char c : text) {
        if (isalnum(c)) word += (char)tolower(c);
        else if (!word.empty()) { tokens.push_back(word); word.clear(); }
    }
    if (!word.empty()) tokens.push_back(word);
    return tokens;
}

class SearchIndex {
    // word -> (chunkId -> how many times the word appears in that chunk)
    unordered_map<string, unordered_map<int, int>> index;
    vector<int> chunkLength;  // words in each chunk
    double averageLength = 0;

public:
    void build(const vector<Chunk>& chunks) {
        index.clear();
        chunkLength.clear();
        double total = 0;
        for (size_t id = 0; id < chunks.size(); id++) {
            vector<string> tokens = tokenize(chunks[id].text);
            for (const string& t : tokens) index[t][(int)id]++;
            chunkLength.push_back((int)tokens.size());
            total += tokens.size();
        }
        averageLength = chunks.empty() ? 0 : total / chunks.size();
    }

    // Returns the best topK chunks, best first.
    vector<SearchResult> search(const string& question, int topK = 4) const {
        const double k1 = 1.5, b = 0.75;  // standard BM25 settings
        double n = (double)chunkLength.size();
        unordered_map<int, double> scores;

        vector<string> tokens = tokenize(question);
        unordered_set<string> uniqueWords(tokens.begin(), tokens.end());
        for (const string& word : uniqueWords) {
            auto it = index.find(word);
            if (it == index.end()) continue;
            double df = (double)it->second.size();  // chunks containing the word
            double idf = log(1 + (n - df + 0.5) / (df + 0.5));  // rare words count more
            for (auto& entry : it->second) {
                double tf = entry.second;
                double lengthRatio = chunkLength[entry.first] / averageLength;
                scores[entry.first] += idf * tf * (k1 + 1) / (tf + k1 * (1 - b + b * lengthRatio));
            }
        }

        priority_queue<pair<double, int>> best;  // max-heap: highest score on top
        for (auto& s : scores) best.push({s.second, s.first});

        vector<SearchResult> results;
        while (!best.empty() && (int)results.size() < topK) {
            results.push_back({best.top().second, best.top().first});
            best.pop();
        }
        return results;
    }
};