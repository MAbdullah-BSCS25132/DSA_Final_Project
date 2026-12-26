#pragma once
#include <cstddef>
#include <unordered_map>

template<class K, class V> class HashMap {
public:
    void put(const K& k, const V& v) { m_[k] = v; }          
    V* find(const K& k) {                                    
        auto it = m_.find(k);
        return it == m_.end() ? nullptr : &it->second;
    }
    bool erase(const K& k) { return m_.erase(k) > 0; }
    size_t size() const { return m_.size(); }
    template<class F> void forEach(F f) { for (auto& kv : m_) f(kv.first, kv.second); }
private:
    std::unordered_map<K, V> m_;
};