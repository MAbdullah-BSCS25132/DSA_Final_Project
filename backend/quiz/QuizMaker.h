#pragma once
#include <algorithm>
#include <cctype>
#include <random>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>
#include "rag/Chunker.h"
#include "rag/SearchIndex.h"
using namespace std;

struct QuizItem {
    int chunkId;
    string topic;
    string text;             // "_____ follows the last in, first out rule."
    vector<string> options;  // 4 choices
    int correct;             // position of the right choice
};

// Keeps only complete sentences: they start with a capital and end with . ? or !
inline vector<string> splitSentences(const string& text) {
    vector<string> sentences;
    string current;
    for (size_t i = 0; i < text.size(); i++) {
        if (current.empty() && text[i] == ' ') continue;
        current += text[i];
        bool atEnd = i + 1 == text.size() || text[i + 1] == ' ';
        if (atEnd && (text[i] == '.' || text[i] == '?' || text[i] == '!')) {
            if (isupper((unsigned char)current[0])) sentences.push_back(current);
            current.clear();
        }
    }
    return sentences;
}
struct ShortQuestion {
    int chunkId;
    string topic;
    string subject;    // "stack"
    string fromNotes;  // "Stack follows the last in, first out rule."
};

class QuizMaker {
    struct Item {
        int chunkId;
        string topic, text, answer;
        string about;  // the sentence plus the subject of its paragraph, used to match a topic
    };
    vector<Item> definitions;  // the blank is what the sentence is about
    vector<Item> keywords;     // the blank is the longest word, used if definitions run out
    mt19937 rng{random_device{}()};

    static string lower(string s) {
        for (char& c : s) c = (char)tolower((unsigned char)c);
        return s;
    }

    // "insertion" and "inserting", or "array" and "dynamic array", would be confusing together.
    static bool tooSimilar(const string& a, const string& b) {
        string x = lower(a), y = lower(b);
        if (x.substr(0, 5) == y.substr(0, 5) && (x + y).find(' ') == string::npos) return true;
        return x.find(y) != string::npos || y.find(x) != string::npos;
    }

    // "A linked list stores each element..." -> answer "linked list"
    static bool makeDefinition(const string& sentence, Item& item) {
        vector<string> words;
        istringstream in(sentence);
        string w;
        while (in >> w) words.push_back(w);

        size_t start = (words[0] == "A" || words[0] == "An") ? 1 : 0;
        string answer;
        for (size_t i = start; i < words.size() && i <= start + 3; i++) {
            const string& word = words[i];
            bool isVerb = i > start && (word == "is" ||
                (word.size() > 3 && word.back() == 's' && word[word.size() - 2] != 's'));
            if (isVerb) {
                if (words.size() - i < 5) return false;  // too short to be a fair question
                if (start == 0 && islower((unsigned char)answer[1]))
                    answer[0] = (char)tolower((unsigned char)answer[0]);
                item.answer = answer;
                item.text = "_____";
                for (size_t j = i; j < words.size(); j++) item.text += " " + words[j];
                return true;
            }
            if (isStopWord(lower(word)) || !isalnum((unsigned char)word.back())) return false;
            if (!answer.empty()) answer += ' ';
            answer += word;
        }
        return false;
    }

    static bool shareWord(const string& a, const string& b) {
        vector<string> x = tokenize(a), y = tokenize(b);
        for (const string& word : x)
            if (find(y.begin(), y.end(), word) != y.end()) return true;
        return false;
    }

    // True if text mentions the topic. "linkedlist", "Linked Lists" and "linked list" all match.
    static bool mentions(const string& text, const string& topic) {
        string wanted;
        for (const string& word : tokenize(topic)) wanted += word;
        if (wanted.size() > 3 && wanted.back() == 's') wanted.pop_back();

        vector<string> words = tokenize(text);
        for (size_t i = 0; i < words.size(); i++) {
            string joined;
            for (size_t j = i; j < words.size() && joined.size() < wanted.size(); j++) joined += words[j];
            if (joined.compare(0, wanted.size(), wanted) == 0) return true;
        }
        return false;
    }

    static bool matches(const Item& item, const vector<string>& topics) {
        if (topics.empty()) return true;
        for (const string& topic : topics)
            if (mentions(item.about, topic)) return true;
        return false;
    }

    static bool makeKeyword(const string& sentence, Item& item) {
        string best;
        for (const string& word : tokenize(sentence))
            if (word.size() >= 5 && word != "however" && !isStopWord(word) && word.size() > best.size())
                best = word;
        size_t pos = best.empty() ? string::npos : lower(sentence).find(best);
        if (pos == string::npos) return false;
        item.answer = best;
        item.text = sentence.substr(0, pos) + "_____" + sentence.substr(pos + best.size());
        return true;
    }

    void addQuestions(vector<QuizItem>& quiz, vector<Item> items,
                      const vector<string>& topics, size_t count) {
        vector<string> answers;
        for (const Item& item : items) answers.push_back(item.answer);
        shuffle(items.begin(), items.end(), rng);

        for (const Item& item : items) {
            if (quiz.size() >= count) return;
            if (!matches(item, topics)) continue;
            vector<string> options = {item.answer};
            shuffle(answers.begin(), answers.end(), rng);
            for (const string& other : answers) {
                if (options.size() == 4) break;
                bool ok = !tooSimilar(item.text, other);  // do not offer a word shown in the question
                for (const string& chosen : options) ok = ok && !tooSimilar(chosen, other);
                if (ok) options.push_back(other);
            }
            if (options.size() < 4) continue;

            shuffle(options.begin(), options.end(), rng);
            int correct = (int)(find(options.begin(), options.end(), item.answer) - options.begin());
            quiz.push_back({item.chunkId, item.topic, item.text, options, correct});
        }
    }

public:
    explicit QuizMaker(const vector<Chunk>& chunks) {
        unordered_set<string> seen;  // chunks overlap, so skip repeated sentences
        string subject;              // what the current paragraph is about
        for (size_t id = 0; id < chunks.size(); id++) {
            if (id > 0 && chunks[id].title != chunks[id - 1].title) subject.clear();
            for (const string& sentence : splitSentences(chunks[id].text)) {
                if (!seen.insert(sentence).second) continue;
                Item item{(int)id, chunks[id].title, "", "", ""};
                bool isDefinition = makeDefinition(sentence, item);
                if (isDefinition && (sentence.rfind("A ", 0) == 0 || sentence.rfind("An ", 0) == 0)) {
                    // "hash function" continues "hash table", but "stack" starts something new
                    if (shareWord(subject, item.answer)) subject += ". " + item.answer;
                    else subject = item.answer;
                }
                item.about = sentence + " " + subject;
                if (!subject.empty())
                     item.topic = subject.substr(0, subject.find(". "));
                if (isDefinition)
                     definitions.push_back(item);
                else if (makeKeyword(sentence, item)) keywords.push_back(item);
            }
        }
    }
        // Every (chunkId, topic) that has a question.
       
    vector<pair<string, string>> topicSentences() const {
        vector<pair<string, string>> list;
        for (const Item& item : definitions) list.push_back({item.topic, item.about});
        for (const Item& item : keywords) list.push_back({item.topic, item.about});
        return list;
    }

    vector<pair<int, string>> topicList() const {
        vector<pair<int, string>> list;
        for (const Item& item : definitions) list.push_back({item.chunkId, item.topic});
        for (const Item& item : keywords) list.push_back({item.chunkId, item.topic});
        return list;
    }
       // No topics means a quiz on everything. May return fewer than count questions.
    // Up to 60% of the questions come from weak topics, or all of them if onlyWeak.
    vector<QuizItem> makeQuiz(int count = 5, const vector<string>& topics = {},
                            const vector<string>& weak = {}, bool onlyWeak = false) {
        vector<Item> candidates = definitions;
        candidates.insert(candidates.end(), keywords.begin(), keywords.end());

        vector<QuizItem> all;
        addQuestions(all, candidates, topics, candidates.size());

        return favourWeak(all, (size_t)count, weak, onlyWeak);
    }

    // Questions the student answers in their own words.
    vector<ShortQuestion> makeShortQuestions(int count = 5, const vector<string>& topics = {},
                                             const vector<string>& weak = {}, bool onlyWeak = false) {
        vector<Item> items = definitions;
        shuffle(items.begin(), items.end(), rng);
        vector<ShortQuestion> all;
        unordered_set<string> asked;
        for (const Item& item : items) {
            if (!matches(item, topics) || !asked.insert(lower(item.answer)).second) continue;
            string sentence = item.answer + item.text.substr(5);  // put the answer back in the blank
            sentence[0] = (char)toupper((unsigned char)sentence[0]);
            all.push_back({item.chunkId, item.topic, item.answer, sentence});
        }
        return favourWeak(all, (size_t)count, weak, onlyWeak);
    }

private:
    template <class Q>
    static vector<Q> favourWeak(const vector<Q>& all, size_t total, const vector<string>& weak, bool onlyWeak) {
        size_t weakLimit = onlyWeak ? total : (total * 3 + 4) / 5;
        vector<Q> quiz, others;
        for (const Q& q : all) {
            bool isWeak = find(weak.begin(), weak.end(), q.topic) != weak.end();
            if (isWeak && quiz.size() < weakLimit) quiz.push_back(q);
            else others.push_back(q);
        }
        if (!onlyWeak)
            for (size_t i = 0; i < others.size() && quiz.size() < total; i++) quiz.push_back(others[i]);
        return quiz;
    }
};