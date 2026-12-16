#pragma once

#include <algorithm>
#include <cstddef>
#include <thread>
#include <vector>

namespace panobeauty::detail {

/// Number of worker threads used by the native CPU backend.
inline unsigned hardware_threads() noexcept {
  static const unsigned value = []() noexcept {
    unsigned n = std::thread::hardware_concurrency();
    if (n == 0) {
      n = 4;
    }
    if (n > 32) {
      n = 32;
    }
    return n;
  }();
  return value;
}

/// Runs fn(begin_row, end_row) over disjoint row ranges on a small thread
/// group. Row ranges are computed deterministically, so every pixel gets the
/// exact same arithmetic as in a serial run. Small workloads stay serial to
/// avoid thread startup overhead.
template <typename Fn>
void parallel_for_rows(int rows, std::size_t work_per_row, Fn&& fn) {
  if (rows <= 0) {
    return;
  }
  const std::size_t total = static_cast<std::size_t>(rows) * work_per_row;
  unsigned threads = hardware_threads();
  if (threads <= 1 || rows < 4 || total < 32768U) {
    fn(0, rows);
    return;
  }
  threads = std::min<unsigned>(threads, static_cast<unsigned>(rows));
  const int chunk = (rows + static_cast<int>(threads) - 1) / static_cast<int>(threads);
  std::vector<std::thread> workers;
  workers.reserve(threads - 1);
  for (unsigned t = 1; t < threads; ++t) {
    const int begin = static_cast<int>(t) * chunk;
    if (begin >= rows) {
      break;
    }
    const int end = std::min(rows, begin + chunk);
    workers.emplace_back([&fn, begin, end]() { fn(begin, end); });
  }
  fn(0, std::min(rows, chunk));
  for (std::thread& worker : workers) {
    worker.join();
  }
}

}  // namespace panobeauty::detail