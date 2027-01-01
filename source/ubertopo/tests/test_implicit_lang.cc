/* implicit/lang: programs, compared with real Python and with the prototype (plan 2026-12-31-implicit-reader).
 *
 *   test_implicit_lang [--random <file>]    --random: only the programs in a file that random_programs.py wrote */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "litestl/tests/test_harness.h"
#include "litestl/util/hash.h"
#include "support/implicit_model.h"
#include "support/implicit_program.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/implicit/lang/run.h"

using namespace implicit_test;
using litestl::test::FailureLog;
using ubertopo::implicit::check;
using ubertopo::implicit::Evaluator;
using ubertopo::implicit::Model;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;
namespace lang = ubertopo::implicit::lang;

test_init;

/* Each log.finish() stands in a test_assert: the test_assert inside of it can set the result of another file of this
 * group, since the linker keeps only one copy of the function. */

namespace {

const std::string kFolder = UT_IMPLICIT_LANG_DATA_DIR;

void print_fault(const ReadFault &fault)
{
  fprintf(stderr, "line %d, column %d: %s", fault.line, fault.column, fault.text.c_str());
}

/* ---- Python's rules: the value of `result` ---- */

/** Whether @p value is what the words of @p expected say, which get used up. */
bool matches(const lang::Value &value, std::string_view &expected)
{
  using Kind = lang::Value::Kind;
  const std::string word = next_word(expected);
  const auto close = [](double a, double b) { return std::fabs(a - b) <= 1e-14 * std::max(1.0, std::fabs(b)); };
  if (word == "none") {
    return value.is(Kind::none);
  }
  if (word == "true" || word == "false") {
    return value.is(Kind::truth) && value.truth == (word == "true");
  }
  if (word == "whole" || word == "np_whole") {
    const double number = next_number(expected);
    return (value.is(Kind::whole) || (word == "np_whole" && value.is(Kind::number))) && value.as_number() == number;
  }
  if (word == "decimal") {
    return value.is(Kind::number) && close(value.number, next_number(expected));
  }
  if (word == "tuple" || word == "list") {
    if (!value.is(word == "tuple" ? Kind::tuple : Kind::list) || value.list->count != next_whole(expected)) {
      return false;
    }
    for (int32_t i = 0; i < value.list->count; i++) {
      if (!matches(value.list->items[i], expected)) {
        return false;
      }
    }
    return true;
  }
  if (word != "array" || !value.is(Kind::array)) {
    return false;
  }
  const lang::Array &array = *value.array;
  if (array.dimensions != next_whole(expected)) {
    return false;
  }
  for (int i = 0; i < array.dimensions; i++) {
    if (array.size[i] != next_whole(expected)) {
      return false;
    }
  }
  if ((next_word(expected) == "truth") != (array.type == lang::NumberType::truth)) {
    return false;
  }
  for (int32_t i = 0; i < array.count(); i++) {
    if (!close(array.data[i], next_number(expected))) {
      return false;
    }
  }
  return true;
}

void test_python_rules()
{
  FailureLog log("Python's rules", 30);
  ProgramPoints points;
  Vector<ProgramCase> cases;
  test_assert(read_cases(kFolder + "/python_rules.txt", points, cases));
  int refused = 0;
  for (const ProgramCase &c : cases) {
    lang::Memory memory;
    Vector<lang::Token> tokens;
    lang::Syntax syntax;
    ReadFault fault;
    lang::Context context(memory, 0, fault);
    lang::Value value;
    const bool ok = lang::tokenize(c.text, memory, tokens, fault) && lang::parse(tokens, memory, syntax, fault) &&
                    lang::run_lines(context, syntax, "result", value);
    log.count_case();
    if (!ok) {
      refused++;
      log.check(c.open(), [&] {
        fprintf(stderr, "%s: ", c.name.c_str());
        print_fault(fault);
      });
      continue;
    }
    std::string_view expected = c.value;
    log.check(matches(value, expected), [&] {
      const auto found = lang::describe(value);
      fprintf(stderr, "%s: found %s, not%s\n%s", c.name.c_str(), found.c_str(), c.value.c_str(), c.text.c_str());
    });
  }
  printf("Python's rules: %d cases, %d of the open ones are refused\n", int(cases.size()), refused);
  test_assert(log.finish());
}

/* ---- values of sdf(p) ---- */

/** NumPy's `maximum` and `where` of two conditions are conditions, so that `+ (z > 0)` after them is "or". The plan
 * decided that functions return numbers ("Rules settled while making the test data"). test_implicit_lang_limits has the
 * values. */
bool differs_from_numpy(const ProgramCase &c)
{
  return c.name == "condition_44" || c.name == "condition_45";
}

/** Reads a program and compares the values. @p tolerance: by the size of the value, or if @p size isn't 0, by that.
 * @p worst: the largest difference in this measure. */
void check_program(FailureLog &log, const ProgramCase &c, const ProgramPoints &points, double tolerance, double size,
                   double &worst, ModelText &out)
{
  ReadFault fault;
  log.count_case();
  if (!read_model(c.text, {c.overlap}, out, fault)) {
    log.check(c.open(), [&] {
      fprintf(stderr, "%s: ", c.name.c_str());
      print_fault(fault);
    });
    return;
  }
  const auto error = check(out.formula);
  Model model;
  log.check(!error && !model.build(out.formula) && out.lines.size() == out.formula.nodes.size(),
            [&] { fprintf(stderr, "%s: the formula is wrong: %s", c.name.c_str(), error ? error.message : ""); });
  if (error) {
    return;
  }
  Evaluator evaluator(model);
  for (size_t i = 0; i < c.at.size(); i++) {
    const int32_t p = c.at[i];
    double v;
    evaluator.values(model.graph(), &points.x[p], &points.y[p], &points.z[p], 1, &v);
    v += c.overlap;
    const double off = std::fabs(v - c.values[i]) / (size > 0 ? size : std::max(1.0, std::fabs(c.values[i])));
    worst = std::max(worst, off);
    if (!(off <= tolerance)) {
      log.check(false, [&] {
        fprintf(stderr,
                "%s at %g %g %g: %.17g, not %.17g\n%s",
                c.name.c_str(),
                points.x[p],
                points.y[p],
                points.z[p],
                v,
                c.values[i],
                c.text.c_str());
      });
      return;
    }
  }
}

void test_cases(const std::string &path, const char *name, double tolerance)
{
  FailureLog log(name, 30);
  ProgramPoints points;
  Vector<ProgramCase> cases;
  test_assert(read_cases(path, points, cases));
  double worst = 0;
  size_t most_nodes = 0;
  for (const ProgramCase &c : cases) {
    if (differs_from_numpy(c)) {
      continue;
    }
    ModelText text;
    check_program(log, c, points, tolerance, 0, worst, text);
    most_nodes = std::max(most_nodes, text.formula.nodes.size());
  }
  printf(
      "%s: %d programs, largest difference %.1e, at most %d nodes\n", name, int(cases.size()), worst, int(most_nodes));
  test_assert(log.finish());
}

/* ---- the 24 programs ---- */

uint64_t hash_formula(uint64_t hash, const ModelText &text)
{
  const auto add = [&](uint64_t v) { hash = litestl::hash::mixHash(hash ^ v); };
  for (const Formula::Node &node : text.formula.nodes) {
    add(uint64_t(node.op));
    for (const int32_t a : node.arg) {
      add(uint32_t(a));
    }
    add(uint64_t(node.number_count));
  }
  for (const double v : text.formula.numbers) {
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    add(bits);
  }
  for (const int32_t line : text.lines) {
    add(uint32_t(line));
  }
  return hash;
}

void test_saved_programs()
{
  FailureLog log("the 24 programs");
  uint64_t hash = 0;
  double worst = 0, slowest = 0;
  for (const char *name : kProgramNames) {
    SavedProgram saved;
    test_assert(read_program(kFolder, name, saved));
    ModelText text;
    double off = 0;
    check_program(log, saved.program, saved.points, 1e-9, saved.size, off, text);
    hash = hash_formula(hash, text);
    worst = std::max(worst, off);

    double fastest = 1e9;
    for (int i = 0; i < 3; i++) {
      ModelText again;
      ReadFault fault;
      const auto start = std::chrono::steady_clock::now();
      read_model(saved.program.text, {saved.program.overlap}, again, fault);
      fastest = std::min(fastest,
                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    slowest = std::max(slowest, fastest);
    ModelFile traced; /* the prototype's graph, which was made in another way */
    const bool found = implicit_test::read_model(UT_IMPLICIT_DATA_DIR, name, traced);
    printf("%s: largest difference %.1e of the model's size, %d nodes (traced: %d), read in %.2f ms\n", name, off,
           int(text.formula.nodes.size()), found ? int(traced.formula.nodes.size()) : 0, fastest);
  }
  printf("The 24 programs: largest difference %.1e, slowest %.2f ms, hash 0x%016llx\n", worst, slowest,
         (unsigned long long)hash);
  test_assert(log.finish());
  /* The same with every compiler. It changes if the nodes, their order, a constant or a line does. */
  test_assert(hash == 0x1dadef3f7d1c4c02ull);
}

/** The programs in docs/implicit-language.md, which stand between lines of three backquotes. */
void test_manual()
{
  FailureLog log("the manual's examples");
  std::string file;
  test_assert(read_text(UT_IMPLICIT_MANUAL, file));
  std::string_view rest = file;
  int count = 0;
  for (size_t begin; (begin = rest.find("```")) != std::string_view::npos;) {
    rest.remove_prefix(begin + 3);
    const size_t end = std::min(rest.find("```"), rest.size());
    ModelText text;
    ReadFault fault;
    const bool ok = read_model(rest.substr(0, end), {1e-6}, text, fault);
    log.count_case();
    log.check(ok, [&] { fprintf(stderr, "example %d, line %d: %s", count + 1, fault.line, fault.text.c_str()); });
    rest.remove_prefix(std::min(end + 3, rest.size()));
    count++;
  }
  test_assert(log.finish());
  test_assert(count >= 5);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--random")) {
    test_cases(argv[2], "random programs", 1e-11);
    return test_end();
  }
  test_python_rules();
  test_cases(kFolder + "/point_rules.txt", "point rules", 1e-12);
  test_cases(kFolder + "/random_programs.txt", "random programs", 1e-11);
  test_saved_programs();
  test_manual();
  return test_end();
}
