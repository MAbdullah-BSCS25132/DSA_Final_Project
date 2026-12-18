#pragma once
#include <unordered_map>
#include <cstddef>

template<class K, class V> class HashMap {
    std::unordered_map<K,V> m;
public:
    void put(const K& k, const V& v) { m[k] = v; }
    V* find(const K& k) { auto it=m.find(k); return it==m.end()?nullptr:&it->second; }
    bool erase(const K& k) { return m.erase(k)>0; }
    size_t size() const { return m.size(); }
    template<class F> void forEach(F f) { for (auto& p:m) f(p.first,p.second); }
};
