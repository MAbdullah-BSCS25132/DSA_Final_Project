#pragma once
#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "rag/SearchIndex.h"
using namespace std;

struct ShortResult {
    int percent = 0;         // 0 to 100
    vector<string> missing;  // important words the student did not mention

    bool isCorrect() const { return percent >= 60; }
};

// "points", "pointed" and "pointer" all become "point", so they count as the same word.
inline string wordRoot(string word) {
    for (const string& ending : {string("ing"), string("ed"), string("er"), string("es"), string("s"), string("e")}) {
        if (word.size() >= ending.size() + 3 &&
            word.compare(word.size() - ending.size(), ending.size(), ending) == 0) {
            word.resize(word.size() - ending.size());
            break;
        }
    }
    size_t n = word.size();
    if (n > 3 && word[n - 1] == word[n - 2]) word.pop_back();  // "popped" -> "popp" -> "pop"

    // Different words that mean the same thing in our notes
    static const unordered_map<string, string> sameMeaning = {
        {"remov", "delet"}, {"pop", "delet"}, {"add", "insert"}, {"push", "insert"},
        {"item", "element"}, {"link", "point"}, {"connect", "point"}, {"quick", "fast"}};
    auto it = sameMeaning.find(word);
    return it == sameMeaning.end() ? word : it->second;
}

// The important words of a text: root -> the word as it was written
inline unordered_map<string, string> keyWords(const string& text) {
    static const unordered_set<string> weakWords = {
        "each", "every", "any", "one", "all", "some", "other", "another", "than", "then",
        "into", "also", "very", "called", "makes", "takes", "becomes", "rule", "follows",
        "store", "stores", "stored", "keep", "keeps", "hold", "holds", "save", "saved",
        "contain", "contains", "happens", "fixes", "problem", "performing"};
    vector<string> words = tokenize(text);
    int firsts = (int)count(words.begin(), words.end(), "first");
    int lasts = (int)count(words.begin(), words.end(), "last");

    // "last in, first out" and "first in, first out" share words but mean opposite things,
    // so each one counts as a single idea.
    unordered_map<string, string> roots;
    if ((firsts > 0 && lasts > 0) || count(words.begin(), words.end(), "lifo"))
        roots["lifo"] = "last in first out";
    else if (firsts > 1 || lasts > 1 || count(words.begin(), words.end(), "fifo"))
        roots["fifo"] = "first in first out";
    bool hasOrder = !roots.empty();

    for (const string& word : words) {
        if (word == "lifo" || word == "fifo") continue;
        if (hasOrder && (word == "first" || word == "last" || word == "out")) continue;
        if (!isStopWord(word) && !weakWords.count(word)) roots.insert({wordRoot(word), word});
    }
    return roots;
}

// Compares the student's answer with the sentence from the notes.
// Mentioning 60% of the important words is enough for full marks.
inline ShortResult evaluateAnswer(const string& subject, const string& fromNotes, const string& reply) {
    unordered_map<string, string> wanted = keyWords(fromNotes), given = keyWords(reply);
    for (auto& entry : keyWords(subject)) wanted.erase(entry.first);  // repeating the question earns nothing

    ShortResult result;
    int found = 0;
    for (auto& entry : wanted) {
        if (given.count(entry.first)) found++;
        else result.missing.push_back(entry.second);
    }
    sort(result.missing.begin(), result.missing.end());
    if (!wanted.empty()) result.percent = min(100, (int)(100 * found / (0.6 * wanted.size()) + 0.5));
    return result;
}