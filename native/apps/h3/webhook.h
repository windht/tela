#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace h3::cli::webhook {

bool valid_url(std::string_view url) noexcept;

class Queue {
 public:
  void enqueue(std::string url, std::string_view id, const char* status) noexcept;
  void stop() noexcept;
  ~Queue() { stop(); }

 private:
  struct Event {
    std::string url, id;
    const char* status;
  };

  static void post(const Event& event);
  void run();

  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<Event> pending_;
  bool stopped_ = false;
  std::thread worker_;
};

}
