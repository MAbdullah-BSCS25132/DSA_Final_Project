#include <cassert>
#include <iostream>
#include "rag/Chunker.h"

int main() {
    string text;
    for (int i = 0; i < 400; i++) text += "w" + to_string(i) + " ";

    auto chunks = chunkText("Notes", text);
    assert(chunks.size() == 3);                    // start at words 0, 170, 340
    assert(chunks[0].title == "Notes");
    assert(chunks[1].text.rfind("w170 ", 0) == 0);

    assert(chunkText("Notes", "just a few words").size() == 1);
    assert(chunkText("Notes", "").empty());
    cout << "Chunker OK\n";
}