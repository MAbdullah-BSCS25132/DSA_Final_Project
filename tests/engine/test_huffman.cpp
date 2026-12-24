#include <fstream>
#include <iostream>
#include <sstream>
#include "storage/Huffman.h"

bool sameAfter(const string& text) {
    string back;
    return Huffman::decompress(Huffman::compress(text), back) && back == text;
}

int main() {
    ifstream in("data/text.txt");
    stringstream buffer;
    buffer << in.rdbuf();
    string notes = buffer.str();

    string allBytes;
    for (int i = 0; i < 256; i++) allBytes += string(i + 1, (char)i);

    bool ok = !notes.empty() && sameAfter(notes) && sameAfter("") && sameAfter("a") &&
              sameAfter("aaaaaaaa") && sameAfter("ab") && sameAfter(allBytes);

    string small = Huffman::compress(notes), back;
    ok = ok && !Huffman::decompress(small.substr(0, small.size() / 2), back);  // damaged file

    cout << "Before: " << notes.size() << " bytes, after: " << small.size() << " bytes ("
         << 100 - 100 * small.size() / max<size_t>(1, notes.size()) << "% smaller)\n";
    cout << (ok ? "Huffman OK\n" : "Huffman FAILED\n");
    return ok ? 0 : 1;
}