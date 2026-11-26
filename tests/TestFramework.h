#pragma once
// Tiny dependency-free test harness.
#include <cmath>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace npbtest
{
struct Test
{
  std::string name;
  std::function<void()> fn;
};
inline std::vector<Test>& registry()
{
  static std::vector<Test> r;
  return r;
}
struct Registrar
{
  Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};
struct Failure
{
  std::string msg;
};
inline int& checks()
{
  static int c = 0;
  return c;
}
} // namespace npbtest

#define NPB_CAT2(a, b) a##b
#define NPB_CAT(a, b) NPB_CAT2(a, b)
#define TEST(name)                                                                     \
  static void name();                                                                  \
  static npbtest::Registrar NPB_CAT(reg_, name)(#name, name);                          \
  static void name()

#define CHECK(cond)                                                                    \
  do                                                                                   \
  {                                                                                    \
    ++npbtest::checks();                                                               \
    if (!(cond))                                                                       \
    {                                                                                  \
      std::ostringstream _o;                                                           \
      _o << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed";                \
      throw npbtest::Failure{_o.str()};                                                \
    }                                                                                  \
  } while (0)

#define CHECK_NEAR(a, b, tol)                                                          \
  do                                                                                   \
  {                                                                                    \
    ++npbtest::checks();                                                               \
    const double _a = (a), _b = (b);                                                   \
    if (!(std::fabs(_a - _b) <= (tol)))                                                \
    {                                                                                  \
      std::ostringstream _o;                                                           \
      _o << __FILE__ << ":" << __LINE__ << ": " #a " = " << _a << ", expected " << _b  \
         << " +/- " << (tol);                                                          \
      throw npbtest::Failure{_o.str()};                                                \
    }                                                                                  \
  } while (0)
