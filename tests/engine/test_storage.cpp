#include <iostream>
#include "storage/Storage.h"

int main() {
    if (!textToBinary("data/text.txt", "data/text.bin")) {
        cout << "Could not read data/text.txt or write data/text.bin\n";
        return 1;
    }

    string text;
    if (!readTextBinary("data/text.bin", text)) {
        cout << "Could not read data/text.bin\n";
        return 1;
    }

    vector<Chunk> chunks = chunkText("Data Structures", text);
    if (!saveChunks("data/chunks.bin", chunks)) {
        cout << "Could not write data/chunks.bin\n";
        return 1;
    }

    vector<Chunk> loaded;
    if (!loadChunks("data/chunks.bin", loaded) || loaded.size() != chunks.size()) {
        cout << "Could not read data/chunks.bin back\n";
        return 1;
    }

    for (size_t i = 0; i < loaded.size(); i++) {
        if (loaded[i].title != chunks[i].title || loaded[i].text != chunks[i].text) {
            cout << "Chunk " << i << " does not match\n";
            return 1;
        }
        cout << "Chunk " << i << ": " << loaded[i].text.substr(0, 60) << "...\n";
    }
    cout << "Storage OK, " << loaded.size() << " chunks\n";
}