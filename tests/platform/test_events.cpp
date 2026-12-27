#include <cstdio>
#include <string>
#include "check.h"
#include "core/Events.h"

void test_events() {
    const char* path = "srag_test_events.bin";
    std::remove(path);

    EventLog log;
    CHECK(log.open(path));
    CHECK(log.size() == 0);

    CHECK(log.append(100, 1, 10, EV_UPLOAD, 5, 0, "notes.md"));
    CHECK(log.append(110, 1, 10, EV_QUESTION, 0, 0, "AVL trees"));
    CHECK(log.append(120, 2, 10, EV_QUIZ, 7, 4, "quiz"));
    CHECK(log.append(130, 1, 20, EV_DELETE, 5, 0, "notes.md"));

    CHECK(log.size() == 4);

    Vec<EventInfo> user = log.forUser(1, 0, 100, 130);
    CHECK(user.size() == 3);
    CHECK(user[0].type == EV_UPLOAD);
    CHECK(user[1].type == EV_QUESTION);
    CHECK(user[2].type == EV_DELETE);

    Vec<EventInfo> room = log.forUser(1, 10, 100, 130);
    CHECK(room.size() == 2);

    uint64_t lastSeq = 0;
    Vec<EventInfo> feed = log.roomSince(10, 0, 0xFFFFFFFFu, 10, lastSeq);
    CHECK(feed.size() == 3);
    CHECK(feed[0].seq == 1 && feed[2].seq == 3);
    CHECK(lastSeq == 4);

    Vec<EventInfo> recent = log.roomSince(10, 0, 0xFFFFFFFFu, 2, lastSeq);
    CHECK(recent.size() == 2);
    CHECK(recent[0].seq == 2 && recent[1].seq == 3);

    EventLog reopened;
    CHECK(reopened.open(path));
    CHECK(reopened.size() == 4);

    std::remove(path);
}
