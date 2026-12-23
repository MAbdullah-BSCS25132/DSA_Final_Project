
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

    T& top() {
        if (s.empty()) throw std::out_of_range("Stack is empty");
        return s.top();
    }

    const T& top() const {
        if (s.empty()) throw std::out_of_range("Stack is empty");
        return s.top();
    }

    size_t size() const { return s.size(); }
    bool empty() const { return s.empty(); }
};

