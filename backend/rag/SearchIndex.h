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

// Common words that say nothing about the topic of a question.
inline bool isStopWord(const string& word) {
    static const unordered_set<string> stopWords = {
        "a", "an", "the", "is", "are", "was", "were", "be", "been", "am", "it", "its",
        "this", "that", "these", "those", "of", "in", "on", "at", "to", "for", "from",
        "by", "with", "about", "between", "and", "or", "but", "not", "if", "as", "so",
        "what", "which", "who", "when", "where", "why", "how", "do", "does", "did",
        "can", "could", "will", "would", "should", "has", "have", "had", "i", "me",
        "my", "we", "you", "your", "they", "their", "there", "use", "used", "uses",
        "using", "work", "works", "explain", "define", "describe", "tell", "give"};
    return stopWords.count(word) > 0;
}

class SearchIndex {
    // word -> (chunkId -> how many times the word appears in that chunk)
    unordered_map<string, unordered_map<int, int>> index;
    // joined word -> its two parts, so "linkedlist" also finds "linked list"
    unordered_map<string, pair<string, string>> joinedWords;
    vector<int> chunkLength;  // words in each chunk
    double averageLength = 0;

public:
    void build(const vector<Chunk>& chunks) {
        index.clear();
        joinedWords.clear();
        chunkLength.clear();
        double total = 0;
        for (size_t id = 0; id < chunks.size(); id++) {
            vector<string> tokens = tokenize(chunks[id].text);
            for (size_t i = 0; i < tokens.size(); i++) {
                if (isStopWord(tokens[i])) continue;
                index[tokens[i]][(int)id]++;
                if (i + 1 < tokens.size() && !isStopWord(tokens[i + 1]))
                    joinedWords[tokens[i] + tokens[i + 1]] = {tokens[i], tokens[i + 1]};
            }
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

        unordered_set<string> uniqueWords;
        for (const string& word : tokenize(question)) {
            auto joined = joinedWords.find(word);
            if (index.count(word) == 0 && joined != joinedWords.end()) {
                uniqueWords.insert(joined->second.first);
                uniqueWords.insert(joined->second.second);
            } else {
                uniqueWords.insert(word);
            }
        }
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