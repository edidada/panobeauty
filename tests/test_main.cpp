#include <cstdio>
#include <exception>
#include <string>

#include "panobeauty/accelerator/compute.h"
#include "test_framework.hpp"

int main(int argc, char** argv) {
  const std::string filter = argc > 1 ? argv[1] : std::string();

  // Core unit tests assert exact CPU arithmetic. GPU parity is covered by the
  // dedicated compute tests, which request ComputeBackend::Gpu explicitly.
  panobeauty::Compute::set_backend(panobeauty::ComputeBackend::Cpu);

  std::size_t passed = 0;
  std::size_t failed = 0;
  std::size_t skipped = 0;

  for (const pb_test::TestCase& tc : pb_test::registry()) {
    const std::string full_name = tc.suite + "." + tc.name;
    if (!filter.empty() && full_name.find(filter) == std::string::npos) {
      ++skipped;
      continue;
    }

    const std::size_t failures_before = pb_test::stats().failures;
    std::printf("[ RUN  ] %s\n", full_name.c_str());
    try {
      tc.fn();
    } catch (const std::exception& e) {
      pb_test::report_failure(__FILE__, __LINE__, std::string("uncaught exception: ") + e.what());
    } catch (...) {
      pb_test::report_failure(__FILE__, __LINE__, "uncaught unknown exception");
    }

    if (pb_test::stats().failures == failures_before) {
      ++passed;
      std::printf("[  OK  ] %s\n", full_name.c_str());
    } else {
      ++failed;
      std::printf("[ FAIL ] %s\n", full_name.c_str());
    }
  }

  std::printf("\n%zu passed, %zu failed, %zu skipped (%zu checks, %zu failed checks)\n", passed,
              failed, skipped, pb_test::stats().checks, pb_test::stats().failures);

  return (failed == 0 && pb_test::stats().failures == 0) ? 0 : 1;
}