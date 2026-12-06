#include "webhook.h"

#include "core/os.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <utility>

namespace h3::cli::webhook {

constexpr std::size_t k_max_pending = 64, k_url_bytes_max = 2048;
constexpr char k_timeout_s[] = "5";

bool valid_url(std::string_view url) noexcept {
  if (url.size() > k_url_bytes_max ||
      std::ranges::any_of(url, [](unsigned char c) { return c <= ' ' || c == 0x7f || c == '\\'; }))
    return false;
  if (url.starts_with("https://")) url.remove_prefix(8);
  else if (url.starts_with("http://")) url.remove_prefix(7);
  else return false;
  const auto authority = url.substr(0, url.find_first_of("/?#"));
  return !authority.empty() && authority.find('@') == std::string_view::npos;
}

void Queue::enqueue(std::string url, std::string_view id, const char* status) noexcept {
  try {
    std::lock_guard lk(mu_);
    if (stopped_) return;
    if (pending_.size() < k_max_pending) {
      if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
      pending_.push_back({std::move(url), std::string(id), status});
      cv_.notify_one();
      return;
    }
  } catch (const std::exception&) {
    std::fprintf(stderr, "tela serve: webhook enqueue failed id=%.*s\n", int(id.size()), id.data());
    return;
  }
  std::fprintf(stderr, "tela serve: webhook queue full id=%.*s\n", int(id.size()), id.data());
}

void Queue::stop() noexcept {
  {
    std::lock_guard lk(mu_);
    stopped_ = true;
    pending_.clear();
  }
  cv_.notify_one();
  if (worker_.joinable()) worker_.join();
}

void Queue::post(const Event& event) {
  const std::string body = nlohmann::json{{"id", event.id}, {"status", event.status}}.dump();
  os::Process curl({"curl", "-q", "--silent", "--globoff", "--proto", "=http,https",
                    "--max-time", k_timeout_s, "--header", "Content-Type: application/json",
                    "--data-binary", body, "--output", os::k_is_windows ? "NUL" : "/dev/null",
                    "--write-out", "%{http_code}", "--url", event.url}, false, true);
  const auto output = curl.read_all();
  const std::string http_code(output.begin(), output.end());
  const int code = curl.finish();
  if (code != 0 || http_code != "200")
    std::fprintf(stderr, "tela serve: webhook failed id=%s curl=%d http=%s\n",
                 event.id.c_str(), code, http_code.c_str());
}

void Queue::run() {
  while (true) {
    Event event;
    {
      std::unique_lock lk(mu_);
      cv_.wait(lk, [&] { return stopped_ || !pending_.empty(); });
      if (stopped_) return;
      event = std::move(pending_.front());
      pending_.pop_front();
    }
    try {
      post(event);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "tela serve: webhook failed id=%s (%s)\n", event.id.c_str(), e.what());
    }
  }
}

}
