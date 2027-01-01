/* implicit/lang: reads programs on 8 threads at once. The graphs and the faults have to be those that one thread gives
 * (plan 2026-12-31-implicit-reader). */

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "litestl/tests/test_harness.h"
#include "support/implicit_program.h"
#include "ubertopo/implicit/lang/read.h"

using namespace implicit_test;
using ubertopo::implicit::Formula;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;

test_init;

namespace {

constexpr int kThreads = 8, kRounds = 12;

struct Read {
  bool ok = false;
  ModelText text;
  ReadFault fault;
};

void read(const std::string &program, Read &out)
{
  out.ok = read_model(program, {1e-6}, out.text, out.fault);
}

bool same(const Read &a, const Read &b)
{
  if (a.ok != b.ok || a.fault.line != b.fault.line || a.fault.column != b.fault.column ||
      strcmp(a.fault.text.c_str(), b.fault.text.c_str()))
  {
    return false;
  }
  const Formula &f = a.text.formula, &g = b.text.formula;
  if (f.root != g.root || f.nodes.size() != g.nodes.size() || f.numbers.size() != g.numbers.size() ||
      a.text.lines.size() != b.text.lines.size() || a.text.parts.size() != b.text.parts.size())
  {
    return false;
  }
  for (int i = 0; i < int(f.nodes.size()); i++) {
    const Formula::Node &m = f.nodes[i], &n = g.nodes[i];
    if (m.op != n.op || memcmp(m.arg, n.arg, sizeof(m.arg)) || m.first_number != n.first_number ||
        m.number_count != n.number_count)
    {
      return false;
    }
  }
  for (int i = 0; i < int(a.text.parts.size()); i++) {
    if (strcmp(a.text.parts[i].name.c_str(), b.text.parts[i].name.c_str()) ||
        strcmp(a.text.parts[i].material.c_str(), b.text.parts[i].material.c_str()))
    {
      return false;
    }
  }
  return !memcmp(f.numbers.data(), g.numbers.data(), f.numbers.size() * sizeof(double)) &&
         !memcmp(a.text.lines.data(), b.text.lines.data(), a.text.lines.size() * sizeof(int32_t));
}

void test_threads()
{
  Vector<std::string> programs;
  for (const char *name : kProgramNames) {
    SavedProgram saved;
    test_assert(read_program(UT_IMPLICIT_LANG_DATA_DIR, name, saved));
    programs.append(saved.program.text);
  }
  programs.append("def sdf(p):\n    return part(union(part(sphere(p, 1), 'a', 'steel', 1), p[:, 0]), 'b', 'wood')\n");
  /* faults: unknown names, a call inside a call, and text that isn't a program */
  programs.append("def sdf(p):\n    return spere(p, 1)\n");
  programs.append("def f(a):\n    return 1/a\ndef sdf(p):\n    return f(0)\n");
  programs.append("def sdf(p)");

  const int count = int(programs.size());
  Vector<Read> alone;
  alone.resize(programs.size());
  int faults = 0;
  for (int i = 0; i < count; i++) {
    read(programs[i], alone[i]);
    faults += !alone[i].ok;
  }
  test_assert(faults == 3);
  test_assert(!same(alone[0], alone[1]) && !same(alone[count - 1], alone[count - 2]));

  std::atomic<int> waiting = kThreads, different = 0;
  Vector<std::thread> threads;
  for (int t = 0; t < kThreads; t++) {
    threads.append(std::thread([&, t] {
      waiting--;
      while (waiting > 0) {
      }
      for (int k = 0; k < kRounds * count; k++) {
        /* At first all threads read the same program, then each goes through them with steps of its own. */
        const int i = k < count ? k : (k * (2 * t + 1) + t) % count;
        Read own;
        read(programs[i], own);
        different += !same(own, alone[i]);
      }
    }));
  }
  for (std::thread &thread : threads) {
    thread.join();
  }
  printf("%d programs read %d times on %d threads, %d differed\n", count, kThreads * kRounds * count, kThreads,
         different.load());
  test_assert(different == 0);
}

} // namespace

int main(int argc, char **argv)
{
  test_threads();
  return test_end();
}
