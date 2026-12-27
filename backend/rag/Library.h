#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "rag/Chunker.h"
#include "storage/Storage.h"
using namespace std;

// All the student's notes, kept as chunks in one binary file.
class Library {
    vector<Chunk> chunks;
    string path;

    static string lower(string s) {
        for (char& c : s) c = (char)tolower((unsigned char)c);
        return s;
    }

    // Removes spaces and quotes around a path, and turns ~ into the home folder.
    static string cleanPath(string s) {
        const string extra = " \t\r'\"";
        size_t start = s.find_first_not_of(extra);
        if (start == string::npos) return "";
        s = s.substr(start, s.find_last_not_of(extra) - start + 1);
        const char* home = getenv("HOME");
        if (home && s.rfind("~/", 0) == 0) s = home + s.substr(1);
        return s;
    }

    static vector<Chunk> without(const vector<Chunk>& list, const string& title) {
        vector<Chunk> kept;
        for (const Chunk& c : list)
            if (lower(c.title) != lower(title)) kept.push_back(c);
        return kept;
    }

    // Changes the notes only if they were saved.
    bool replaceWith(const vector<Chunk>& updated) {
        if (!saveChunks(path, updated)) {
            cout << "Could not save your notes.\n";
            return false;
        }
        chunks = updated;
        return true;
    }

public:
    explicit Library(const string& filePath) : path(filePath) { loadChunks(path, chunks); }

    const vector<Chunk>& all() const { return chunks; }

    // "data/os.txt" is saved under the name "os". Adding it again updates it.
    bool add(const string& typedPath) {
        string file = cleanPath(typedPath);
        string name = file.substr(file.find_last_of('/') + 1);
        size_t dot = name.find_last_of('.');
        string type = dot == string::npos ? "" : lower(name.substr(dot));
        if (type != ".txt" && type != ".md") {
            cout << "Only .txt and .md files can be added.\n";
            return false;
        }

        ifstream in(file, ios::binary);
        if (!in) {
            cout << "Could not open " << file << "\n";
            return false;
        }
        stringstream buffer;
        buffer << in.rdbuf();
        string text = buffer.str();
        if (text.find('\0') != string::npos) {
            cout << "This is not a plain text file.\n";
            return false;
        }

        string title = name.substr(0, dot);
        vector<Chunk> added = chunkText(title, text);
        if (added.empty()) {
            cout << "This file is empty.\n";
            return false;
        }

        vector<Chunk> updated = without(chunks, title);
        for (const Chunk& c : updated) {
            if (c.text == added[0].text) {
                cout << "You already have these notes as \"" << c.title << "\".\n";
                return false;
            }
        }
        bool isUpdate = updated.size() < chunks.size();
        updated.insert(updated.end(), added.begin(), added.end());
        if (!replaceWith(updated)) return false;
        cout << (isUpdate ? "Updated \"" : "Added \"") << title << "\" (" << added.size() << " chunks).\n";
        return true;
    }

    bool remove(const string& typedTitle) {
        string title = cleanPath(typedTitle);
        vector<Chunk> updated = without(chunks, title);
        if (updated.size() == chunks.size()) {
            cout << "You have no notes called \"" << title << "\".\n";
            return false;
        }
        if (!replaceWith(updated)) return false;
        cout << "Removed \"" << title << "\".\n";
        return true;
    }

    void print() const {
        if (chunks.empty()) {
            cout << "You have no notes yet. Add some, for example: add data/text.txt\n";
            return;
        }
        map<string, int> counts;  // sorted by title
        for (const Chunk& c : chunks) counts[c.title]++;
        cout << "Your notes:\n";
        for (auto& entry : counts)
            cout << "  " << entry.first << " (" << entry.second << " chunks)\n";
    }
};