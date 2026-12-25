#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include "check.h"
#include "core/Auth.h"

static std::string readAll(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void test_auth() {
    const char* p = "srag_test_users.bin";
    std::remove(p);
    uint32_t id = 0, id2 = 0;
    std::string token;
    {
        AuthService a;
        CHECK(a.open(p));
        CHECK(a.userCount() == 0);

        // sign-up and input checks
        CHECK(a.signup("Ali", "secret123", 1000, id) == AuthStatus::OK);
        CHECK(id == 1);
        CHECK(a.signup("ALI", "other-pass", 1001, id2) == AuthStatus::USERNAME_TAKEN);   // case-insensitive
        CHECK(a.signup("ab", "secret123", 1002, id2) == AuthStatus::BAD_INPUT);           // too short
        CHECK(a.signup("bad name", "secret123", 1002, id2) == AuthStatus::BAD_INPUT);     // space
        CHECK(a.signup("sara", "12345", 1002, id2) == AuthStatus::BAD_INPUT);             // short password
        CHECK(a.signup(std::string(40, 'x'), "secret123", 1002, id2) == AuthStatus::BAD_INPUT);
        CHECK(a.userCount() == 1);

        // second user with the SAME password, plus an admin
        CHECK(a.signup("sara", "secret123", 1003, id2) == AuthStatus::OK);
        CHECK(id2 == 2);
        uint32_t id3 = 0;
        CHECK(a.signup("root", "adminpass", 1004, id3, 1) == AuthStatus::OK);

        // login
        uint32_t uid = 0;
        CHECK(a.login("ali", "wrong-password", token, uid) == AuthStatus::BAD_CREDENTIALS);
        CHECK(a.login("nobody", "secret123", token, uid) == AuthStatus::BAD_CREDENTIALS);
        CHECK(a.login("ALI", "secret123", token, uid) == AuthStatus::OK);
        CHECK(uid == 1); CHECK(token.size() == 64);

        // session check and logout
        uint32_t who = 0;
        CHECK(a.validate(token, who)); CHECK(who == 1);
        CHECK(!a.validate("not-a-token", who));
        std::string token2;
        CHECK(a.login("ali", "secret123", token2, uid) == AuthStatus::OK); CHECK(token2 != token);
        CHECK(a.logout(token));
        CHECK(!a.validate(token, who)); CHECK(a.validate(token2, who));
        CHECK(!a.logout(token));

        // user info
        std::string name; uint8_t role = 9;
        CHECK(a.getUser(3, name, role)); CHECK(name == "root" && role == 1);
        CHECK(a.getUser(1, name, role)); CHECK(name == "ali" && role == 0);
        CHECK(!a.getUser(0, name, role)); CHECK(!a.getUser(4, name, role));
    }
    {   // what is on disk: 96-byte records, no plain password, different salt/hash per user
        std::string raw = readAll(p);
        CHECK(raw.size() == 16 + 3 * 96);
        CHECK(raw.find("secret123") == std::string::npos);
        CHECK(raw.find("adminpass") == std::string::npos);
        BinaryFile<UserRecord> f;
        CHECK(f.open(p, FileType::Users));
        UserRecord u1{}, u2{};
        CHECK(f.read(0, u1)); CHECK(f.read(1, u2));
        CHECK(std::memcmp(u1.salt, u2.salt, 16) != 0);
        CHECK(std::memcmp(u1.hash, u2.hash, 32) != 0);
    }
    {   // restart: users come back, old sessions do not
        AuthService a;
        CHECK(a.open(p));
        CHECK(a.userCount() == 3);
        uint32_t who = 0;
        CHECK(!a.validate(token, who));
        std::string t; uint32_t uid = 0;
        CHECK(a.login("sara", "secret123", t, uid) == AuthStatus::OK); CHECK(uid == 2);
        CHECK(a.signup("ali", "secret123", 2000, id) == AuthStatus::USERNAME_TAKEN);
        CHECK(a.signup("newuser", "secret123", 2001, id) == AuthStatus::OK); CHECK(id == 4);
    }
    std::remove(p);
}
