#include <atomic>
#include <future>
#include <stdexcept>
#include <vector>
#include "check.h"
#include "core/Worker.h"

void test_worker() {
    {
        JobWorker w(2000);
        w.start();
        std::vector<int> seen;
        for (int i = 0; i < 1000; ++i) CHECK(w.submit([&seen, i] { seen.push_back(i); }));
        w.stop();
        CHECK(seen.size() == 1000);
        bool ordered = true;
        for (int i = 0; i < static_cast<int>(seen.size()); ++i) ordered = ordered && seen[i] == i;
        CHECK(ordered);
    }
    {
        JobWorker w(3);
        w.start();
        std::promise<void> started, release;
        std::shared_future<void> gate = release.get_future().share();
        std::atomic<int> ran{0};
        CHECK(w.submit([&] { started.set_value(); gate.wait(); }));
        started.get_future().wait();
        CHECK(w.submit([&] { ++ran; }));
        CHECK(w.submit([&] { ++ran; }));
        CHECK(w.submit([&] { ++ran; }));
        CHECK(!w.submit([&] { ++ran; }));
        CHECK(w.pending() == 3);
        release.set_value();
        w.stop();
        CHECK(ran == 3);
        CHECK(!w.submit([&] { ++ran; }));
        CHECK(ran == 3);
    }
    {
        JobWorker w(10);
        w.start();
        std::atomic<int> ran{0};
        CHECK(w.submit([] { throw std::runtime_error("boom"); }));
        CHECK(w.submit([&] { ++ran; }));
        w.stop();
        CHECK(ran == 1);
    }
    {
        JobWorker writes(100), model(10);
        writes.start();
        model.start();
        std::promise<void> release;
        std::shared_future<void> gate = release.get_future().share();
        std::atomic<bool> modelDone{false};
        std::atomic<int> done{0};
        CHECK(model.submit([&] { gate.wait(); modelDone = true; }));
        for (int i = 0; i < 10; ++i) CHECK(writes.submit([&] { ++done; }));
        writes.stop();
        CHECK(done == 10);
        CHECK(!modelDone);
        release.set_value();
        model.stop();
        CHECK(modelDone);
    }
}
