// Course rooms and members (Person 2): rooms.bin (80-byte records), members.bin (16-byte records).
// The room browser keeps names in a sorted tree (std::map): search by name, list A to Z, prefix search.
// Names are unique ignoring case. All methods lock one mutex (HTTP threads + worker).
#pragma once
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>

#include "ds/HashMap.h"
#include "ds/Vec.h"
#include "storage/BinaryFile.h"

struct RoomRecord {
    uint32_t roomId;
    char     name[48];
    uint32_t ownerId;
    int64_t  createdAt;
    char     joinCode[8];
    uint8_t  locked;
    uint8_t  deleted;      // was padding, so rooms saved before this are 0 = not deleted
    uint8_t  pad[6];
};
static_assert(sizeof(RoomRecord) == 80, "rooms.bin record must be 80 bytes");

struct MemberRecord {
    uint32_t roomId;
    uint32_t userId;
    int64_t  joinedAt;
};
static_assert(sizeof(MemberRecord) == 16, "members.bin record must be 16 bytes");

struct RoomInfo {                  // what the API shows (never the join code)
    uint32_t roomId = 0;
    std::string name;
    uint32_t ownerId = 0;
    int64_t createdAt = 0;
    bool locked = false;
    uint32_t memberCount = 0;
};

enum class RoomStatus { OK, BAD_INPUT, NAME_TAKEN, NOT_FOUND, BAD_CODE, ALREADY_MEMBER, NOT_OWNER, IO_ERROR };

class RoomService {
public:
    bool open(const std::string& roomsPath, const std::string& membersPath) {
        std::lock_guard<std::mutex> g(m_);
        rooms_.clear(); members_.clear();
        byName_.clear();
        memberKeys_ = HashMap<uint64_t, uint8_t>();
        memberCount_ = HashMap<uint32_t, uint32_t>();
        if (!roomsFile_.open(roomsPath, FileType::Rooms)) return false;
        if (!membersFile_.open(membersPath, FileType::Members)) return false;
        for (uint32_t i = 0; i < roomsFile_.count(); ++i) {
            RoomRecord r{};
            if (!roomsFile_.read(i, r) || r.roomId != i + 1) return false;
            rooms_.push_back(r);
            if (!r.deleted) byName_[lower(nameOf(r))] = r.roomId;
        }
        for (uint32_t i = 0; i < membersFile_.count(); ++i) {
            MemberRecord m{};
            if (!membersFile_.read(i, m) || m.roomId == 0 || m.roomId > rooms_.size()) return false;
            members_.push_back(m);
            indexMember(m);
        }
        return true;
    }

    // name: 3..47 printable characters (spaces at the ends are trimmed). The owner joins automatically.
    RoomStatus createRoom(const std::string& name, uint32_t ownerId, int64_t now,
                          uint32_t& roomId, std::string& joinCode) {
        std::string clean = trim(name);
        if (!validName(clean) || ownerId == 0) return RoomStatus::BAD_INPUT;
        std::lock_guard<std::mutex> g(m_);
        if (!roomsFile_.isOpen() || !membersFile_.isOpen()) return RoomStatus::IO_ERROR;
        std::string low = lower(clean);
        if (byName_.count(low)) return RoomStatus::NAME_TAKEN;

        RoomRecord r{};
        r.roomId = static_cast<uint32_t>(rooms_.size()) + 1;
        std::memcpy(r.name, clean.data(), clean.size());
        r.ownerId = ownerId;
        r.createdAt = now;
        std::string code = makeCode();
        std::memcpy(r.joinCode, code.data(), code.size());
        if (roomsFile_.append(r) == 0xFFFFFFFFu) return RoomStatus::IO_ERROR;
        roomsFile_.flush();
        rooms_.push_back(r);
        byName_[low] = r.roomId;
        if (!addMember(r.roomId, ownerId, now)) return RoomStatus::IO_ERROR;
        roomId = r.roomId;
        joinCode = code;
        return RoomStatus::OK;
    }

    RoomStatus join(uint32_t roomId, uint32_t userId, const std::string& code, int64_t now) {
        std::lock_guard<std::mutex> g(m_);
        if (!exists(roomId) || userId == 0) return RoomStatus::NOT_FOUND;
        if (memberKeys_.find(memberKey(roomId, userId))) return RoomStatus::ALREADY_MEMBER;
        const RoomRecord& r = rooms_[roomId - 1];
        if (upper(code) != std::string(r.joinCode, strnlen(r.joinCode, sizeof r.joinCode)))
            return RoomStatus::BAD_CODE;
        return addMember(roomId, userId, now) ? RoomStatus::OK : RoomStatus::IO_ERROR;
    }

    // Only the owner (or an admin) can lock a room. A locked room refuses uploads (checked by the upload code).
    RoomStatus setLocked(uint32_t roomId, uint32_t userId, bool locked, bool isAdmin = false) {
        std::lock_guard<std::mutex> g(m_);
        if (!exists(roomId)) return RoomStatus::NOT_FOUND;
        RoomRecord& r = rooms_[roomId - 1];
        if (r.ownerId != userId && !isAdmin) return RoomStatus::NOT_OWNER;
        r.locked = locked ? 1 : 0;
        if (!roomsFile_.write(roomId - 1, r)) return RoomStatus::IO_ERROR;
        roomsFile_.flush();
        return RoomStatus::OK;
    }

    // Only the owner (or an admin) can delete a room. The record stays in the file, marked as deleted,
    // because a room's position in the file is its id. Its name can be used again.
    RoomStatus deleteRoom(uint32_t roomId, uint32_t userId, bool isAdmin = false) {
        std::lock_guard<std::mutex> g(m_);
        if (!exists(roomId)) return RoomStatus::NOT_FOUND;
        RoomRecord r = rooms_[roomId - 1];
        if (r.ownerId != userId && !isAdmin) return RoomStatus::NOT_OWNER;
        r.deleted = 1;
        if (!roomsFile_.write(roomId - 1, r)) return RoomStatus::IO_ERROR;
        roomsFile_.flush();
        rooms_[roomId - 1] = r;
        byName_.erase(lower(nameOf(r)));
        return RoomStatus::OK;
    }

    bool isMember(uint32_t roomId, uint32_t userId) {
        std::lock_guard<std::mutex> g(m_);
        return exists(roomId) && memberKeys_.find(memberKey(roomId, userId)) != nullptr;
    }

    bool isLocked(uint32_t roomId) {
        std::lock_guard<std::mutex> g(m_);
        return exists(roomId) && rooms_[roomId - 1].locked;
    }

    bool getRoom(uint32_t roomId, RoomInfo& out) {
        std::lock_guard<std::mutex> g(m_);
        if (!exists(roomId)) return false;
        out = info(roomId);
        return true;
    }

    bool findByName(const std::string& name, RoomInfo& out) {
        std::lock_guard<std::mutex> g(m_);
        auto it = byName_.find(lower(trim(name)));
        if (it == byName_.end()) return false;
        out = info(it->second);
        return true;
    }

    // All rooms A to Z; with a prefix, only the rooms whose name starts with it (ignoring case).
    Vec<RoomInfo> list(const std::string& prefix = "") {
        std::string p = lower(prefix);
        std::lock_guard<std::mutex> g(m_);
        Vec<RoomInfo> out;
        for (auto it = byName_.lower_bound(p); it != byName_.end(); ++it) {
            if (it->first.compare(0, p.size(), p) != 0) break;
            out.push_back(info(it->second));
        }
        return out;
    }

    // Rooms a user belongs to, in the order they joined.
    Vec<RoomInfo> roomsOf(uint32_t userId) {
        std::lock_guard<std::mutex> g(m_);
        Vec<RoomInfo> out;
        for (size_t i = 0; i < members_.size(); ++i)
            if (members_[i].userId == userId && exists(members_[i].roomId)) out.push_back(info(members_[i].roomId));
        return out;
    }

    // Members may see the join code (to invite classmates).
    bool joinCodeFor(uint32_t roomId, uint32_t userId, std::string& code) {
        std::lock_guard<std::mutex> g(m_);
        if (!exists(roomId)) return false;
        if (!memberKeys_.find(memberKey(roomId, userId))) return false;
        const RoomRecord& r = rooms_[roomId - 1];
        code.assign(r.joinCode, strnlen(r.joinCode, sizeof r.joinCode));
        return true;
    }

private:
    // ---- helpers (the mutex is already held when these run) ----
    bool exists(uint32_t roomId) const {
        return roomId != 0 && roomId <= rooms_.size() && !rooms_[roomId - 1].deleted;
    }
    bool addMember(uint32_t roomId, uint32_t userId, int64_t now) {
        MemberRecord m{};
        m.roomId = roomId; m.userId = userId; m.joinedAt = now;
        if (membersFile_.append(m) == 0xFFFFFFFFu) return false;
        membersFile_.flush();
        members_.push_back(m);
        indexMember(m);
        return true;
    }
    void indexMember(const MemberRecord& m) {
        memberKeys_.put(memberKey(m.roomId, m.userId), 1);
        uint32_t* c = memberCount_.find(m.roomId);
        if (c) ++*c; else memberCount_.put(m.roomId, 1);
    }
    RoomInfo info(uint32_t roomId) {
        const RoomRecord& r = rooms_[roomId - 1];
        RoomInfo i;
        i.roomId = r.roomId; i.name = nameOf(r); i.ownerId = r.ownerId;
        i.createdAt = r.createdAt; i.locked = r.locked != 0;
        uint32_t* c = memberCount_.find(roomId);
        i.memberCount = c ? *c : 0;
        return i;
    }
    static uint64_t memberKey(uint32_t room, uint32_t user) {
        return (static_cast<uint64_t>(room) << 32) | user;
    }
    static std::string nameOf(const RoomRecord& r) {
        return std::string(r.name, strnlen(r.name, sizeof r.name));
    }
    static std::string lower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }
    static std::string upper(std::string s) {
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }
    static std::string trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }
    static bool validName(const std::string& s) {
        if (s.size() < 3 || s.size() > 47) return false;
        for (char c : s) if (c < 32 || c > 126) return false;
        return true;
    }
    static std::string makeCode() {            // 6 characters, no look-alikes (0/O, 1/I)
        static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        std::random_device rd;
        std::string c;
        for (int i = 0; i < 6; ++i) c += alphabet[rd() % (sizeof(alphabet) - 1)];
        return c;
    }

    std::mutex m_;
    BinaryFile<RoomRecord> roomsFile_;
    BinaryFile<MemberRecord> membersFile_;
    Vec<RoomRecord> rooms_;                         // index = roomId - 1
    Vec<MemberRecord> members_;                     // file order
    std::map<std::string, uint32_t> byName_;        // lower-case name -> roomId (sorted)
    HashMap<uint64_t, uint8_t> memberKeys_;         // (room, user) -> 1
    HashMap<uint32_t, uint32_t> memberCount_;       // room -> number of members
};
