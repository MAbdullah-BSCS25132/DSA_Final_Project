// Person 1 implements. FROZEN signatures only. keys: std::string, uint32_t, uint64_t
#pragma once
#include <cstddef>

template<class K, class V> class HashMap {
public:
    void put(const K& k, const V& v);   // insert or overwrite
    V* find(const K& k);                // nullptr if not found
    bool erase(const K& k);
    size_t size() const;
    template<class F> void forEach(F f);   // f(const K&, V&)
};
