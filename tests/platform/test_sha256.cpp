#include <string>
#include "check.h"
#include "core/Sha256.h"

void test_sha256() {
    // standard test vectors (FIPS 180-4 / NIST)
    CHECK(Sha256::hashHex("") ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::hashHex("abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::hashHex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(Sha256::hashHex(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // feeding the data in pieces gives the same hash as in one go
    const std::string msg = "The quick brown fox jumps over the lazy dog";
    Sha256 h;
    h.update(msg.substr(0, 10)); h.update(msg.substr(10, 1)); h.update(msg.substr(11));
    auto d = h.digest();
    CHECK(Sha256::toHex(d.data(), d.size()) == Sha256::hashHex(msg));
    CHECK(Sha256::hashHex(msg) ==
          "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
}
