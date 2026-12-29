#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_CURRENT_LANES_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_CURRENT_LANES_HPP_INCLUDED

// Private to a separately linked experiment. The calling thread is lane 0.
// No DB handle, cursor, or transaction is ever passed to a worker.
#include <array>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace current_experiment {
inline thread_local unsigned lanes = 0;
inline thread_local bool scale = false;
inline thread_local std::size_t predecoded = 0;
inline thread_local std::size_t verified = 0;

class Team final {
public:
    using Task = std::function<void(std::size_t)>;
    Team(unsigned width, Task task) : width_(width), task_(std::move(task)) {
        if(width == 0 || width > workers_.size() + 1) throw std::invalid_argument("lane count");
        try {
            for(unsigned i = 1; i < width; ++i) workers_[i - 1] = std::thread([this, i] { worker(i); });
        } catch(...) {
            close();
            throw;
        }
    }
    Team(const Team&) = delete;
    Team& operator=(const Team&) = delete;
    ~Team() { close(); }

    void validate(std::size_t size) {
        {
            std::lock_guard<std::mutex> guard(mutex_);
            size_ = size;
            pending_ = width_ - 1;
            ++epoch_;
        }
        ready_.notify_all();
        run(0);
        std::unique_lock<std::mutex> lock(mutex_);
        joined_.wait(lock, [&] { return !pending_; });
        for(unsigned i = 0; i < width_; ++i)
            if(errors_[i]) std::rethrow_exception(errors_[i]);
        verified += size;
    }

private:
    void run(unsigned slot) noexcept {
        try {
            for(auto i = size_ * slot / width_; i < size_ * (slot + 1) / width_; ++i) task_(i);
        } catch(...) { errors_[slot] = std::current_exception(); }
    }
    void worker(unsigned slot) {
        std::size_t active = 0;
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;) {
            ready_.wait(lock, [&] { return closed_ || active != epoch_; });
            if(closed_) return;
            active = epoch_;
            lock.unlock();
            run(slot);
            lock.lock();
            if(!--pending_) joined_.notify_one();
        }
    }
    void close() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closed_ = true;
        }
        ready_.notify_all();
        for(auto& thread : workers_) if(thread.joinable()) thread.join();
    }
    const unsigned width_;
    const Task task_;
    std::array<std::thread, 7> workers_;
    std::array<std::exception_ptr, 8> errors_{};
    std::mutex mutex_;
    std::condition_variable ready_, joined_;
    std::size_t size_ = 0, pending_ = 0, epoch_ = 0;
    bool closed_ = false;
};
} // namespace current_experiment
#endif
