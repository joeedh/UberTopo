/* implicit/lang: the 24 programs with every kind of small damage (plan 2026-12-31-implicit-reader, "Damaged texts").
 *
 * Each text is cut off at each byte, and each character, word and line is removed, doubled and swapped with the next
 * one. The reader has to give a formula that the evaluator takes, or a text about a place in the program.
 *
 *   test_implicit_lang_damage [--long | --every <n>]
 *     --long: all of them
 *     --every: one of n. Without arguments n is 199, which takes 1 s, and 10 s under a sanitizer */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "litestl/tests/test_harness.h"
#include "litestl/util/alloc.h"
#include "support/implicit_program.h"
#include "support/small_stack.h"
#include "ubertopo/implicit/lang/read.h"

using namespace implicit_test;
using litestl::test::FailureLog;
using ubertopo::implicit::check;
using ubertopo::implicit::FormulaError;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::Op;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;

test_init;

namespace {

struct Range {
  size_t begin, end;
};

bool in_word(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/** Characters, words (names, numbers and single signs) and lines with their ends. */
enum class Unit { character, word, line };

Vector<Range> split(std::string_view text, Unit unit)
{
  Vector<Range> all;
  for (size_t i = 0; i < text.size();) {
    size_t end = i + 1;
    if (unit == Unit::word && in_word(text[i])) {
      while (end < text.size() && in_word(text[end])) {
        end++;
      }
    }
    else if (unit == Unit::line) {
      end = std::min(text.find('\n', i), text.size() - 1) + 1;
    }
    if (unit != Unit::word || (text[i] != ' ' && text[i] != '\n')) {
      all.append({i, end});
    }
    i = end;
  }
  return all;
}

/** Calls @p use with each damaged text and what was done to it. */
template <typename Use> void damage(const std::string &text, const Use &use)
{
  const std::string_view all = text;
  std::string made;
  const auto build = [&](std::initializer_list<std::string_view> parts) {
    made.clear();
    for (const std::string_view part : parts) {
      made += part;
    }
  };
  for (size_t i = 0; i < text.size(); i++) {
    use("cut off", i, [&] { return build({all.substr(0, i)}), std::string_view(made); });
  }
  const char *const names[3][3] = {{"character removed", "character doubled", "characters swapped"},
                                   {"word removed", "word doubled", "words swapped"},
                                   {"line removed", "line doubled", "lines swapped"}};
  for (const Unit unit : {Unit::character, Unit::word, Unit::line}) {
    const Vector<Range> ranges = split(all, unit);
    const auto part = [&](const Range &r) { return all.substr(r.begin, r.end - r.begin); };
    for (int i = 0; i < int(ranges.size()); i++) {
      const Range &one = ranges[i];
      const std::string_view before = all.substr(0, one.begin), after = all.substr(one.end);
      const char *const *name = names[int(unit)];
      use(name[0], one.begin, [&] { return build({before, after}), std::string_view(made); });
      use(name[1], one.begin, [&] {
        const char *space = unit == Unit::word ? " " : "";
        return build({before, part(one), space, part(one), after}), std::string_view(made);
      });
      if (i + 1 < int(ranges.size())) {
        const Range &next = ranges[i + 1];
        use(name[2], one.begin, [&] {
          const std::string_view between = all.substr(one.end, next.begin - one.end);
          return build({before, part(next), between, part(one), all.substr(next.end)}), std::string_view(made);
        });
      }
    }
  }
}

/** In bytes, or -1 if there is no such line. */
int length_of_line(std::string_view text, int line)
{
  for (; line > 1; line--) {
    const size_t end = text.find('\n');
    if (end == std::string_view::npos) {
      return -1;
    }
    text.remove_prefix(end + 1);
  }
  return int(text.substr(0, text.find('\n')).size());
}

/** What is wrong with the result, or null. */
const char *problem(std::string_view program, bool ok, const ModelText &text, const ReadFault &fault)
{
  if (ok) {
    if (check(text.formula)) {
      return "the formula is wrong";
    }
    if (text.lines.size() != text.formula.nodes.size()) {
      return "there isn't a line for each node";
    }
    const int lines = int(std::count(program.begin(), program.end(), '\n')) + 1;
    for (int i = 0; i < int(text.lines.size()); i++) {
      const bool of_p = text.formula.nodes[i].op <= Op::z;
      if (of_p ? text.lines[i] != 0 : text.lines[i] < 1 || text.lines[i] > lines) {
        return "a node belongs to a line that isn't there";
      }
    }
    return nullptr;
  }
  if (fault.text.size() < 10 || fault.text.size() > 1000) {
    return "the text of the fault is too short or too long";
  }
  for (const char c : std::string_view(fault.text.c_str())) {
    if (uint8_t(c) < 32) {
      return "the text of the fault has a control character";
    }
  }
  if (fault.line == 0) {
    return fault.column == 0 ? nullptr : "a column without a line";
  }
  const int length = length_of_line(program, fault.line);
  return length < 0                                           ? "the fault's line isn't there" :
         fault.column < 1 || fault.column > length + 1 ? "the fault's column isn't there" :
                                                                nullptr;
}

void test_damage(int stride)
{
  FailureLog log("damaged texts");
  int64_t number = 0, count = 0, read = 0;
  double slowest = 0;
  const auto now = [] { return std::chrono::steady_clock::now(); };
  const auto start = now();
  for (const char *name : kProgramNames) {
    SavedProgram saved;
    test_assert(read_program(UT_IMPLICIT_LANG_DATA_DIR, name, saved));
    damage(saved.program.text, [&](const char *what, size_t at, const auto &make) {
      if (number++ % stride != 0) {
        return;
      }
      const std::string_view program = make();
      ModelText text;
      ReadFault fault;
      const auto before = now();
      const bool ok = read_model(program, {}, text, fault);
      slowest = std::max(slowest, std::chrono::duration<double, std::milli>(now() - before).count());
      log.count_case();
      count++;
      read += ok;
      const char *wrong = problem(program, ok, text, fault);
      log.check(!wrong, [&] {
        fprintf(stderr, "%s, %s at byte %d: %s (%d:%d: %s)", name, what, int(at), wrong, fault.line, fault.column,
                fault.text.c_str());
      });
    });
  }
  printf("%lld damaged texts in %.1f s, slowest %.1f ms. %lld could be read.\n", (long long)count,
         std::chrono::duration<double>(now() - start).count(), slowest, (long long)read);
  test_assert(count > 1000 && read > count / 20 && read < count);
  test_assert(log.finish());
}

} // namespace

int main(int argc, char **argv)
{
  const bool all = argc > 1 && !strcmp(argv[1], "--long"), some = argc > 2 && !strcmp(argv[1], "--every");
  const int stride = all ? 1 : some ? std::max(atoi(argv[2]), 1) : 199;
  const auto before = litestl::alloc::getMemorySize();
  auto body = [&] { test_damage(stride); };
  test_assert(run_on_small_stack(512 * 1024, body));
  test_assert(litestl::alloc::getMemorySize() == before);
  return test_end();
}
