#pragma once
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <utility>

class JobWorker {
public:
    explicit JobWorker(size_t capacity) : cap_(capacity) {}
    JobWorker(const JobWorker&) = delete;
    JobWorker& operator=(const JobWorker&) = delete;
    ~JobWorker() { stop(); }

    void start() {
        std::lock_guard<std::mutex> g(m_);
        if (running_ || stopping_) return;
        running_ = true;
        thread_ = std::thread([this] { loop(); });
    }

    bool submit(std::function<void()> job) {
        std::lock_guard<std::mutex> g(m_);
        if (stopping_ || q_.size() >= cap_) return false;
        q_.push(std::move(job));
        cv_.notify_one();
        return true;
    }

    size_t pending() {
        std::lock_guard<std::mutex> g(m_);
        return q_.size();
    }

    void stop() {
        {
            std::lock_guard<std::mutex> g(m_);
            stopping_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

private:
    void loop() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [this] { return stopping_ || !q_.empty(); });
                if (q_.empty()) return;
                job = std::move(q_.front());
                q_.pop();
            }
            try { job(); } catch (...) {}
        }
    }

    std::mutex m_;
    std::condition_variable cv_;
    std::queue<std::function<void()>> q_;
    size_t cap_;
    bool running_ = false, stopping_ = false;
    std::thread thread_;
};
