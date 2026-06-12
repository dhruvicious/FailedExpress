#pragma once

#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <atomic>
#include <iostream>

namespace express {

class ThreadPool {
public:
    ThreadPool(size_t numThreads = std::max(1u, std::thread::hardware_concurrency()), size_t maxCapacity = 10000) 
        : maxQueueSize(maxCapacity), stop(false) {
        for (size_t i = 0; i < numThreads; ++i) {
            workers.emplace_back([this] {
                for (;;) {
                    std::function<void()> task;
                    {
                        std::unique_lock<std::mutex> lock(this->queueMutex);
                        this->condition.wait(lock, [this] {
                            return this->stop.load(std::memory_order_relaxed) || !this->tasks.empty();
                        });
                        
                        if (this->stop.load(std::memory_order_relaxed) && this->tasks.empty()) {
                            return;
                        }
                        
                        task = std::move(this->tasks.front());
                        this->tasks.pop();
                    }
                    try {
                        task();
                    } catch (const std::exception &e) {
                        std::cerr << "[ThreadPool] Task threw exception: " << e.what() << std::endl;
                    } catch (...) {
                        std::cerr << "[ThreadPool] Task threw unknown exception" << std::endl;
                    }
                }
            });
        }
    }

    ~ThreadPool() {
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            stop.store(true, std::memory_order_relaxed);
        }
        condition.notify_all();
        for (std::thread& worker : workers) {
            if (worker.joinable())
                worker.join();
        }
    }

    bool enqueue(std::function<void()> task) {
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            if (stop.load(std::memory_order_relaxed) || tasks.size() >= maxQueueSize) {
                return false;
            }
            tasks.push(std::move(task));
        }
        condition.notify_one();
        return true;
    }

private:
    std::vector<std::thread> workers;
    std::queue<std::function<void()>> tasks;
    std::mutex queueMutex;
    std::condition_variable condition;
    std::atomic<bool> stop;
    size_t maxQueueSize;
};

}