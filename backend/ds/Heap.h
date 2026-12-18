// Person 1 implements. FROZEN signatures only. Max-heap by default.
#pragma once
#include <cstddef>

template<class T, class Compare = void> class Heap {
public:
    void push(const T& x);
    T pop();                 // removes and returns top
    const T& top() const;
    size_t size() const;
    bool empty() const;
};
