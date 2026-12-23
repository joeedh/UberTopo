/* proc/: texts that nobody meant to write. Reading one may fail, and must not crash, recurse without
 * end or take memory or time out of proportion. */

#include "support/proc_rig.h"

#include <chrono>

using namespace ubertopo::test;

static void add(std::string &s, const std::string &text)
{
  s += text;
}
static std::string num(int64_t v)
{
  return std::to_string(v);
}

/* Reads a text that may be wrong. If it is accepted, writing it has to give the same bytes. */
static bool probe(const std::string &text, const OpTable &t)
{
  Loaded a = load(text, t);
  if (!a.ok) {
    UT_CHECK(a.error.code != ErrorCode::None && a.error.message.size() > 0);
    return false;
  }
  UT_CHECK(a.error.code == ErrorCode::None);
  UT_CHECK(view(write_graph(a.program, t, a.layout).text) == text);
  return true;
}

static std::string sample_values(const Loaded &a, const OpTable &t)
{
  Random rng(6);
  const RunValues v = random_values(a.program, t, a.layout, rng);
  return std::string(view(write_values(a.program, t, a.layout, v, hash_graph_text(kSampleGraph))));
}

static void test_truncated()
{
  const OpTable t = make_table();
  const std::string text = kSampleGraph;
  const Loaded a = load(text, t);
  for (size_t n = 0; n < text.size(); n++) {
    const Loaded cut = load(std::string_view(text).substr(0, n), t);
    UT_CHECK(!cut.ok && cut.error.code == ErrorCode::Truncated);
  }
  const std::string values = sample_values(a, t);
  for (size_t n = 0; n < values.size(); n++) {
    RunValues v;
    Error error;
    UT_CHECK(!read_values(std::string_view(values).substr(0, n), a.program, t, a.layout, hash_graph_text(text),
                          Limits(), v, error));
    UT_CHECK(error.code != ErrorCode::None && error.message.size() > 0);
  }
}

static std::string mutated(std::string s, Random &rng)
{
  for (int n = 1 + rng.below(3); n > 0 && !s.empty(); n--) {
    const size_t at = size_t(rng.below(int(s.size())));
    const size_t line = s.rfind('\n', at) + 1; /* npos + 1 is 0 */
    const size_t end = s.find('\n', at);
    const size_t length = (end == std::string::npos ? s.size() : end + 1) - std::min(line, at);
    switch (rng.below(6)) {
    case 0:
      s[at] = char(rng.below(256));
      break;
    case 1:
      s.erase(at, size_t(rng.below(20)));
      break;
    case 2:
      s.insert(at, s.substr(size_t(rng.below(int(s.size()))), size_t(rng.below(20))));
      break;
    case 3:
      s.insert(line, s.substr(std::min(line, at), length));
      break;
    case 4:
      s.erase(std::min(line, at), length);
      break;
    default: /* another digit: a link to something else */
      for (size_t i = at; i < s.size(); i++) {
        if (s[i] >= '0' && s[i] <= '9') {
          s[i] = char('0' + rng.below(10));
          break;
        }
      }
    }
  }
  return s;
}

static void test_mutated()
{
  const OpTable t = make_table();
  const Loaded a = load(kSampleGraph, t);
  const std::string values = sample_values(a, t);
  Random rng(7);
  int accepted = 0;
  for (int i = 0; i < 8000; i++) {
    accepted += probe(mutated(kSampleGraph, rng), t);
    Program p = random_program(t, rng);
    Layout layout;
    Error error;
    UT_CHECK(check(p, t, Limits(), layout, error));
    accepted += probe(mutated(std::string(view(write_graph(p, t, layout).text)), rng), t);

    RunValues v;
    const std::string text = mutated(values, rng);
    if (read_values(text, a.program, t, a.layout, hash_graph_text(kSampleGraph), Limits(), v, error)) {
      UT_CHECK(view(write_values(a.program, t, a.layout, v, hash_graph_text(kSampleGraph))) == text);
    }
    else {
      UT_CHECK(error.code != ErrorCode::None && error.message.size() > 0);
    }
  }
  printf("%d of 16000 mutated graphs were still correct\n", accepted);
  UT_CHECK(accepted > 50); /* or the test only looks at the first lines */
}

static void test_noise()
{
  const OpTable t = make_table();
  Random rng(8);
  const char *const words[] = {"ubertopo-proc", "1", "op", "def", "d1", "root", "group", "in", "out", "node", "=",
                               "value", "none", "param", "result", "end", "\"", "\\", "num.add", "float", " ", "  ",
                               "\n", "\n", "99999999999999999999", "-1", "0"};
  for (int i = 0; i < 20000; i++) {
    std::string s = rng.below(2) ? "ubertopo-proc 1\ndef d1 root\n" : "";
    for (int n = rng.below(40); n > 0; n--) {
      s += words[rng.below(int(std::size(words)))];
      s += rng.below(3) ? " " : "";
    }
    probe(s, t);
    std::string bytes;
    for (int n = rng.below(200); n > 0; n--) {
      bytes += char(rng.below(256));
    }
    probe(bytes, t);
  }
}

/* def d1, then each definition a group node of the one before it. */
static std::string nested(int count, int copies)
{
  std::string s = "ubertopo-proc 1\n";
  for (int d = 1; d <= count; d++) {
    add(s, "def d" + num(d) + (d == count ? " root\n" : " group\n"));
    for (int c = 1; c <= copies && d > 1; c++) {
      add(s, "  node " + num(c) + " group d" + num(d - 1) + "\n");
    }
  }
  return s + "end\n";
}

static void test_deep()
{
  const OpTable t = make_table();
  UT_CHECK(probe(nested(65, 1), t)); /* 64 levels inside the root */
  UT_CHECK(probe(nested(65, 2), t)); /* 2^64 instances, but 65 definitions */
  UT_CHECK(load(nested(66, 1), t).error.code == ErrorCode::TooLarge);
  UT_CHECK(load(nested(100000, 1), t).error.code == ErrorCode::TooLarge);

  /* a definition that contains itself at the bottom of 100,000 */
  std::string s = nested(100000, 1);
  s = replaced(s, "def d1 group\n", "def d1 group\n  node 1 group d100000\n");
  UT_CHECK(load(s, t).error.code == ErrorCode::Recursion);
}

/* n nodes in a row, the first at the end of the chain, so a walk that recursed would go n deep. */
static std::string chain(int n, bool closed)
{
  std::string s = "ubertopo-proc 1\nop num.add 1\ndef d1 root\n";
  for (int i = 1; i <= n; i++) {
    const std::string next = i < n ? num(i + 1) + " sum" : closed ? std::string("1 sum") : std::string("value");
    add(s, "  node " + num(i) + " num.add\n    a = " + next + "\n    b = value\n");
  }
  return s + "end\n";
}

static void test_long()
{
  const OpTable t = make_table();
  UT_CHECK(probe(chain(100000, false), t));
  const Loaded a = load(chain(100000, true), t);
  UT_CHECK(a.error.code == ErrorCode::Cycle && a.error.node == 1);
  UT_CHECK(a.error.message.size() < 200);
}

static void test_limits()
{
  const OpTable t = make_table();
  Limits limits;
  limits.max_text = 100;
  UT_CHECK(load(kSampleGraph, t, limits).error.code == ErrorCode::TooLarge);
  Program p;
  Layout layout;
  Error error;
  const Loaded a = load(kSampleGraph, t);
  RunValues v;
  UT_CHECK(!read_values(sample_values(a, t), a.program, t, a.layout, hash_graph_text(kSampleGraph), limits, v, error));
  UT_CHECK(error.code == ErrorCode::TooLarge);

  auto wide = [](int n) {
    std::string s = "ubertopo-proc 1\ndef d1 group\n";
    for (int i = 1; i <= n; i++) {
      add(s, "  out " + num(i) + " float \"\"\n");
    }
    for (int i = 1; i <= n; i++) {
      add(s, "  result " + num(i) + " = value\n");
    }
    return s;
  };
  UT_CHECK(probe(wide(256) + "def d2 root\n  node 1 group d1\nend\n", t));
  UT_CHECK(load(wide(257) + "def d2 root\n  node 1 group d1\nend\n", t).error.code == ErrorCode::TooLarge);

  /* a short line for each group node, and 256 outputs for it */
  std::string s = wide(256) + "def d2 root\n";
  for (int i = 1; i <= 5000; i++) {
    add(s, "  node " + num(i) + " group d1\n");
  }
  UT_CHECK(load(s + "end\n", t).error.code == ErrorCode::TooLarge);
}

/* The most work a line can ask for: groups whose 256 outputs all depend on their 256 inputs. */
static void test_dense()
{
  const OpTable t = make_table();
  constexpr int kWide = 256, kNodes = 300;
  std::string s = "ubertopo-proc 1\nop num.add 1\ndef d1 group\n";
  for (int i = 1; i <= kWide; i++) {
    add(s, "  in " + num(i) + " float \"\"\n");
  }
  for (int i = 1; i <= kWide; i++) {
    add(s, "  out " + num(1000 + i) + " float \"\"\n");
  }
  for (int i = 1; i <= kWide; i++) {
    add(s, "  node " + num(2000 + i) + " num.add\n    a = in " + num(i) + "\n    b = " +
               (i > 1 ? num(2000 + i - 1) + " sum" : std::string("value")) + "\n");
  }
  for (int i = 1; i <= kWide; i++) {
    add(s, "  result " + num(1000 + i) + " = " + num(2000 + kWide) + " sum\n");
  }
  add(s, "def d2 root\n");
  for (int n = 1; n <= kNodes; n++) {
    add(s, "  node " + num(n) + " group d1\n");
    for (int i = 1; i <= kWide; i++) {
      add(s, "    " + num(i) + " = " + (n > 1 ? num(n - 1) + " " + num(1000 + i) : std::string("value")) + "\n");
    }
  }
  add(s, "end\n");
  UT_CHECK(probe(s, t));
}

int main()
{
  const struct {
    const char *name;
    void (*run)();
  } tests[] = {
      {"truncated", test_truncated}, {"mutated", test_mutated}, {"noise", test_noise}, {"deep", test_deep},
      {"long", test_long},           {"limits", test_limits},   {"dense", test_dense},
  };
  for (const auto &test : tests) {
    const auto start = std::chrono::steady_clock::now();
    test.run();
    const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - start;
    printf("%s: %.0f ms\n", test.name, ms.count());
  }
  return ut_test_end();
}
