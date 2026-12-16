#pragma once

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <sstream>
#include <string>
#include <vector>

// Minimal zero-dependency unit test framework (works with MSVC / GCC / Clang
// and with -Warnings-as-errors).

namespace pb_test {

struct TestCase {
  std::string suite;
  std::string name;
  void (*fn)() = nullptr;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Registrar {
  Registrar(const char* suite, const char* name, void (*fn)()) {
    registry().push_back(TestCase{suite, name, fn});
  }
};

struct Stats {
  std::size_t checks = 0;
  std::size_t failures = 0;
};

inline Stats& stats() {
  static Stats instance;
  return instance;
}

inline void report_failure(const char* file, int line, const std::string& message) {
  ++stats().failures;
  std::printf("    [FAIL] %s:%d: %s\n", file, line, message.c_str());
}

inline void check(bool condition, const char* file, int line, const char* expr) {
  ++stats().checks;
  if (!condition) {
    report_failure(file, line, std::string("check failed: ") + expr);
  }
}

template <typename A, typename B>
void check_eq(const A& a, const B& b, const char* file, int line, const char* expr_a,
              const char* expr_b) {
  ++stats().checks;
  if (!(a == b)) {
    std::ostringstream oss;
    oss << expr_a << " == " << expr_b << " (got " << a << " vs " << b << ")";
    report_failure(file, line, oss.str());
  }
}

inline void check_near(double a, double b, double eps, const char* file, int line,
                       const char* expr_a, const char* expr_b) {
  ++stats().checks;
  if (!(std::fabs(a - b) <= eps)) {
    std::ostringstream oss;
    oss << expr_a << " ~= " << expr_b << " (got " << a << " vs " << b << ", tolerance " << eps << ")";
    report_failure(file, line, oss.str());
  }
}

template <typename Exception, typename Fn>
void check_throws(Fn&& fn, const char* file, int line, const char* expr) {
  ++stats().checks;
  try {
    fn();
  } catch (const Exception&) {
    return;
  } catch (const std::exception& e) {
    report_failure(file, line, std::string(expr) + " threw unexpected std::exception: " + e.what());
    return;
  } catch (...) {
    report_failure(file, line, std::string(expr) + " threw an unexpected exception");
    return;
  }
  report_failure(file, line, std::string(expr) + " did not throw");
}

}  // namespace pb_test

#define PB_TEST(suite_name, test_name)                                                         \
  static void pb_test_##suite_name##_##test_name();                                            \
  static const ::pb_test::Registrar pb_registrar_##suite_name##_##test_name(                   \
      #suite_name, #test_name, &pb_test_##suite_name##_##test_name);                           \
  static void pb_test_##suite_name##_##test_name()

#define PB_CHECK(cond) ::pb_test::check(static_cast<bool>(cond), __FILE__, __LINE__, #cond)

#define PB_CHECK_EQ(a, b) ::pb_test::check_eq((a), (b), __FILE__, __LINE__, #a, #b)

#define PB_CHECK_NEAR(a, b, eps)                                                               \
  ::pb_test::check_near(static_cast<double>(a), static_cast<double>(b),                        \
                        static_cast<double>(eps), __FILE__, __LINE__, #a, #b)

#define PB_CHECK_THROWS(expr, ExceptionType)                                                   \
  ::pb_test::check_throws<ExceptionType>([&]() { static_cast<void>(expr); }, __FILE__, __LINE__, #expr)

#define PB_CHECK_NO_THROW(expr)                                                                \
  do {                                                                                         \
    try {                                                                                      \
      expr;                                                                                    \
      ++::pb_test::stats().checks;                                                             \
    } catch (const std::exception& e) {                                                        \
      ++::pb_test::stats().checks;                                                             \
      ::pb_test::report_failure(__FILE__, __LINE__,                                            \
                                std::string("unexpected exception: ") + e.what());             \
    }                                                                                          \
  } while (false)
