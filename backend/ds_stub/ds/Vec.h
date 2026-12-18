#pragma once
#include <vector>
#include <cstddef>

template<class T> class Vec {
    std::vector<T> v;
public:
    void push_back(const T& x) { v.push_back(x); }
    void pop_back() { v.pop_back(); }
    T& operator[](size_t i) { return v[i]; }
    const T& operator[](size_t i) const { return v[i]; }
    size_t size() const { return v.size(); }
    bool empty() const { return v.empty(); }
    void clear() { v.clear(); }
    void reserve(size_t n) { v.reserve(n); }
    T* data() { return v.data(); }
};
