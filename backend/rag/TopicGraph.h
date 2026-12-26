#pragma once
#include <algorithm>
#include <iostream>
#include <queue>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include "quiz/ShortAnswer.h"
#include "rag/Chunker.h"
#include "rag/SearchIndex.h"
using namespace std;

// Each topic is a vertex. Two topics are connected if the notes on one mention the other.
class TopicGraph {
    vector<string> names;           // vertex -> topic name
    vector<vector<int>> neighbours;  // adjacency list
    vector<string> notesOf;         // vertex -> title of its notes

    static vector<string> roots(const string& text) {
        vector<string> list;
        for (const string& word : tokenize(text)) list.push_back(wordRoot(word));
        return list;
    }

    // True if the words of topic appear next to each other in text.
    static bool mentions(const vector<string>& text, const vector<string>& topic) {
        return !topic.empty() && search(text.begin(), text.end(), topic.begin(), topic.end()) != text.end();
    }

    // Visits the graph level by level from start. parent[v] is the vertex we came from.
    void breadthFirst(int start, vector<int>& distance, vector<int>& parent) const {
        distance.assign(names.size(), -1);  // -1 = not visited
        parent.assign(names.size(), -1);
        queue<int> waiting;
        distance[start] = 0;
        waiting.push(start);
        while (!waiting.empty()) {
            int v = waiting.front();
            waiting.pop();
            for (int next : neighbours[v]) {
                if (distance[next] != -1) continue;
                distance[next] = distance[v] + 1;
                parent[next] = v;
                waiting.push(next);
            }
        }
    }

public:
    // notes = every (topic, sentence), places = every (chunkId, topic)
    void build(const vector<pair<string, string>>& notes, const vector<pair<int, string>>& places,
               const vector<Chunk>& chunks) {
        names.clear();
        neighbours.clear();
        unordered_map<string, int> vertexOf;
        vector<vector<vector<string>>> sentences;  // the sentences of each vertex, as word roots
        for (auto& note : notes) {
            if (vertexOf.insert({note.first, (int)names.size()}).second) {
                names.push_back(note.first);
                sentences.push_back({});
            }
            sentences[vertexOf[note.first]].push_back(roots(note.second));
        }

        notesOf.assign(names.size(), "");
        for (auto& place : places) notesOf[vertexOf[place.second]] = chunks[place.first].title;

        neighbours.resize(names.size());
        vector<vector<string>> nameRoots;
        for (const string& name : names) nameRoots.push_back(roots(name));
        auto talksAbout = [&](size_t a, size_t b) {
            for (const vector<string>& sentence : sentences[a])
                if (mentions(sentence, nameRoots[b])) return true;
            return false;
        };
        for (size_t a = 0; a < names.size(); a++) {
            for (size_t b = a + 1; b < names.size(); b++) {
                if (!talksAbout(a, b) && !talksAbout(b, a)) continue;
                neighbours[a].push_back((int)b);
                neighbours[b].push_back((int)a);
            }
        }
    }

    // Returns -1 if there is no such topic. "linkedlist" and "Linked Lists" both find "linked list",
    // and first letters work too: "os" finds "operating system".
    int find(const string& topic) const {
        auto join = [](const string& text) {
            string all;
            for (const string& word : tokenize(text)) all += word;
            return wordRoot(all);
        };
        for (size_t v = 0; v < names.size(); v++)
            if (join(names[v]) == join(topic)) return (int)v;

        for (size_t v = 0; v < names.size(); v++) {
            string letters;
            for (const string& word : tokenize(names[v])) letters += word[0];
            if (letters.size() > 1 && tokenize(topic) == vector<string>{letters}) return (int)v;
        }
        return -1;
    }
     // Steps from the nearest of the given topics to every topic within maxDistance steps.
    unordered_map<string, int> nearby(const set<string>& topics, int maxDistance = 2) const {
        unordered_map<string, int> steps;
        vector<int> distance, parent;
        for (size_t start = 0; start < names.size(); start++) {
            if (topics.count(names[start]) == 0) continue;
            breadthFirst((int)start, distance, parent);
            for (size_t v = 0; v < names.size(); v++) {
                if (distance[v] == -1 || distance[v] > maxDistance) continue;
                auto it = steps.insert({names[v], distance[v]}).first;
                it->second = min(it->second, distance[v]);
            }
        }
        return steps;
    }

    // Topics connected to this one, up to maxDistance steps away, closest first.
    void printRelated(const string& topic, int maxDistance = 2) const {
        int start = find(topic);
        if (start == -1) {
            cout << "\"" << topic << "\" is not a topic in your notes.\n";
            return;
        }
        vector<int> distance, parent;
        breadthFirst(start, distance, parent);
        bool any = false;
        for (int d = 1; d <= maxDistance; d++) {
            bool first = true;
            for (size_t v = 0; v < names.size(); v++) {
                if (distance[v] != d) continue;
                if (first) cout << (d == 1 ? "Directly related: " : "One step further: ");
                else cout << ", ";
                cout << names[v];
                first = false;
                any = true;
            }
            if (!first) cout << "\n";
        }
        if (any) return;

        cout << "No topic is directly connected to \"" << names[start] << "\".\n";
        bool first = true;
        for (size_t v = 0; v < names.size(); v++) {
            if ((int)v == start || notesOf[v] != notesOf[start]) continue;
            cout << (first ? "Other topics in the same notes: " : ", ") << names[v];
            first = false;
        }
        if (!first) cout << "\n";
    }

    // Shortest way from one topic to another.
    void printPath(const string& from, const string& to) const {
        int start = find(from), end = find(to);
        if (start == -1 || end == -1) {
            cout << "\"" << (start == -1 ? from : to) << "\" is not a topic in your notes.\n";
            return;
        }
        vector<int> distance, parent;
        breadthFirst(start, distance, parent);
        if (distance[end] == -1) {
            cout << "Your notes do not connect these topics.\n";
            return;
        }
        vector<int> path;
        for (int v = end; v != -1; v = parent[v]) path.push_back(v);
        reverse(path.begin(), path.end());
        for (size_t i = 0; i < path.size(); i++) cout << (i == 0 ? "" : " -> ") << names[path[i]];
        cout << "\n";
    }

    void print() const {
        if (names.empty()) cout << "You have no topics yet.\n";
        for (size_t v = 0; v < names.size(); v++) {
            cout << "  " << names[v] << " -- ";
            for (size_t i = 0; i < neighbours[v].size(); i++)
                cout << (i == 0 ? "" : ", ") << names[neighbours[v][i]];
            cout << (neighbours[v].empty() ? "(none)\n" : "\n");
        }
    }
};