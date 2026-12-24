// Thin wrapper over std::vector (the instructor allows std containers).
// Same frozen API as before; begin()/end() added so range-for works.
#pragma once
#include <cstddef>
#include <vector>

template<class T> class Vec {
public:
    void push_back(const T& x) { v_.push_back(x); }
    void pop_back() { v_.pop_back(); }
    T& operator[](size_t i) { return v_[i]; }
    const T& operator[](size_t i) const { return v_[i]; }
    size_t size() const { return v_.size(); }
    bool empty() const { return v_.empty(); }
    void clear() { v_.clear(); }
    void reserve(size_t n) { v_.reserve(n); }
    T* data() { return v_.data(); }

    typename std::vector<T>::iterator begin() { return v_.begin(); }
    typename std::vector<T>::iterator end() { return v_.end(); }
    typename std::vector<T>::const_iterator begin() const { return v_.begin(); }
    typename std::vector<T>::const_iterator end() const { return v_.end(); }
private:
    std::vector<T> v_;
};