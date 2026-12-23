
// Stack unit tests. Must pass on the stub AND on the real Stack.
#include <stdexcept>
#include <string>
#include <utility>
#include "check.h"
#include "ds/Stack.h"

static bool throwsOnPop(Stack<int>& s) {
    try { s.pop(); } catch (const std::out_of_range&) { return true; }
    return false;
}

static bool throwsOnTop(Stack<int>& s) {
    try { s.top(); } catch (const std::out_of_range&) { return true; }
    return false;
}

void test_stack() {
    {   // LIFO order
        Stack<int> s;
        CHECK(s.empty()); CHECK(s.size() == 0);
        for (int i = 0; i < 5; ++i) s.push(i);
        CHECK(s.size() == 5); CHECK(!s.empty());
        CHECK(s.top() == 4);
        for (int i = 4; i >= 0; --i) CHECK(s.pop() == i);
        CHECK(s.empty());
    }
    {   // empty stack: error, no crash
        Stack<int> s;
        CHECK(throwsOnPop(s)); CHECK(throwsOnTop(s));
        s.push(7); CHECK(s.pop() == 7);
        CHECK(throwsOnPop(s)); CHECK(throwsOnTop(s));
        s.push(8); CHECK(s.top() == 8);
    }
    {   // growth: 100000 pushes, then verify every element on the way down
        Stack<int> s;
        for (int i = 0; i < 100000; ++i) s.push(i);
        CHECK(s.size() == 100000);
        bool ok = true;
        for (int i = 99999; i >= 0; --i) ok = ok && (s.pop() == i);
        CHECK(ok); CHECK(s.empty());
    }
    {   // top() gives a modifiable reference
        Stack<int> s; s.push(1); s.top() = 99;
        CHECK(s.pop() == 99);
    }
    {   // non-trivial type
        Stack<std::string> s;
        for (int i = 0; i < 50; ++i) s.push("heading " + std::to_string(i));
        CHECK(s.top() == "heading 49");
        for (int i = 49; i >= 0; --i) CHECK(s.pop() == "heading " + std::to_string(i));
    }
    {   // push of an element of the same stack while it grows
        Stack<std::string> s;
        for (int i = 0; i < 8; ++i) s.push("x" + std::to_string(i));
        s.push(s.top());
        CHECK(s.size() == 9);
        CHECK(s.pop() == "x7"); CHECK(s.pop() == "x7");
    }
    {   // copy is independent, move transfers
        Stack<int> a; for (int i = 0; i < 20; ++i) a.push(i);
        Stack<int> b(a);
        a.pop(); a.push(500);
        CHECK(b.size() == 20); CHECK(b.top() == 19);
        Stack<int> c; c = b;
        b.push(1000);
        CHECK(c.size() == 20); CHECK(c.top() == 19);
        Stack<int> d(std::move(b));
        CHECK(d.size() == 21); CHECK(d.top() == 1000);
    }
}

