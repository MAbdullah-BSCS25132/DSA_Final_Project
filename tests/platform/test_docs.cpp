#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include "check.h"
#include "core/Docs.h"

namespace {

class FakeEngine : public IKnowledgeEngine {
public:
    std::map<uint32_t, bool> active;
    std::set<std::string> titles;
    uint32_t nextChunk = 0;

    bool open(const std::string&) override { return true; }
    void applyConfig(const EngineConfig&) override {}
    IngestResult ingest(uint32_t, uint32_t docId, const std::string& title, const std::string& text) override {
        IngestResult r{};
        if (text.find('\0') != std::string::npos) { r.status = IngestStatus::NOT_TEXT; return r; }
        bool blank = true;
        for (char c : text) if (!std::isspace(static_cast<unsigned char>(c))) blank = false;
        if (blank) { r.status = IngestStatus::EMPTY; return r; }
        if (!titles.insert(title).second) { r.status = IngestStatus::DUPLICATE; return r; }
        uint32_t paras = 1;
        for (size_t p = text.find("\n\n"); p != std::string::npos; p = text.find("\n\n", p + 2)) ++paras;
        r.status = IngestStatus::OK;
        r.firstChunk = nextChunk;
        r.chunkCount = paras;
        nextChunk += paras;
        active[docId] = true;
        return r;
    }
    void setDocActive(uint32_t docId, bool a) override { active[docId] = a; }
    void recordResults(uint32_t, uint32_t, const Vec<AnswerResult>&, int64_t) override {}
    void reembedAll() override {}
    std::string chunkText(uint32_t) override { return std::string(); }
    Vec<Source> related(uint32_t, int) override { return Vec<Source>(); }
    Vec<TopicInfo> topics(uint32_t) override { return Vec<TopicInfo>(); }
    Vec<TopicMastery> mastery(uint32_t, uint32_t) override { return Vec<TopicMastery>(); }
    Vec<uint32_t> pickQuizTopics(uint32_t, uint32_t, int) override { return Vec<uint32_t>(); }
    Answer ask(uint32_t, const std::string&) override { return Answer(); }
    Vec<Question> buildQuiz(uint32_t, const Vec<uint32_t>&, int) override { return Vec<Question>(); }
};

long long fileSize(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    return static_cast<long long>(in.tellg());
}

}  // namespace

void test_docs() {
    const char* dp = "srag_test_docs.bin";
    const char* cp = "srag_test_dcfg.bin";
    const char* rp = "srag_test_drooms.bin";
    const char* mp = "srag_test_dmembers.bin";
    std::remove(dp); std::remove(cp); std::remove(rp); std::remove(mp);

    FakeEngine eng;
    Config cfg;
    RoomService rooms;
    DocService docs;
    CHECK(cfg.open(cp));
    CHECK(rooms.open(rp, mp));
    uint32_t room = 0;
    std::string code;
    CHECK(rooms.createRoom("DSA Section A", 1, 10, room, code) == RoomStatus::OK);
    CHECK(rooms.join(room, 2, code, 11) == RoomStatus::OK);
    docs.init(&eng, &rooms, &cfg);
    CHECK(docs.open(dp));

    DocInfo d;
    const std::string avl = "AVL trees balance.\n\nRotations fix imbalance.\n\nHeight stays log n.\n";

    CHECK(docs.upload(99, 1, "x.md", avl, 100, d) == DocStatus::NO_ROOM);
    CHECK(docs.upload(room, 3, "x.md", avl, 100, d) == DocStatus::NOT_MEMBER);
    CHECK(docs.upload(room, 1, "notes.pdf", avl, 100, d) == DocStatus::BAD_TYPE);
    CHECK(docs.upload(room, 1, ".md", avl, 100, d) == DocStatus::BAD_TYPE);
    CHECK(docs.upload(room, 1, "", avl, 100, d) == DocStatus::BAD_TITLE);
    CHECK(docs.upload(room, 1, "a/b.md", avl, 100, d) == DocStatus::BAD_TITLE);
    CHECK(docs.upload(room, 1, std::string(70, 'a') + ".md", avl, 100, d) == DocStatus::BAD_TITLE);

    CHECK(cfg.setInt("max_upload_kb", 1));
    CHECK(docs.upload(room, 1, "big.md", std::string(2000, 'x'), 100, d) == DocStatus::TOO_BIG);
    CHECK(cfg.setInt("max_upload_kb", 512));

    CHECK(rooms.setLocked(room, 1, true) == RoomStatus::OK);
    CHECK(docs.upload(room, 1, "x.md", avl, 100, d) == DocStatus::LOCKED);
    CHECK(rooms.setLocked(room, 1, false) == RoomStatus::OK);
    CHECK(cfg.setInt("read_only_lock", 1));
    CHECK(docs.upload(room, 1, "x.md", avl, 100, d) == DocStatus::LOCKED);
    CHECK(cfg.setInt("read_only_lock", 0));
    CHECK(docs.list(room, DocSort::NAME).size() == 0);
    CHECK(fileSize(dp) == 16);

    CHECK(docs.upload(room, 1, "avl.md", avl, 100, d) == DocStatus::OK);
    CHECK(d.docId == 1 && d.chunkCount == 3 && d.title == "avl.md" && d.sizeBytes == avl.size());
    CHECK(d.firstChunk == 0 && d.ownerId == 1 && d.roomId == room);
    CHECK(eng.active[1]);

    CHECK(docs.upload(room, 1, "avl.md", avl, 101, d) == DocStatus::DUPLICATE);
    CHECK(docs.upload(room, 1, "blank.md", "  \n\n ", 101, d) == DocStatus::EMPTY);
    CHECK(docs.upload(room, 1, "bin.md", std::string("ab\0cd", 5), 101, d) == DocStatus::NOT_TEXT);

    CHECK(docs.upload(room, 2, "alpha.txt", std::string(500, 'a'), 200, d) == DocStatus::OK);
    CHECK(d.docId == 2);
    CHECK(docs.upload(room, 2, "zeta.md", "z para", 300, d) == DocStatus::OK);
    CHECK(d.docId == 3 && d.firstChunk == 4);

    Vec<DocInfo> byName = docs.list(room, DocSort::NAME);
    CHECK(byName.size() == 3);
    CHECK(byName[0].title == "alpha.txt" && byName[1].title == "avl.md" && byName[2].title == "zeta.md");
    Vec<DocInfo> byDate = docs.list(room, DocSort::DATE);
    CHECK(byDate[0].title == "zeta.md" && byDate[1].title == "alpha.txt" && byDate[2].title == "avl.md");
    Vec<DocInfo> bySize = docs.list(room, DocSort::SIZE);
    CHECK(bySize[0].title == "alpha.txt" && bySize[1].title == "avl.md" && bySize[2].title == "zeta.md");
    CHECK(docs.list(room + 1, DocSort::NAME).size() == 0);
    CHECK(docs.findByChunk(0, d) && d.title == "avl.md");
    CHECK(docs.findByChunk(2, d) && d.title == "avl.md");
    CHECK(docs.findByChunk(3, d) && d.title == "alpha.txt");
    CHECK(docs.findByChunk(4, d) && d.title == "zeta.md");
    CHECK(!docs.findByChunk(5, d));

    CHECK(docs.remove(1, 2, false, 400) == DocStatus::NOT_ALLOWED);
    CHECK(docs.remove(99, 2, false, 400) == DocStatus::NOT_FOUND);
    CHECK(docs.remove(2, 2, false, 400) == DocStatus::OK);
    CHECK(!eng.active[2]);
    CHECK(docs.remove(2, 2, false, 401) == DocStatus::NOT_FOUND);
    CHECK(docs.list(room, DocSort::NAME).size() == 2);
    CHECK(docs.remove(3, 1, false, 401) == DocStatus::OK);
    CHECK(!eng.active[3]);
    CHECK(!docs.getDoc(2, d));
    CHECK(!docs.findByChunk(3, d));

    CHECK(docs.undoDelete(2, d) == DocStatus::OK);
    CHECK(d.title == "zeta.md" && eng.active[3]);
    CHECK(docs.undoDelete(2, d) == DocStatus::OK);
    CHECK(d.title == "alpha.txt" && eng.active[2]);
    CHECK(docs.undoDelete(2, d) == DocStatus::NOTHING_TO_UNDO);
    CHECK(docs.list(room, DocSort::NAME).size() == 3);
    CHECK(docs.getDoc(2, d) && d.title == "alpha.txt");

    CHECK(docs.remove(1, 1, false, 500) == DocStatus::OK);
    CHECK(docs.remove(3, 2, false, 501) == DocStatus::OK);
    CHECK(docs.undoDelete(1, d) == DocStatus::OK);
    CHECK(d.title == "avl.md");
    CHECK(docs.undoDelete(1, d) == DocStatus::NOTHING_TO_UNDO);
    CHECK(docs.undoDelete(2, d) == DocStatus::OK);
    CHECK(d.title == "zeta.md");

    CHECK(docs.remove(2, 9, true, 600) == DocStatus::OK);
    CHECK(docs.undoDelete(2, d) == DocStatus::OK);
    CHECK(docs.remove(2, 2, false, 700) == DocStatus::OK);
    CHECK(fileSize(dp) == 16 + 3 * 120);

    DocService again;
    again.init(&eng, &rooms, &cfg);
    CHECK(again.open(dp));
    Vec<DocInfo> live = again.list(room, DocSort::NAME);
    CHECK(live.size() == 2);
    CHECK(live[0].title == "avl.md" && live[1].title == "zeta.md");
    CHECK(!again.getDoc(2, d));
    CHECK(again.undoDelete(2, d) == DocStatus::OK);
    CHECK(d.title == "alpha.txt");
    CHECK(again.upload(room, 1, "gamma.md", "g para", 800, d) == DocStatus::OK);
    CHECK(d.docId == 4);

    std::remove(dp); std::remove(cp); std::remove(rp); std::remove(mp);
}
