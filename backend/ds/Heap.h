#pragma once
#include <cstddef>
#include <queue>
#include <vector>

template<class T, class Less> class Heap {
public:
    void push(const T& x) { q_.push(x); }
    T pop() { T x = q_.top(); q_.pop(); return x; }
    const T& top() const { return q_.top(); }
    size_t size() const { return q_.size(); }
    bool empty() const { return q_.empty(); }
private:
    std::priority_queue<T, std::vector<T>, Less> q_;
};