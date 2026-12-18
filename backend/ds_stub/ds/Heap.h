#pragma once
#include <queue>
#include <cstddef>

template<class T, class Compare = void> class Heap {
    std::priority_queue<T> q;
public:
    void push(const T& x) { q.push(x); }
    T pop() { T x=q.top(); q.pop(); return x; }
    const T& top() const { return q.top(); }
    size_t size() const { return q.size(); }
    bool empty() const { return q.empty(); }
};
