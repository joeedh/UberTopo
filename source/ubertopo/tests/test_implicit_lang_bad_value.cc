/* implicit/lang: the line whose calculation isn't finite at a point (plan 2026-12-31-implicit-reader). */

#include <cstdio>
#include <string>

#include "litestl/tests/test_harness.h"
#include "ubertopo/implicit/eval/graph.h"
#include "ubertopo/implicit/lang/read.h"

using litestl::test::FailureLog;
using ubertopo::implicit::line_of_bad_value;
using ubertopo::implicit::Model;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;

test_init;

namespace {

/* Every program begins with these lines. */
const char *const kBefore = "def sdf(p):\n"
                            "    x, y, z = p[:, 0], p[:, 1], p[:, 2]\n";

struct Case {
  const char *program; /* from line 3 */
  double at[3];
  int line;
};

constexpr Case kCases[] = {
    /* finite */
    {"    return np.sqrt(x)\n", {4, 0, 0}, 0},
    {"    return x - 1\n", {0, 0, 0}, 0},
    /* one bad calculation */
    {"    return np.sqrt(x)\n", {-1, 0, 0}, 3},
    {"    d = np.log(x)\n    e = d + y\n    return np.abs(e)*2\n", {-1, 0, 0}, 3},
    {"    a = y + 1\n    b = a/x\n    return b - 1\n", {0, 0, 0}, 4},
    /* 0/0, and infinities that give NaN only later: the first line that isn't finite counts */
    {"    a = x/y\n    return a - 1\n", {0, 0, 0}, 3},
    {"    a = 1/x\n    b = 1/x\n    c = a + 1\n    return c - b\n", {0, 0, 0}, 3},
    {"    a = np.exp(x)\n    b = np.exp(y)\n    return a - b\n", {1000, 1000, 0}, 3},
    /* a guarded root before a logarithm: the root is bad too, but nobody looks at it */
    {"    r = np.where(x < 3, np.sqrt(9 - x*x), 0)\n    s = np.log(y)\n    return r + s\n", {5, -1, 0}, 4},
    {"    r = np.where(x < 3, np.sqrt(9 - x*x), 0)\n    s = y/z\n    return r + s\n", {5, 1, 0}, 4},
    {"    r = np.where(x < 3, np.sqrt(9 - x*x), 0)\n    return r + y\n", {5, -1, 0}, 0},
    /* the guard is wrong */
    {"    s = np.sqrt(9 - x*x)\n    r = np.where(x < 6, s, 0)\n    t = np.log(y)\n    return r + t\n", {5, 1, 0}, 3},
    {"    s = np.sqrt(9 - x*x)\n    r = np.where(x > 6, 0, s)\n    t = np.log(y)\n    return r + t\n", {5, 1, 0}, 3},
    /* both branches are bad: only the chosen one counts */
    {"    a = np.sqrt(-1 - x*x)\n    b = np.log(-1 - y*y)\n    return np.where(z > 0, a, b)\n", {0, 0, 1}, 3},
    {"    a = np.sqrt(-1 - x*x)\n    b = np.log(-1 - y*y)\n    return np.where(z > 0, a, b)\n", {0, 0, -1}, 4},
    /* a where in each branch of another */
    {"    a = np.where(x > 0,\n                 np.sqrt(-y),\n                 np.log(-y))\n"
     "    b = np.where(x > 0,\n                 1/z,\n                 np.log(z))\n"
     "    return np.where(z > 1, a, b)\n",
     {1, 1, 0},
     7},
    {"    a = np.where(x > 0,\n                 np.sqrt(-y),\n                 np.log(-y))\n"
     "    b = np.where(x > 0,\n                 1/z,\n                 np.log(z))\n"
     "    return np.where(z > 1, a, b)\n",
     {-1, 1, 2},
     5},
    /* a comparison with NaN is false. Its branch is finite, so the result is too. */
    {"    a = np.sqrt(x)\n    return np.where(a > 0, a, 1 + y)\n", {-1, 0, 0}, 0},
    /* inside functions: the line of the calculation, not of the call */
    {"    def f(a):\n        b = a + 1\n        return np.sqrt(b)\n    def g(a):\n        return f(a) + f(a - 5)\n"
     "    return g(x) + y\n",
     {1, 0, 0},
     5},
    {"    def f(a):\n        return np.where(a > 0, np.sqrt(a), 0)\n    def g(a):\n        return 1/a\n"
     "    return f(x) + g(y)\n",
     {-1, 0, 0},
     6},
    /* A minimum hides an infinity. It hides NaN too if that is its first argument. */
    {"    a = 1/x\n    return np.minimum(a, y)\n", {0, 0, 0}, 0},
    {"    a = np.sqrt(x)\n    return np.minimum(y, a)\n", {-1, 0, 0}, 3},
    /* but np.interp doesn't hide it */
    {"    a = np.sqrt(x)\n    return np.interp(a, [0, 1, 2], [3, 1, 5])\n", {-1, 0, 0}, 3},
    /* shapes */
    {"    q = np.stack([np.sqrt(x), y, z], axis=1)\n    return sphere(q, 1)\n", {-1, 0, 0}, 3},
};

} // namespace

int main(int argc, char **argv)
{
  FailureLog log("lines of bad values", 40);
  for (const Case &c : kCases) {
    ModelText text;
    ReadFault fault;
    Model model;
    const bool ok = read_model(std::string(kBefore) + c.program, {}, text, fault) && !model.build(text.formula);
    const int line = ok ? line_of_bad_value(model, text, c.at) : -1;
    log.count_case();
    log.check(ok && line == c.line, [&] {
      fprintf(stderr, "at (%g, %g, %g) line %d instead of %d: %s\n%s", c.at[0], c.at[1], c.at[2], line, c.line,
              fault.text.c_str(), c.program);
    });
  }
  const double at[3] = {0, 0, 0};
  test_assert(line_of_bad_value(Model(), ModelText(), at) == 0);
  test_assert(log.finish());
  return test_end();
}
