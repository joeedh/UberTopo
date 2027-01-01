/* implicit/lang: what the reader limits, where its faults point, and rules in which it differs from NumPy on purpose
 * (plan 2026-12-31-implicit-reader).
 *
 *   test_implicit_lang_limits [--stack <KB>] [--read <file>...]
 *     --stack: of the thread. The reader has to do with 512
 *     --read: reads programs instead, and prints the fault or the number of nodes */

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>

#include "litestl/tests/test_harness.h"
#include "litestl/util/alloc.h"
#include "support/implicit_program.h"
#include "support/small_stack.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/lang/read.h"

using namespace implicit_test;
using litestl::test::FailureLog;
using ubertopo::implicit::Evaluator;
using ubertopo::implicit::Model;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;

test_init;

/* Each log.finish() stands in a test_assert: the test_assert inside of it can set the result of another file of this
 * group, since the linker keeps only one copy of the function. */

namespace {

using std::to_string;

/** The end of a program for which only the lines before it matter. */
const std::string kSdf = "def sdf(p):\n    return sphere(p, 1)\n";

std::string times(const std::string &text, int count)
{
  std::string all;
  for (int i = 0; i < count; i++) {
    all += text;
  }
  return all;
}

struct Read {
  bool ok = false;
  ReadFault fault;
  ModelText text;
  double milliseconds = 0;
};

Read read(const std::string &program)
{
  Read r;
  const auto start = std::chrono::steady_clock::now();
  r.ok = read_model(program, {1e-6}, r.text, r.fault);
  r.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  return r;
}

/** Whether the program is refused, and the fault has these words. @p line: 0 if any will do. */
void check_refused(
    FailureLog &log, const std::string &name, const std::string &program, const char *words, int line = 0)
{
  const Read r = read(program);
  log.count_case();
  log.check(!r.ok && strstr(r.fault.text.c_str(), words) && (line == 0 || r.fault.line == line) &&
                r.text.formula.nodes.size() == 0,
            [&] {
              fprintf(stderr,
                      "%s: %s line %d, column %d: %s\n  expected line %d: %s",
                      name.c_str(),
                      r.ok ? "is read" : "refused",
                      r.fault.line,
                      r.fault.column,
                      r.fault.text.c_str(),
                      line,
                      words);
            });
}

/* ---- limits ---- */

struct Limit {
  const char *name;
  int most; /* what is still possible */
  std::string (*program)(int);
  const char *words; /* of the fault above it */
};

std::string sines(int count)
{
  /* x*i and its sine and the sum: the numbers i are nodes too */
  return "def sdf(p):\n    d = p[:, 2]\n    for i in range(2, " + to_string(count + 2) +
         "):\n        d = d + np.sin(p[:, 0]*i)\n    return d\n";
}

const Limit kLimits[] = {
    {"bytes of text", 40000, [](int n) { return kSdf + "#" + times("x", n - int(kSdf.size()) - 1); }, "at most 40000"},
    {"elements of a range", 5000, [](int n) { return "a = range(" + to_string(n) + ")\n" + kSdf; }, "at most 5000"},
    {"elements of a joined list",
     5000,
     [](int n) {
       return "a = [i for i in range(4000)]\nb = a + [i for i in range(" + to_string(n - 4000) + ")]\n" + kSdf;
     },
     "at most 5000"},
    {"elements of a comprehension",
     5000,
     [](int n) {
       return "a = [i for j in range(2) for i in range(4000) if i + 4000*j < " + to_string(n) + "]\n" + kSdf;
     },
     "at most 5000"},
    {"appended elements",
     5000,
     [](int n) {
       return "a = []\nfor j in range(2):\n    for i in range(4000):\n        if i + 4000*j < " + to_string(n) +
              ":\n            a.append(i)\n" + kSdf;
     },
     "at most 5000"},
    {"elements with +=",
     5000,
     [](int n) {
       return "a = [i for i in range(4000)]\na += [i for i in range(" + to_string(n - 4000) + ")]\n" + kSdf;
     },
     "at most 5000"},
    {"arguments with *",
     5000,
     [](int n) {
       return "a = [i for i in range(4000)]\nb = max(*a, *[i for i in range(" + to_string(n - 4000) + ")])\n" + kSdf;
     },
     "at most 5000"},
    {"elements of an array",
     5000,
     [](int n) {
       return "a = np.array([[i] for i in range(50)]) * np.array([i for i in range(" + to_string(n / 50) + ")])\n" +
              kSdf;
     },
     "at most 5000"},
    {"columns",
     64,
     [](int n) {
       return "def sdf(p):\n    return np.sum(np.stack([p[:, 0]*i for i in range(" + to_string(n) +
              ")], axis=1), axis=1)\n";
     },
     "at most 64"},
    {"calls",
     40,
     [](int n) { return "def f(n):\n    return 0 if n == 1 else f(n - 1)\na = f(" + to_string(n) + ")\n" + kSdf; },
     "more than 40 calls"},
    {"nesting in the text",
     100,
     [](int n) { return "a = " + times("(", n - 1) + "1" + times(")", n - 1) + "\n" + kSdf; },
     "nested"},
};

/** The largest number in [low, high] whose program is read. The program of @p low has to be. */
template <typename F> int border(int low, int high, const F &program)
{
  while (low < high) {
    const int middle = low + (high - low + 1) / 2;
    if (read(program(middle)).ok) {
      low = middle;
    }
    else {
      high = middle - 1;
    }
  }
  return low;
}

void print_border(const char *name, int most, const std::string &at, const std::string &above)
{
  const Read a = read(at), b = read(above);
  printf("%s: %d in %.1f ms, one more is refused in %.1f ms: %s\n",
         name,
         most,
         a.milliseconds,
         b.milliseconds,
         b.fault.text.c_str());
}

void test_limits()
{
  FailureLog log("limits");
  for (const Limit &limit : kLimits) {
    const int step = !strcmp(limit.name, "elements of an array") ? 50 : 1;
    const Read r = read(limit.program(limit.most));
    log.count_case();
    log.check(r.ok, [&] { fprintf(stderr, "%d %s: %s", limit.most, limit.name, r.fault.text.c_str()); });
    check_refused(log, limit.name, limit.program(limit.most + step), limit.words);
    print_border(limit.name, limit.most, limit.program(limit.most), limit.program(limit.most + step));
  }

  /* Steps. The exact number isn't part of the language, but it has to be near a million. */
  const auto passes = [](int n) {
    return "for i in range(" + to_string(n / 1000) + "):\n    for j in range(1000):\n        pass\nfor i in range(" +
           to_string(n % 1000) + "):\n    pass\n" + kSdf;
  };
  const int most_passes = border(1, 2000000, passes);
  log.check(most_passes > 200000 && most_passes < 1000000, [&] { fprintf(stderr, "%d passes", most_passes); });
  check_refused(log, "steps", passes(most_passes + 1), "1000000 steps");
  print_border("passes of a loop", most_passes, passes(most_passes), passes(most_passes + 1));

  /* Nodes: for each sine a constant, a product, a sine and a sum, and with them x, y, z, the overlap and the root. */
  const int most_sines = border(1, 10000, sines);
  log.check(most_sines >= 4990 && most_sines <= 5000, [&] { fprintf(stderr, "%d sines", most_sines); });
  check_refused(log, "nodes", sines(most_sines + 1), "20000 calculations");
  print_border("sines", most_sines, sines(most_sines), sines(most_sines + 1));

  /* Numbers: a cone has 4 for each of its balls. */
  const auto balls = [](int n) {
    return "def sdf(p):\n    d = p[:, 2]\n    r = [1 for i in range(1000)]\n    for k in range(" +
           to_string(n / 1000 + 1) + "):\n        n = min(1000, " + to_string(n) +
           " - 1000*k)\n        if n > 1:\n"
           "            d = union(d, sweep(p, [(i, k, 0) for i in range(n)], r[:n]))\n    return d\n";
  };
  const int most_balls = border(1000, 40000, balls);
  log.check(most_balls > 24900 && most_balls <= 25000, [&] { fprintf(stderr, "%d balls", most_balls); });
  check_refused(log, "numbers", balls(most_balls + 1), "100000 numbers");
  print_border("balls of sweeps", most_balls, balls(most_balls), balls(most_balls + 1));
  test_assert(log.finish());
}

/* ---- nesting, which needs the stack ---- */

/** Programs whose nesting comes from calls: each function has expressions or blocks inside each other and then calls
 * itself. @p n: how many levels in all, roughly. */
struct Nested {
  const char *name;
  const char *before, *after; /* around the call, as often as fits */
};

const Nested kNested[] = {
    {"signs", "-(", ")"},
    {"sums", "(1 + ", ")"},
    {"powers", "(1**", ")"},
    {"comparisons", "(0 < ", ")"},
    {"both", "(1 and ", ")"},
    {"not", "(not ", ")"},
    {"choices", "(1 if n < 0 else ", ")"},
    {"lists", "[", "][0]"},
    {"calls of the library", "max(0, ", ")"},
    {"calls of np", "np.maximum(0, ", ")"},
    {"calls with *", "max(*[0, ", "])"},
    {"indices", "[0, 0, 0][0 * ", "]"},
    {"slices", "len([0, 0][0 * ", ":])"},
    {"comprehensions", "[", " for i in range(1)][0]"},
    {"loops in comprehensions", "[i for i in [", "]][0]"},
    {"arrays", "np.array([", "])[0]"},
};

std::string nested_call(const Nested &nested, int levels, int calls)
{
  return "def f(n):\n    if n == 0:\n        return 0\n    return " + times(nested.before, levels) + "f(n - 1)" +
         times(nested.after, levels) + "\na = f(" + to_string(calls) + ")\n" + kSdf;
}

std::string nested_blocks(int levels, int calls)
{
  std::string text = "def f(n):\n";
  for (int i = 0; i < levels; i++) {
    text += times(" ", i + 1) + (i % 2 ? "for i in range(1):\n" : "if n > 0:\n");
  }
  return text + times(" ", levels + 1) + "return f(n - 1)\na = f(" + to_string(calls) + ")\n" + kSdf;
}

void test_nesting()
{
  FailureLog log("nesting");
  int most_seen = 0;
  const auto try_all = [&](const char *name, const auto &program) {
    int read_count = 0, refused = 0;
    /* Few levels in many calls, and many levels in few. Some are too deep and some aren't. */
    for (const int levels : {1, 3, 10, 30, 45, 90}) {
      for (const int calls : {1, 2, 3, 4, 6, 10, 20, 39}) {
        const Read r = read(program(levels, calls));
        r.ok ? read_count++ : refused++;
        most_seen = r.ok ? std::max(most_seen, levels * calls) : most_seen;
        log.count_case();
        log.check(r.ok || strstr(r.fault.text.c_str(), "nested"),
                  [&] { fprintf(stderr, "%s, %d levels, %d calls: %s", name, levels, calls, r.fault.text.c_str()); });
      }
    }
    log.check(read_count > 0 && refused > 0,
              [&] { fprintf(stderr, "%s: %d are read, %d refused", name, read_count, refused); });
  };
  for (const Nested &nested : kNested) {
    try_all(nested.name, [&](int levels, int calls) { return nested_call(nested, levels, calls); });
  }
  try_all("blocks", nested_blocks);

  /* The parser alone, far above its limit */
  for (const char *open : {"(", "[", "-", "not ", "f(", "a[", "1 if 1 else ", "2**", "[1 for i in ", "(1, "}) {
    const int count = std::min(4000, 39000 / int(strlen(open)));
    check_refused(log, open, "a = " + times(open, count) + "\n" + kSdf, "nested", 1);
  }
  check_refused(log, "chain", "a = 1\nb = a" + times("[0]", 4000) + "\n" + kSdf, "nested");
  for (const char *chain : {" + 1", " if 1 else 1", " and 1", " < 1", ", 1"}) {
    const Read r = read("a = 1" + times(chain, 3000) + "\n" + kSdf);
    log.count_case();
    log.check(r.ok || strstr(r.fault.text.c_str(), "nested"),
              [&] { fprintf(stderr, "chain of%s: line %d: %s", chain, r.fault.line, r.fault.text.c_str()); });
  }
  printf("nesting: up to %d levels were read\n", most_seen);
  test_assert(log.finish());
}

/* ---- work that a short text can ask for ---- */

const char *kHeavy[] = {
    /* lists that contain themselves, or each other many times */
    "a = [1]\na.append(a)\nb = a == a\n",
    "a = [1]\na.append(a)\nb = [1]\nb.append(b)\nc = a == b\n",
    "a = [1]\na.append(a)\nb = np.array(a)\n",
    "a = []\na.append(a)\nb = np.array(a)\n",
    "a = []\na.append(a)\nb = max(a)\n",
    "a = []\na.append(a)\nb = np.max(a, axis=0)\n",
    "a = []\na.append(a)\nb = a + 1\n",
    "a = []\na.append(a)\nb = a*2.5\n",
    "a = []\na.append(a)\nb = -a\n",
    "a = []\na.append(a)\nb = np.sin(a)\n",
    "a = []\na.append(a)\nb, = a\n",
    "a = []\na.append(a)\n(b, c) = a\n",
    "a = []\na.append(a)\nb = box(a, a, a, a)\n",
    "a = []\na.append(a)\nb = union(*a)\n",
    "a = []\na.append(a)\nb = a(1)\n",
    "a = []\na.append(a)\nfor b in a:\n    a.append(a)\n",
    "a = [1, 2]\nb = [1, 2]\nfor i in range(60):\n    a = [a, a]\n    b = [b, b]\nc = a == b\n",
    "a = [1, 2]\nfor i in range(60):\n    a = [a, a]\nc = np.array(a)\n",
    "a = [1, 2]\nfor i in range(60):\n    a = (a, a)\nc = np.sum(a)\n",
    "a = [1]\nb = [1]\nfor i in range(150000):\n    a = [a]\n    b = [b]\nc = a == b\n",
    "a = [1]\nb = [1]\nfor j in range(30):\n    for i in range(5000):\n        a = [a]\n        b = [b]\nc = a == b\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = a == a[:]\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = np.array(a)\n",
    "a = np.array([i for i in range(5000)])\nfor i in range(5000):\n    b = a*a\n",
    "a = np.array([i for i in range(5000)])\nfor i in range(5000):\n    b = np.sum(a)\n",
    "a = np.array([i for i in range(5000)])\nfor i in range(5000):\n    b = a[:]\n",
    "a = np.array([i for i in range(5000)])\nfor i in range(5000):\n    b = a @ a\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = a[:]\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = max(a)\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = max(*a)\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = sum(a)\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = enumerate(a)\n",
    "a = [i for i in range(5000)]\nfor i in range(5000):\n    b = zip(a, a, a, a, a, a)\n",
    "for i in range(5000):\n    for j in range(5000):\n        b = range(5000)\n",
    "for i in range(5000):\n    b = [1 for i in range(5000) for j in range(5000) if 0]\n",
    "a = []\nfor i in range(5000):\n    a += a + [1]\n",
    "a = [1]\nfor i in a:\n    a.append(i)\n",
    "def f(n):\n    return f(n) + f(n)\na = f(1)\n",
    "def f(n):\n    if n:\n        f(n - 1)\n        f(n - 1)\nf(38)\n",
    "a = 10.0\nfor i in range(100):\n    a = a*a\n",
    "a = 10**15\nfor i in range(20):\n    a = a*a\n",
    "a = 999999999999999*999999999999999*999999999999999*-9 // 7 % 5\n",
    "a = -10**15 // -1 - 10**15*10**15\n",
    "a = range(10**15)\n",
    "a = range(-10**15, 10**15, 10**15)\n",
    "a = [1, 2, 3][-10**15:10**15:10**15]\n",
    "a = [1, 2, 3][10**15]\n",
};

/** The body of sdf(p). */
const char *kHeavyOnPoints[] = {
    "    a = np.stack([p[:, 0]*i for i in range(64)], axis=1)\n    for i in range(5000):\n        a = np.sin(a) + i\n  "
    "  return a[:, 0]\n",
    "    m = np.array([[i*j % 7 for i in range(64)] for j in range(64)])\n    a = np.stack([p[:, 0] for i in "
    "range(64)], axis=1)\n"
    "    for i in range(100):\n        a = a @ m\n    return a[:, 0]\n",
    "    q = [(i, i*i % 71) for i in range(4900)]\n    d = p[:, 0]\n    for i in range(100):\n        d = union(d, "
    "extrude(p, q, i + 1))\n"
    "    return d\n",
    "    d = p[:, 0]\n    for i in range(300000):\n        d = d*1\n    return d\n",
    "    d = p[:, 0]\n    for i in range(100):\n        for j in range(2000):\n            d = np.minimum(d, sphere(p, "
    "3))\n    return d\n",
    "    a = [p[:, 0]]\n    a.append(a)\n    return np.min(a, axis=0)\n",
    "    a = [p[:, 0]]\n    a.append(a)\n    return np.stack(a, axis=1)\n",
    "    a = []\n    a.append(a)\n    return a\n",
    "    a = [p, p]\n    for i in range(100):\n        a = [a, a]\n    return a + 1\n",
    "    return p[:, 0]**1000 + p[:, 1]**999 + p[:, 2]**-1000\n",
    "    return (p*p*p*p*p*p*p)[:, 0]\n",
};

void test_heavy_work()
{
  FailureLog log("heavy work");
  double slowest = 0;
  int refused = 0, count = 0;
  const auto run = [&](const std::string &program) {
    const Read r = read(program);
    count++;
    refused += !r.ok;
    slowest = std::max(slowest, r.milliseconds);
    log.count_case();
    log.check(r.ok || (r.fault.text.size() > 0 && r.fault.text.size() < 1000 && r.fault.line > 0),
              [&] { fprintf(stderr, "line %d: %s\n%s", r.fault.line, r.fault.text.c_str(), program.c_str()); });
    if (r.milliseconds > 200) {
      printf("%.0f ms (%s)\n%s", r.milliseconds, r.fault.text.c_str(), program.c_str());
    }
  };
  for (const char *lines : kHeavy) {
    run(lines + kSdf);
  }
  for (const char *body : kHeavyOnPoints) {
    run(std::string("def sdf(p):\n") + body);
  }
  /* long names, and many of them */
  std::string names, uses = "for i in range(5000):\n    a = [";
  for (int i = 0; i < 1500; i++) {
    names += "n" + to_string(i) + " = " + to_string(i) + "\n";
    uses += "n" + to_string(i) + ", ";
  }
  run(names + uses + "]\n" + kSdf);
  run(names + "a = " + times("q", 9000) + "\n" + kSdf);
  run(names + "a = n1501\n" + kSdf);
  run("a = '" + times("q", 30000) + "'\nfor i in range(5000):\n    for j in range(5000):\n        b = a == a\n" + kSdf);
  run("a = '" + times("q", 30000) + "'\nb = a + 1\n" + kSdf);
  const std::string long_name = times("N", 19000);
  run("def f(" + long_name + "=1): 0\nfor i in range(5000):\n    for j in range(5000):\n        f(" + long_name + "=2)\n" +
      kSdf);
  run("a = 0." + times("1", 30000) + "e-5\nb = " + times("9", 200) + "\n" + kSdf);
  printf("heavy work: %d programs, %d are refused, slowest %.0f ms\n", count, refused, slowest);
  test_assert(slowest < 5000); /* about 0.1 s in Release. The rest is for sanitizers and busy machines. */
  test_assert(log.finish());
}

/* ---- faults ---- */

struct Wrong {
  const char *program;
  int line;
  const char *words;
};

/** The decisions of the plan's "Rules settled while making the test data", and some faults of each kind. */
const Wrong kWrong[] = {
    {"def sdf(p):\n    return p[:, 0]*((p[:, 1] > 0) & 1)\n", 2, "both sides"},
    {"def sdf(p):\n    return p[:, 0]*((p[:, 1] > 0) | p[:, 0])\n", 2, "both sides"},
    {"a = (1 < 2) & 1\n", 1, "both sides"},
    {"def sdf(p):\n    return p[:, 0] % p[:, 1]\n", 2, "%"},
    {"def sdf(p):\n    return 2**p[:, 1]\n", 2, "exponent"},
    {"a = np.mod(1, 0)\n", 1, "zero"},
    {"a = 1/0\n", 1, "division by zero"},
    {"a = 1 % 0\n", 1, "zero"},
    {"a = (-8)**(1/3)\n", 1, ""},
    {"def sdf(p):\n    return sphere(p, 1)*np.log(0)\n", 2, ""},
    {"a = np.exp(1000)\n", 1, "too large"},
    {"for i in range(2):\n    pass\nelse:\n    pass\n", 3, "else"},
    {"a = [1, 2][0.5]\n", 1, "whole"},
    {"a = range(2.5)\n", 1, "whole"},
    {"def f(a, a):\n    return a\n", 1, "`a`"},
    {"def f(a):\n    return a\nb = f(1, a=2)\n", 3, "`a` twice"},
    {"def f(a):\n    return a\nb = f()\n", 3, "needs `a`"},
    {"def f(a):\n    return a\nb = f(1, 2)\n", 3, "`f` got 2 arguments, but has at most 1: a"},
    {"while 1:\n    pass\n", 1, "while"},
    {"a = 1\n  b = 2\n", 2, "ndent"},
    {"def sdf(p):\n    if p[:, 0] > 0:\n        return 1\n", 2, "np.where"},
    {"def sdf(p):\n    return np.sin(p[:, 0]))\n", 2, ")"},
    {"def sdf(p):\n    return p[:, 0] + q\n", 2, "`q`"},
    {"def sdf(p):\n    return spere(p, 1)\n", 2, "`sphere`"},
    {"def sdf(p):\n    return np.tanh(p[:, 0])\n", 2, "np.exp"},
    {"def sdf(p):\n    return p[:, 0] + p\n", 2, "[:, None]"},
    {"def sdf(p):\n    return np.min(p)\n", 2, "axis"},
    {"def sdf(p):\n    return box(p, 1, -2, 3)\n", 2, "`sy` can't be negative"},
    {"def sdf(p):\n    return p\n", 0, "3 columns"},
    {"def sdf(p):\n    return 1\n", 0, "depend"},
    {"def sdf(p):\n    d = p[:, 0]\n", 0, "return"},
    {"def sdf(p):\n    return p[:, 0] > 1\n", 0, "condition"},
    {"def sdf(p):\n    return p[:, 0]*0\n", 0, "all points"},
    {"def sdf():\n    return 1\n", 1, "argument"},
    {"a = 1\n", 0, "sdf"},
    {"", 0, "sdf"},
    /* no columns: one column with nothing */
    {"def sdf(p):\n    a = p[:, :1] + []\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    a = p[:, :1]*np.array([])\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    a = p[:, :1] > []\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    a = np.maximum(p[:, :1], [])\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    a = np.where(p[:, :1] > 0, [], [])\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    a = np.clip(p[:, :1], [], 1)\n    return p[:, 0]\n", 2, "no columns"},
    {"def sdf(p):\n    return p[:, :1] @ np.array([[]])\n", 2, "no columns"},
    {"def sdf(p):\n    return p @ np.array([[], [], []])\n", 2, "no columns"},
    /* whole numbers that aren't exact any more */
    {"a = 9223372036854775807*10 % 7\n", 1, "2**63 - 1"},
    {"a = 2**70 // 3\n", 1, "2**63 - 1"},
    {"a = np.mod(np.array([1e17]), 10)\n", 1, "2**63 - 1"},
    {"a = [1, 2][2**62]\n", 1, "out of range"},
    {"a = range(2**62)\n", 1, "large"},
    {"def f(q):\n    return 1/(q - 1)\ndef g(q):\n    return f(q)\na = g(1)\n",
     2,
     "(called from line 4, which is called from line 5)"},
};

void test_faults()
{
  FailureLog log("faults", 40);
  for (const Wrong &wrong : kWrong) {
    std::string program = wrong.program;
    if (program.size() > 8 && program.find("sdf") == std::string::npos) {
      program += kSdf;
    }
    check_refused(log, wrong.program, program, wrong.words, wrong.line);
  }
  std::string original;
  test_assert(read_text(std::string(UT_IMPLICIT_LANG_DATA_DIR) + "/programs/q1D_original.py", original));
  const Read r = read(original);
  printf("q1D_original: line %d, column %d: %s\n", r.fault.line, r.fault.column, r.fault.text.c_str());
  check_refused(log, "q1D_original", original, "at most 5000");
  log.check(r.fault.line > 1, [&] { fprintf(stderr, "q1D_original: line %d", r.fault.line); });
  test_assert(log.finish());
}

/* ---- values that differ from NumPy's on purpose ---- */

struct Rule {
  const char *expression;
  double value; /* at x = 2, y = 3, z = -1 */
};

const Rule kRules[] = {
    /* what functions return isn't a condition, so + adds */
    {"np.maximum(x > 0, y > 0) + (y > 0)", 2},
    {"np.where(x > 0, y > 0, z > 0) + (y > 0)", 2},
    {"np.abs(x > 0) + (y > 0)", 2},
    {"np.max([x > 0, y > 0], axis=0) + (y > 0)", 2},
    /* two conditions */
    {"(x > 0) + (y > 0)", 1},
    {"(x > 0) + (1 < 2)", 1},
    {"(x > 0)*(y > 0)*5", 5},
    {"((1 < 2) + (2 < 3))*x", 4},
    {"(~(1 < 2))*x", 0},
    {"np.array([1 < 2])[0]*x + 1", 3},
    /* whole numbers above 2^63 - 1 are decimal ones */
    {"x*(10**20/10**18)", 200},
    {"x*(2**63/2**62)", 4},
    {"x*((-2)**63/2**62)", -4},
    {"x*(10**20 > 9223372036854775807)", 2},
    /* 0 and -0 are different nodes */
    {"np.arctan2(np.where(x > 5, 0.0, -0.0), x - 3)", -0x1.921fb54442d18p+1},
    /* += gives the name a new value */
    {"changed(x) + x", 5},
};

void test_own_rules()
{
  FailureLog log("rules of its own");
  for (const Rule &rule : kRules) {
    const Read r = read(std::string("def changed(a):\n    b = a\n    b += 1\n    return b\ndef sdf(p):\n    x, y, z = "
                                    "p[:, 0], p[:, 1], p[:, 2]\n"
                                    "    return x*1 + (") +
                        rule.expression + ")\n");
    log.count_case();
    double v = 0;
    Model model;
    if (r.ok && !model.build(r.text.formula)) {
      const double x = 2, y = 3, z = -1;
      Evaluator evaluator(model);
      evaluator.values(model.graph(), &x, &y, &z, 1, &v);
    }
    log.check(r.ok && std::fabs(v - (2 + rule.value - 1e-6)) < 1e-12,
              [&] { fprintf(stderr, "%s: %g, not %g. %s", rule.expression, v - 2, rule.value, r.fault.text.c_str()); });
  }
  test_assert(log.finish());
}

void read_file(const char *name)
{
  std::string program;
  if (!read_text(name, program)) {
    printf("%s: no such file\n", name);
    return;
  }
  const Read r = read(program);
  if (r.ok) {
    printf("%s: %d nodes\n", name, int(r.text.formula.nodes.size()));
  }
  else {
    printf("%s: line %d, column %d: %s\n", name, r.fault.line, r.fault.column, r.fault.text.c_str());
  }
}

void test_all()
{
  const size_t before = litestl::alloc::getMemorySize();
  test_limits();
  test_nesting();
  test_heavy_work();
  test_faults();
  test_own_rules();
  test_assert(litestl::alloc::getMemorySize() == before);
}

} // namespace

int main(int argc, char **argv)
{
  int kilobytes = 512, i = 1;
  if (argc > 2 && !strcmp(argv[1], "--stack")) {
    kilobytes = atoi(argv[2]);
    i = 3;
  }
  const bool files = i < argc && !strcmp(argv[i], "--read");
  auto body = [&] {
    if (!files) {
      test_all();
    }
    for (int file = i + 1; file < argc; file++) {
      read_file(argv[file]);
    }
  };
  test_assert(run_on_small_stack(size_t(kilobytes) * 1024, body));
  return test_end();
}
