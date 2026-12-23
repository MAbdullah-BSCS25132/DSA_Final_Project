#pragma once
#include <cstddef>
#include <new>
#include <stdexcept>
#include <utility>

template<class T> class Stack {
public:
    Stack() = default;
    Stack(const Stack& o) { copyFrom(o); }
    Stack(Stack&& o) noexcept : data_(o.data_), size_(o.size_), cap_(o.cap_) {
        o.data_ = nullptr; o.size_ = 0; o.cap_ = 0;
    }
    Stack& operator=(const Stack& o) {
        if (this != &o) { Stack tmp(o); swap(tmp); }
        return *this;
    }
    Stack& operator=(Stack&& o) noexcept {
        if (this != &o) {
            destroyAll();
            data_ = o.data_; size_ = o.size_; cap_ = o.cap_;
            o.data_ = nullptr; o.size_ = 0; o.cap_ = 0;
        }
        return *this;
    }
    ~Stack() { destroyAll(); }

    void push(const T& x) {
        if (size_ == cap_) {
            T copy(x);
            grow();
            new (data_ + size_) T(std::move(copy));
        } else {
            new (data_ + size_) T(x);
        }
        ++size_;
    }

    T pop() {
        if (size_ == 0) throw std::out_of_range("Stack::pop on empty stack");
        T x = std::move(data_[size_ - 1]);
        data_[size_ - 1].~T();
        --size_;
        return x;
    }

    T& top() {
        if (size_ == 0) throw std::out_of_range("Stack::top on empty stack");
        return data_[size_ - 1];
    }

    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }

private:
    void grow() {
        size_t ncap = cap_ ? cap_ * 2 : 8;
        T* nd = static_cast<T*>(::operator new(ncap * sizeof(T)));
        for (size_t i = 0; i < size_; ++i) {
            new (nd + i) T(std::move(data_[i]));
            data_[i].~T();
        }
        ::operator delete(data_);
        data_ = nd;
        cap_ = ncap;
    }

    void copyFrom(const Stack& o) {
        if (o.size_ == 0) return;
        data_ = static_cast<T*>(::operator new(o.size_ * sizeof(T)));
        cap_ = o.size_;
        for (size_t i = 0; i < o.size_; ++i) new (data_ + i) T(o.data_[i]);
        size_ = o.size_;
    }

    void destroyAll() {
        for (size_t i = 0; i < size_; ++i) data_[i].~T();
        ::operator delete(data_);
        data_ = nullptr; size_ = 0; cap_ = 0;
    }

    void swap(Stack& o) {
        std::swap(data_, o.data_);
        std::swap(size_, o.size_);
        std::swap(cap_, o.cap_);
    }

    T* data_ = nullptr;
    size_t size_ = 0, cap_ = 0;
};
