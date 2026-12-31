#pragma once

/** \file
 * Reads tests/data/implicit/<name>.txt: the graph of a model, reference values, and how many cubes the Python version
 * counted. The text has one node on each line: its name, its arguments, and for a constant its value, for a mark the
 * number of the part, for pow the exponent, or for a shape the count of its numbers and the numbers. */

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/formula.h"

namespace implicit_test {

using litestl::util::Vector;
using ubertopo::implicit::Formula;
using ubertopo::implicit::Op;

inline constexpr const char *kModelNames[] = {"q1C", "q1D", "q2C", "q2D", "q3C", "q3D",
                                              "q4C", "q4D", "q5C", "q5D", "q6C", "q6D"};

/** Of one unit of a model, as its task stated it. The files don't have it. */
inline double meters_per_unit(std::string_view model)
{
  return model.starts_with("p") ? 0.001 : model.starts_with("q2") || model.starts_with("q6") ? 1 : 0.01;
}

struct CubeLevel {
  int32_t cells = 0; /* cells along a cube's edge */
  int64_t cubes = 0, kept = 0;
};

struct ModelFile {
  std::string name;
  double lo[3], hi[3]; /* the space of the model */
  double cell = 0;
  Formula formula;
  Vector<double> x, y, z, value; /* the reference points */
  Vector<CubeLevel> levels;

  /** The largest coordinate, for tolerances. */
  double size() const
  {
    double most = 0;
    for (int i = 0; i < 3; i++) {
      most = std::fmax(most, std::fmax(std::fabs(lo[i]), std::fabs(hi[i])));
    }
    return most;
  }
};

/** The grid of the counting part (docs/plans/2026-12-30-implicit-speed-test.md). */
struct SampleGrid {
  double origin[3];
  double cell;
  int32_t cells[3];
};

inline SampleGrid sample_grid(const ModelFile &model, int divide)
{
  SampleGrid grid;
  grid.cell = model.cell / divide;
  for (int i = 0; i < 3; i++) {
    grid.origin[i] = model.lo[i] - 1.5037 * grid.cell;
    grid.cells[i] = int32_t(std::ceil((model.hi[i] + 1.5 * grid.cell - grid.origin[i]) / grid.cell)) + 1;
  }
  return grid;
}

namespace detail {

class Words {
public:
  /** @p text has to stay alive as long as this. */
  explicit Words(const std::string &text) : at_(text.c_str()) {}
  explicit Words(std::string &&text) = delete;

  /** The next word, also across lines. Empty at the end. */
  std::string_view word()
  {
    while (*at_ == ' ' || *at_ == '\n' || *at_ == '\r') {
      at_++;
    }
    const char *begin = at_;
    while (*at_ && *at_ != ' ' && *at_ != '\n' && *at_ != '\r') {
      at_++;
    }
    return {begin, size_t(at_ - begin)};
  }
  bool expect(std::string_view what)
  {
    return word() == what;
  }
  bool number(double &v)
  {
    const std::string s(word());
    char *end = nullptr;
    v = strtod(s.c_str(), &end);
    return !s.empty() && *end == 0;
  }
  bool integer(int32_t &v)
  {
    const std::string s(word());
    char *end = nullptr;
    v = int32_t(strtol(s.c_str(), &end, 10));
    return !s.empty() && *end == 0;
  }

private:
  const char *at_;
};

inline bool read_node(Words &words, Formula &formula)
{
  Op op;
  int32_t arg[3] = {-1, -1, -1};
  if (!ubertopo::implicit::op_from_name(words.word(), op)) {
    return false;
  }
  for (int i = 0; i < ubertopo::implicit::argument_count(op); i++) {
    if (!words.integer(arg[i])) {
      return false;
    }
  }
  int32_t count = ubertopo::implicit::has_one_number(op) ? 1 : 0;
  if (ubertopo::implicit::is_shape(op) && !words.integer(count)) {
    return false;
  }
  Vector<double> numbers;
  for (int32_t i = 0; i < count; i++) {
    double v;
    if (!words.number(v)) {
      return false;
    }
    numbers.append(v);
  }
  formula.add(op, arg[0], arg[1], arg[2], {numbers.data(), numbers.size()});
  return true;
}

} // namespace detail

/** False if the file is missing or isn't what is expected. @p folder ends without a slash. */
inline bool read_model(const char *folder, const char *name, ModelFile &model)
{
  FILE *file = fopen((std::string(folder) + "/" + name + ".txt").c_str(), "rb");
  if (!file) {
    return false;
  }
  std::string text;
  char part[4096];
  while (const size_t n = fread(part, 1, sizeof(part), file)) {
    text.append(part, n);
  }
  fclose(file);

  detail::Words words(text);
  bool ok = words.expect("graph") && words.expect("1") && words.expect(name) && words.expect("space");
  model.name = name;
  for (int i = 0; i < 6; i++) {
    ok = ok && words.number(i < 3 ? model.lo[i] : model.hi[i - 3]);
  }
  int32_t nodes = 0, root = 0, points = 0;
  ok = ok && words.expect("cell") && words.number(model.cell);
  ok = ok && words.expect("nodes") && words.integer(nodes) && words.expect("root") && words.integer(root);
  for (int32_t i = 0; ok && i < nodes; i++) {
    ok = detail::read_node(words, model.formula);
  }
  model.formula.root = root;
  ok = ok && words.expect("points") && words.integer(points);
  for (int32_t i = 0; ok && i < points; i++) {
    double v[4];
    for (double &a : v) {
      ok = ok && words.number(a);
    }
    model.x.append(v[0]);
    model.y.append(v[1]);
    model.z.append(v[2]);
    model.value.append(v[3]);
  }
  ok = ok && words.expect("cubes");
  while (ok) {
    const std::string word(words.word());
    if (word.empty()) {
      break;
    }
    CubeLevel level;
    char *end = nullptr;
    level.cells = int32_t(strtol(word.c_str(), &end, 10));
    ok = *end == ':';
    level.cubes = ok ? strtoll(end + 1, &end, 10) : 0;
    ok = ok && *end == ':';
    level.kept = ok ? strtoll(end + 1, &end, 10) : 0;
    ok = ok && *end == 0;
    model.levels.append(level);
  }
  return ok && model.levels.size() > 0;
}

} // namespace implicit_test
