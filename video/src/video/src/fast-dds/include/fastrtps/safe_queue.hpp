#ifndef __SAFE_QUEUE_HPP
#define __SAFE_QUEUE_HPP
#include <mutex>
#include <queue>
#include <condition_variable>
#include <thread>
#include <atomic>

const uint8_t kMaxQueueSize = 5;
template <typename T>
class ThreadSafeQueue
{
private:
  std::queue<T> queue_;
  mutable std::mutex mutex_;
  std::condition_variable cond_var_;
  // [video vendored patch] 停止标志：让阻塞在 dequeue 的 worker 线程可被唤醒退出，
  // 以便 gorilla_rtps::Subscriber 析构时能干净 join，避免 VideoAI 析构后的 UAF。
  std::atomic<bool> stop_{false};

public:
  ThreadSafeQueue() = default;
  ThreadSafeQueue(const ThreadSafeQueue &) = delete;
  ThreadSafeQueue &operator=(const ThreadSafeQueue &) = delete;

  void enqueue(T t)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    // if (queue_.size() > 3)
    // {
    //   std::cout << "queue size: " << queue_.size() << std::endl;
    // }
    if (queue_.size() > kMaxQueueSize)
    {
      queue_.pop();
    }
    queue_.push(std::move(t));
    cond_var_.notify_one();
  }

  // [video vendored patch] 唤醒并终止阻塞的 dequeue；析构 subscriber 前调用。
  void shutdown()
  {
    stop_.store(true, std::memory_order_release);
    cond_var_.notify_all();
  }

  bool dequeue(T &t)
  {
    std::unique_lock<std::mutex> lock(mutex_);
    while (queue_.empty() && !stop_.load(std::memory_order_acquire))
    {
      cond_var_.wait(lock);
    }
    if (queue_.empty())  // stop_ 已置位且无数据
      return false;
    t = std::move(queue_.front());
    queue_.pop();
    return true;
  }
};
#endif