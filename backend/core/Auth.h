// Accounts and sessions (Person 2): sign-up, log-in, log-out, token check.
// Passwords are stored as SHA-256(salt + password) with a random 16-byte salt per user.
// users.bin holds fixed 96-byte records. Sessions live in memory only (lost on restart).
// All methods lock one mutex, so HTTP threads and the worker may call them concurrently.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <random>
#include <string>

#include "core/Sha256.h"
#include "ds/HashMap.h"
#include "ds/Vec.h"
#include "storage/BinaryFile.h"

#pragma pack(push, 1)
struct UserRecord {
    uint32_t userId;
    char     username[32];
    uint8_t  salt[16];
    uint8_t  hash[32];     // SHA-256(salt + password)
    int64_t  createdAt;
    uint8_t  role;         // 0 = student, 1 = admin
    uint8_t  pad[3];
};
#pragma pack(pop)
static_assert(sizeof(UserRecord) == 96, "users.bin record must be 96 bytes");

enum class AuthStatus { OK, BAD_INPUT, USERNAME_TAKEN, BAD_CREDENTIALS, IO_ERROR };

class AuthService {
public:
    // Loads users.bin (creates it if missing) and rebuilds the name -> user index.
    bool open(const std::string& usersPath) {
        std::lock_guard<std::mutex> g(m_);
        users_.clear();
        byName_ = HashMap<std::string, uint32_t>();
        sessions_ = HashMap<std::string, uint32_t>();
        if (!file_.open(usersPath, FileType::Users)) return false;
        for (uint32_t i = 0; i < file_.count(); ++i) {
            UserRecord r{};
            if (!file_.read(i, r) || r.userId != i + 1) return false;
            users_.push_back(r);
            byName_.put(nameOf(r), r.userId);
        }
        return true;
    }

    // username: 3..31 chars of letters, digits, _ . - (stored in lower case)
    // password: 6..128 characters
    AuthStatus signup(const std::string& username, const std::string& password,
                      int64_t now, uint32_t& userId, uint8_t role = 0) {
        std::string name = normalize(username);
        if (!validUsername(name) || password.size() < 6 || password.size() > 128)
            return AuthStatus::BAD_INPUT;
        std::lock_guard<std::mutex> g(m_);
        if (!file_.isOpen()) return AuthStatus::IO_ERROR;
        if (byName_.find(name)) return AuthStatus::USERNAME_TAKEN;

        UserRecord r{};
        r.userId = static_cast<uint32_t>(users_.size()) + 1;
        std::memcpy(r.username, name.data(), name.size());   // r is zeroed: stays NUL-terminated
        randomBytes(r.salt, sizeof r.salt);
        hashPassword(r.salt, password, r.hash);
        r.createdAt = now;
        r.role = role;
        if (file_.append(r) == 0xFFFFFFFFu) return AuthStatus::IO_ERROR;
        file_.flush();
        users_.push_back(r);
        byName_.put(name, r.userId);
        userId = r.userId;
        return AuthStatus::OK;
    }

    // Wrong password and unknown user give the same answer on purpose.
    AuthStatus login(const std::string& username, const std::string& password,
                     std::string& token, uint32_t& userId) {
        std::string name = normalize(username);
        std::lock_guard<std::mutex> g(m_);
        uint32_t* id = byName_.find(name);
        if (!id) return AuthStatus::BAD_CREDENTIALS;
        const UserRecord& r = users_[*id - 1];
        uint8_t h[32];
        hashPassword(r.salt, password, h);
        if (!sameBytes(h, r.hash, 32)) return AuthStatus::BAD_CREDENTIALS;

        uint8_t raw[32];
        randomBytes(raw, sizeof raw);
        token = Sha256::toHex(raw, sizeof raw);              // 64 hex characters
        sessions_.put(token, *id);
        userId = *id;
        return AuthStatus::OK;
    }

    bool logout(const std::string& token) {
        std::lock_guard<std::mutex> g(m_);
        return sessions_.erase(token);
    }

    // Token check used on every request.
    bool validate(const std::string& token, uint32_t& userId) {
        std::lock_guard<std::mutex> g(m_);
        uint32_t* id = sessions_.find(token);
        if (!id) return false;
        userId = *id;
        return true;
    }

    bool getUser(uint32_t userId, std::string& username, uint8_t& role) {
        std::lock_guard<std::mutex> g(m_);
        if (userId == 0 || userId > users_.size()) return false;
        username = nameOf(users_[userId - 1]);
        role = users_[userId - 1].role;
        return true;
    }

    size_t userCount() {
        std::lock_guard<std::mutex> g(m_);
        return users_.size();
    }

private:
    static std::string normalize(const std::string& s) {
        std::string o = s;
        for (char& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return o;
    }
    static bool validUsername(const std::string& s) {
        if (s.size() < 3 || s.size() > 31) return false;
        for (char c : s) {
            unsigned char u = static_cast<unsigned char>(c);
            if (!(std::isalnum(u) || c == '_' || c == '.' || c == '-')) return false;
        }
        return true;
    }
    static std::string nameOf(const UserRecord& r) {
        return std::string(r.username, strnlen(r.username, sizeof r.username));
    }
    static void randomBytes(uint8_t* out, size_t n) {
        std::random_device rd;
        for (size_t i = 0; i < n; i += 4) {
            uint32_t v = rd();
            for (size_t j = 0; j < 4 && i + j < n; ++j) out[i + j] = static_cast<uint8_t>(v >> (8 * j));
        }
    }
    static void hashPassword(const uint8_t* salt, const std::string& password, uint8_t* out32) {
        Sha256 h;
        h.update(salt, 16);
        h.update(password);
        auto d = h.digest();
        std::memcpy(out32, d.data(), 32);
    }
    static bool sameBytes(const uint8_t* a, const uint8_t* b, size_t n) {   // constant time
        uint8_t diff = 0;
        for (size_t i = 0; i < n; ++i) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
        return diff == 0;
    }

    std::mutex m_;
    BinaryFile<UserRecord> file_;
    Vec<UserRecord> users_;                       // index = userId - 1
    HashMap<std::string, uint32_t> byName_;       // username -> userId
    HashMap<std::string, uint32_t> sessions_;     // token -> userId
};
