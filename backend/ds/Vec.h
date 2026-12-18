
// Person 1 implements. FROZEN signatures only.
#pragma once
#include <cstddef>

template<class T> class Vec {
public:
    void push_back(const T& x); void pop_back();
    T& operator[](size_t i); const T& operator[](size_t i) const;
    size_t size() const; bool empty() const;
    void clear(); void reserve(size_t n);
    T* data();
};
