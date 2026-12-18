// Tests for the 5 shared structures. Must pass on BOTH the stub and the real code.
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include "check.h"
#include "ds/Vec.h"
#include "ds/HashMap.h"
#include "ds/Heap.h"
#include "ds/Stack.h"
#include "ds/MergeSort.h"

struct P { int k; int order; };

void test_shared_ds() {
    {   // Vec
        Vec<int> v;
        for (int i = 0; i < 100000; ++i) v.push_back(i);
        CHECK(v.size() == 100000);
        bool ok = true; for (int i = 0; i < 100000; ++i) ok = ok && v[i] == i;
        CHECK(ok);
        v.pop_back(); CHECK(v.size() == 99999);
        v.clear(); CHECK(v.empty());
    }
    {   // HashMap (string and u32 keys)
        HashMap<std::string, int> hs; HashMap<uint32_t, int> hu;
        for (int i = 0; i < 10000; ++i) { hs.put("k" + std::to_string(i), i); hu.put((uint32_t)i, i * 2); }
        bool ok = true;
        for (int i = 0; i < 10000; ++i) {
            int* a = hs.find("k" + std::to_string(i)); int* b = hu.find((uint32_t)i);
            ok = ok && a && *a == i && b && *b == i * 2;
        }
        CHECK(ok);
        CHECK(hs.erase("k5")); CHECK(hs.find("k5") == nullptr); CHECK(!hs.erase("k5"));
        hs.put("k6", 99); CHECK(*hs.find("k6") == 99);
        int n = 0; hu.forEach([&](const uint32_t&, int&) { ++n; }); CHECK(n == 10000);
    }
    {   // Heap: top() = largest according to Less
        Heap<int, std::less<int>> h;
        for (int x : {3, 9, 1, 7}) h.push(x);
        CHECK(h.top() == 9); CHECK(h.pop() == 9); CHECK(h.pop() == 7); CHECK(h.size() == 2);
    }
    {   // Stack
        Stack<int> s; s.push(1); s.push(2);
        CHECK(s.top() == 2); CHECK(s.pop() == 2); CHECK(s.pop() == 1); CHECK(s.empty());
        bool threw = false;
        try { s.pop(); } catch (const std::out_of_range&) { threw = true; }
        CHECK(threw);
    }
    {   // mergeSort is stable
        Vec<P> v;
        int keys[] = {3, 1, 3, 2, 1, 3};
        for (int i = 0; i < 6; ++i) v.push_back(P{keys[i], i});
        mergeSort(v, [](const P& a, const P& b) { return a.k < b.k; });
        int expectOrder[] = {1, 4, 3, 0, 2, 5};
        for (int i = 0; i < 6; ++i) CHECK(v[i].order == expectOrder[i]);
    }
}
