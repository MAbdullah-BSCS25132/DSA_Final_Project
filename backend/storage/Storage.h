#pragma once
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "rag/Chunker.h"
using namespace std;

// A string is stored as its length (4 bytes) followed by its characters.
inline void writeString(ofstream& out, const string& s) {
    uint32_t len = (uint32_t)s.size();
    out.write((const char*)&len, sizeof(len));
    out.write(s.data(), len);
}

inline bool readString(ifstream& in, string& s) {
    uint32_t len = 0;
    if (!in.read((char*)&len, sizeof(len))) return false;
    s.resize(len);
    return (bool)in.read(&s[0], len);
}

// text.txt -> text.bin
inline bool textToBinary(const string& txtPath, const string& binPath) {
    ifstream in(txtPath);
    if (!in) return false;
    stringstream buffer;
    buffer << in.rdbuf();

    ofstream out(binPath, ios::binary);
    if (!out) return false;
    writeString(out, buffer.str());
    out.close();
    return !out.fail();
}

// text.bin -> string
inline bool readTextBinary(const string& binPath, string& text) {
    ifstream in(binPath, ios::binary);
    return in && readString(in, text);
}

// chunks -> chunks.bin (number of chunks, then title and text of each)
inline bool saveChunks(const string& path, const vector<Chunk>& chunks) {
    ofstream out(path, ios::binary);
    if (!out) return false;
    uint32_t count = (uint32_t)chunks.size();
    out.write((const char*)&count, sizeof(count));
    for (const Chunk& c : chunks) {
        writeString(out, c.title);
        writeString(out, c.text);
    }
    out.close();
    return !out.fail();
}

// chunks.bin -> chunks
inline bool loadChunks(const string& path, vector<Chunk>& chunks) {
    chunks.clear();
    ifstream in(path, ios::binary);
    uint32_t count = 0;
    if (!in.read((char*)&count, sizeof(count))) return false;
    for (uint32_t i = 0; i < count; i++) {
        Chunk c;
        if (!readString(in, c.title) || !readString(in, c.text)) return false;
        chunks.push_back(c);
    }
    return true;
}