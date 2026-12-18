// Person 1 implements. FROZEN signatures only.
#pragma once

template<class T> class Stack {
public:
    void push(const T& x);
    T pop();
    T& top();
    const T& top() const;
    size_t size() const;
    bool empty() const;
};
