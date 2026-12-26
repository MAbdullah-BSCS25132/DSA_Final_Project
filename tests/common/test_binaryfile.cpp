#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include "check.h"
#include "storage/BinaryFile.h"

struct Rec { uint32_t id; char name[12]; int64_t t; };   // 24 bytes

void test_binaryfile() {
    const char* p = "srag_test_tmp.bin";
    std::remove(p);
    {   // write 1000 records, close
        BinaryFile<Rec> f;
        CHECK(f.open(p, FileType::Users));
        CHECK(f.count() == 0);
        for (uint32_t i = 0; i < 1000; ++i) {
            Rec r{}; r.id = i; std::snprintf(r.name, sizeof r.name, "n%u", i); r.t = i * 10;
            CHECK(f.append(r) == i);
        }
        f.flush();
    }
    {   // reopen: every record identical; overwrite one
        BinaryFile<Rec> f;
        CHECK(f.open(p, FileType::Users));
        CHECK(f.count() == 1000);
        for (uint32_t i = 0; i < 1000; ++i) {
            Rec r{}; CHECK(f.read(i, r)); CHECK(r.id == i && r.t == (int64_t)i * 10);
        }
        Rec r{}; r.id = 5000; r.t = 42;
        CHECK(f.write(500, r));
        Rec back{}; CHECK(f.read(500, back)); CHECK(back.id == 5000 && back.t == 42);
        CHECK(!f.read(1000, back));      // out of range
        CHECK(!f.write(1001, r));        // gap not allowed
    }
    {   // wrong type / wrong record size must be rejected
        BinaryFile<Rec> a;      CHECK(!a.open(p, FileType::Rooms));
        BinaryFile<uint64_t> b; CHECK(!b.open(p, FileType::Users));
    }
    {   // file size = 16 + n * recordSize
        std::ifstream in(p, std::ios::binary | std::ios::ate);
        CHECK((long long)in.tellg() == 16 + 1000 * 24);
    }
    std::remove(p);

    // extra header (embeddings.bin style: dim u32 + model id char[32])
    const char* q = "srag_test_tmp2.bin";
    std::remove(q);
    {
        BinaryFile<float> f;
        CHECK(f.open(q, FileType::Embeddings, 1, 36));
        char extra[36] = {}; uint32_t dim = 384; std::memcpy(extra, &dim, 4); std::strcpy(extra + 4, "minilm");
        CHECK(f.writeExtra(extra, 36));
        CHECK(f.append(1.5f) == 0); CHECK(f.append(2.5f) == 1);
    }
    {
        BinaryFile<float> f;
        CHECK(f.open(q, FileType::Embeddings, 1, 36));
        char extra[36] = {}; CHECK(f.readExtra(extra, 36));
        uint32_t dim = 0; std::memcpy(&dim, extra, 4);
        CHECK(dim == 384 && std::strcmp(extra + 4, "minilm") == 0);
        float x = 0; CHECK(f.read(1, x)); CHECK(x == 2.5f);
    }
    std::remove(q);
}
