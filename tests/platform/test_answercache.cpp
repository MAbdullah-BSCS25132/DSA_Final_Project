#include <string>
#include "check.h"
#include "core/AnswerCache.h"

static Answer makeAnswer(const std::string& text, bool usedModel) {
    Answer a;
    a.text = text;
    a.usedModel = usedModel;
    Source s{};
    s.docId = 7; s.chunkId = 3; s.topicId = 2; s.score = 0.5f;
    s.topicPath = "Trees > AVL";
    a.sources.push_back(s);
    return a;
}

void test_answercache() {
    {
        AnswerCache c(3);
        Answer out;
        c.put(1, "A", makeAnswer("a", true));
        c.put(1, "B", makeAnswer("b", true));
        c.put(1, "C", makeAnswer("c", true));
        CHECK(c.size() == 3);
        CHECK(c.get(1, "A", out) && out.text == "a");
        c.put(1, "D", makeAnswer("d", true));
        CHECK(c.size() == 3);
        CHECK(!c.get(1, "B", out));
        CHECK(c.get(1, "C", out) && out.text == "c");
        CHECK(c.get(1, "A", out) && out.text == "a");
        CHECK(c.get(1, "D", out) && out.text == "d");
    }
    {
        AnswerCache c(10);
        Answer out;
        c.put(1, "What is AVL?", makeAnswer("rotations", false));
        CHECK(c.get(1, "  what is   avl ? ", out));
        CHECK(out.text == "rotations" && !out.usedModel);
        CHECK(out.sources.size() == 1 && out.sources[0].topicPath == "Trees > AVL" && out.sources[0].docId == 7);
        CHECK(!c.get(2, "what is avl", out));
        CHECK(!c.get(1, "what is a heap", out));
        c.put(1, "what is avl", makeAnswer("new text", true));
        CHECK(c.size() == 1);
        CHECK(c.get(1, "WHAT IS AVL", out) && out.text == "new text" && out.usedModel);
        CHECK(AnswerCache::normalize("   ") == "");
        c.put(1, "  ?? ", makeAnswer("x", true));
        CHECK(c.size() == 1);
        CHECK(!c.get(1, "?", out));
    }
    {
        AnswerCache c(10);
        Answer out;
        c.put(1, "q one", makeAnswer("1", true));
        c.put(2, "q one", makeAnswer("2", true));
        c.put(1, "q two", makeAnswer("3", true));
        c.clearRoom(1);
        CHECK(c.size() == 1);
        CHECK(!c.get(1, "q one", out) && !c.get(1, "q two", out));
        CHECK(c.get(2, "q one", out) && out.text == "2");
        c.put(1, "q one", makeAnswer("again", true));
        CHECK(c.get(1, "q one", out) && out.text == "again");
    }
    {
        AnswerCache c(0);
        Answer out;
        c.put(1, "q", makeAnswer("x", true));
        CHECK(c.size() == 0);
        CHECK(!c.get(1, "q", out));
    }
}
