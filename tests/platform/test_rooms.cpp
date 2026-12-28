#include <cstdio>
#include <fstream>
#include <string>
#include "check.h"
#include "core/Rooms.h"

static long long fileSize(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    return static_cast<long long>(in.tellg());
}

void test_rooms() {
    const char* rp = "srag_test_rooms.bin";
    const char* mp = "srag_test_members.bin";
    std::remove(rp); std::remove(mp);
    uint32_t id = 0;
    std::string code, codeA;
    {
        RoomService s;
        CHECK(s.open(rp, mp));

        // create: unique names (ignoring case), input checks, trimming
        CHECK(s.createRoom("DSA Section A", 1, 100, id, code) == RoomStatus::OK);
        CHECK(id == 1); CHECK(code.size() == 6);
        codeA = code;
        CHECK(s.createRoom("dsa section a", 2, 101, id, code) == RoomStatus::NAME_TAKEN);
        CHECK(s.createRoom("ab", 2, 101, id, code) == RoomStatus::BAD_INPUT);
        CHECK(s.createRoom("bad\tname", 2, 101, id, code) == RoomStatus::BAD_INPUT);
        CHECK(s.createRoom("Valid Name", 0, 101, id, code) == RoomStatus::BAD_INPUT);   // no owner
        CHECK(s.createRoom("  Databases  ", 2, 102, id, code) == RoomStatus::OK); CHECK(id == 2);
        CHECK(s.createRoom("DS Lab", 3, 103, id, code) == RoomStatus::OK); CHECK(id == 3);
        CHECK(s.createRoom("algorithms", 1, 104, id, code) == RoomStatus::OK); CHECK(id == 4);

        // browser: A to Z, name search, prefix search
        Vec<RoomInfo> all = s.list();
        CHECK(all.size() == 4);
        CHECK(all[0].name == "algorithms"); CHECK(all[1].name == "Databases");
        CHECK(all[2].name == "DS Lab");     CHECK(all[3].name == "DSA Section A");
        Vec<RoomInfo> ds = s.list("DS");
        CHECK(ds.size() == 2); CHECK(ds[0].name == "DS Lab"); CHECK(ds[1].name == "DSA Section A");
        CHECK(s.list("x").size() == 0);
        RoomInfo ri;
        CHECK(s.findByName("DATABASES", ri)); CHECK(ri.roomId == 2 && ri.name == "Databases");
        CHECK(!s.findByName("nothing", ri));
        CHECK(s.getRoom(1, ri)); CHECK(ri.ownerId == 1 && ri.memberCount == 1 && !ri.locked);
        CHECK(!s.getRoom(0, ri)); CHECK(!s.getRoom(99, ri));

        // join with the code
        CHECK(s.isMember(1, 1));                                   // owner is a member
        CHECK(s.join(1, 2, "WRONG1", 200) == RoomStatus::BAD_CODE);
        CHECK(!s.isMember(1, 2));
        std::string lowerCode = codeA;
        for (char& c : lowerCode) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        CHECK(s.join(1, 2, lowerCode, 200) == RoomStatus::OK);      // code is case-insensitive
        CHECK(s.join(1, 2, codeA, 201) == RoomStatus::ALREADY_MEMBER);
        CHECK(s.join(1, 3, codeA, 202) == RoomStatus::OK);
        CHECK(s.join(99, 3, codeA, 203) == RoomStatus::NOT_FOUND);
        CHECK(s.getRoom(1, ri)); CHECK(ri.memberCount == 3);
        std::string seen;
        CHECK(s.joinCodeFor(1, 2, seen)); CHECK(seen == codeA);
        CHECK(!s.joinCodeFor(1, 9, seen));                          // not a member

        // lock: owner or admin only
        CHECK(!s.isLocked(1));
        CHECK(s.setLocked(1, 2, true) == RoomStatus::NOT_OWNER);
        CHECK(!s.isLocked(1));
        CHECK(s.setLocked(1, 1, true) == RoomStatus::OK); CHECK(s.isLocked(1));
        CHECK(s.setLocked(1, 2, false, true) == RoomStatus::OK); CHECK(!s.isLocked(1));
        CHECK(s.setLocked(1, 1, true) == RoomStatus::OK);
        CHECK(s.setLocked(99, 1, true) == RoomStatus::NOT_FOUND);

        // rooms of a user, in the order they joined
        Vec<RoomInfo> mine = s.roomsOf(2);
        CHECK(mine.size() == 2); CHECK(mine[0].roomId == 2); CHECK(mine[1].roomId == 1);
        CHECK(s.roomsOf(77).size() == 0);
    }
    CHECK(fileSize(rp) == 16 + 4 * 80);
    CHECK(fileSize(mp) == 16 + 6 * 16);
    {   // restart: everything is rebuilt from the two files
        RoomService s;
        CHECK(s.open(rp, mp));
        CHECK(s.list().size() == 4);
        CHECK(s.list("ds").size() == 2);
        RoomInfo ri;
        CHECK(s.getRoom(1, ri)); CHECK(ri.locked); CHECK(ri.memberCount == 3);
        CHECK(s.isMember(1, 3)); CHECK(!s.isMember(2, 3));
        CHECK(s.join(1, 4, codeA, 300) == RoomStatus::OK);
        CHECK(s.createRoom("Operating Systems", 4, 301, id, code) == RoomStatus::OK); CHECK(id == 5);
        CHECK(s.createRoom("databases", 4, 302, id, code) == RoomStatus::NAME_TAKEN);

        // delete: owner or admin only, and the name becomes free
        CHECK(s.deleteRoom(1, 2) == RoomStatus::NOT_OWNER); CHECK(s.isMember(1, 2));
        CHECK(s.deleteRoom(1, 1) == RoomStatus::OK);
        CHECK(s.deleteRoom(1, 1) == RoomStatus::NOT_FOUND);
        CHECK(s.deleteRoom(3, 1, true) == RoomStatus::OK);          // admin
        CHECK(!s.getRoom(1, ri)); CHECK(!s.isMember(1, 1)); CHECK(!s.isLocked(1));
        CHECK(s.join(1, 9, codeA, 303) == RoomStatus::NOT_FOUND);
        CHECK(s.roomsOf(2).size() == 1); CHECK(s.list("ds").size() == 0);
        CHECK(s.createRoom("DSA Section A", 4, 304, id, code) == RoomStatus::OK); CHECK(id == 6);
    }
    {   // restart: deleted rooms stay deleted
        RoomService s;
        CHECK(s.open(rp, mp));
        RoomInfo ri;
        CHECK(s.list().size() == 4); CHECK(!s.getRoom(1, ri)); CHECK(!s.isMember(1, 2));
        CHECK(s.findByName("dsa section a", ri)); CHECK(ri.roomId == 6 && ri.memberCount == 1);
    }
    std::remove(rp); std::remove(mp);
}
