
#pragma once
#include <stack>
#include <cstddef>
#include <stdexcept>

template<class T> class Stack {
    std::stack<T> s;
public:
    void push(const T& x) { s.push(x); }

    T pop() {
        if (s.empty()) {
            throw std::out_of_range("Stack is empty");
        }
        T x = s.top();
        s.pop();
        return x;
    }

    T& top() { return s.top(); }
    const T& top() const { return s.top(); }
    size_t size() const { return s.size(); }
    bool empty() const { return s.empty(); }
};

