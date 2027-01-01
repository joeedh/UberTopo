/* The op body.implicit: a program's text as a node of a graph (docs/plans/2026-12-31-implicit-report.md, step 1).
 * With --all N it runs every Nth program of the experiment, and nothing else. With --list FILE it runs those of a file;
 * each line has a path, the unit's number, the two corners and the detail. */

#include "support/proc_graph_maker.h"

#include "support/implicit_body.h"
#include "support/implicit_model.h"
#include "support/implicit_program.h"

#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/shape/all_ops.h"
#include "ubertopo/shape/body/body_curves.h"
#include "ubertopo/shape/implicit/implicit_ops.h"

#include <array>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::test;
using namespace ubertopo::proc;

namespace {

constexpr double kMeters[] = {1, 0.01, 0.001};

const OpTable &product_table()
{
  static const OpTable table = [] {
    OpTable t;
    string why;
    if (!shape::add_all_ops(t, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      exit(1);
    }
    return t;
  }();
  return table;
}

Value text_value(const std::string &s)
{
  Value v;
  v.type = kString;
  v.s = s.c_str();
  return v;
}

struct Settings {
  std::string text;
  int unit = 0;
  std::array<double, 3> low{-1, -1, -1}, high{1, 1, 1};
  double detail = 0.15;
};

/* A graph with the one node. Its id is 1. */
struct NodeBench : Bench {
  explicit NodeBench(const Settings &s)
  {
    table = &product_table();
    DefMaker d(*table, "d1");
    const std::string body = d.add(shape::kImplicitOp, {{"text", text_value(s.text)},
                                                        {"unit", whole(s.unit)},
                                                        {"low", vector(s.low)},
                                                        {"high", vector(s.high)},
                                                        {"detail", number(s.detail)}});
    d.out("body", body);
    d.out("string", other_output(body, "report"));
    use_defs(*this, {&d});
  }
  static Value vector(const std::array<double, 3> &at)
  {
    Value v;
    v.type = kVec3;
    std::copy(at.begin(), at.end(), v.f);
    return v;
  }
  void set_text(const std::string &text)
  {
    set("d1", 1, text_value(text), ValueSlot::Kind::Param, 0);
  }
  const shape::Body &body() const
  {
    return static_cast<const shape::Body &>(*r.outputs[0].object());
  }
  std::string report() const
  {
    return r.outputs[1].value().s.c_str();
  }
  bool refuses(const char *part)
  {
    return fails(ErrorCode::OpFailed, part);
  }
};

/* ---- the same body as without a graph ---- */

/* A triangle without ids: its corners from the smallest one on, its names, and whether there is a solid behind and in
 * front of it. */
using Triangle = std::tuple<std::array<std::array<int64_t, 3>, 3>, std::string, std::string, int, int>;

std::vector<Triangle> triangles_of(const shape::Body &body)
{
  const implicit_test::Contents contents(body);
  const shape::BodyParts &parts = contents.parts;
  const auto state = [&](ident::PersistentId space) {
    for (const implicit_test::Space &s : contents.spaces) {
      if (s.id == space) {
        return s.solid ? 2 : 1;
      }
    }
    return 0;
  };
  std::vector<Triangle> out;
  for (int f = 0; f < int(parts.faces.size()); f++) {
    std::array<std::array<int64_t, 3>, 3> at;
    for (int i = 0; i < 3; i++) {
      for (int a = 0; a < 3; a++) {
        at[i][a] = parts.vertices[int(parts.corners[3 * f + i])].at[a].raw;
      }
    }
    std::rotate(at.begin(), std::min_element(at.begin(), at.end()), at.end());
    const auto &face = parts.faces[f];
    out.push_back({at, body.classes[int(face.name)].c_str(), body.materials[int(face.material)].c_str(),
                   state(face.side[0]), state(face.side[1])});
  }
  std::sort(out.begin(), out.end());
  return out;
}

void same_as_direct(const std::string &name, const Settings &s)
{
  NodeBench b(s);
  if (!b.attempt()) {
    fprintf(stderr, "%s: %s\n", name.c_str(), b.r.error.describe().c_str());
    UT_CHECK(false);
    return;
  }
  const double cell = s.detail / 3;
  implicit::ModelText text;
  implicit::ReadFault unread;
  implicit::Model model;
  UT_CHECK(implicit::read_model(s.text, {.overlap = cell * 1e-6}, text, unread) && !model.build(text.formula));
  implicit::MeshOptions options;
  std::copy(s.low.begin(), s.low.end(), options.lo);
  std::copy(s.high.begin(), s.high.end(), options.hi);
  options.cell = cell;
  options.meters_per_unit = kMeters[s.unit];
  options.threads = 4;
  litestl::util::Vector<shape::PartNames> parts;
  for (const implicit::PartText &part : text.parts) {
    parts.append({part.name, part.material});
  }
  implicit_test::MadeBody made;
  UT_CHECK(shape::make_implicit_body(model, options, {{3, 5}, {}, {parts.data(), parts.size()}}, false, made.body,
                                     made.report, made.fault));
  const std::vector<Triangle> want = triangles_of(made.body), got = triangles_of(b.body());
  UT_CHECK(want.size() > 100 && want == got);
  shape::BodyIssue issue;
  const bool good = shape::check_body(b.body(), issue);
  if (!good) {
    fprintf(stderr, "%s: %s\n", name.c_str(), issue.text.c_str());
  }
  UT_CHECK(good);
  printf("%s: %d triangles\n%s", name.c_str(), int(got.size()), b.report().c_str());
}

const char *const kPlate = "def sdf(p):\n"
                           "    plate = part(box(p, 20, 10, 2), 'plate', 'steel')\n"
                           "    post = part(cylinder(move(p, (0, 0, 5)), 2, 10), 'post', 'oak')\n"
                           "    far = sphere(move(p, (0, 0, 20)), 3)\n"
                           "    return union(plate, post, far)\n";

const Settings kPlateSettings{kPlate, 1, {-12, -7, -3}, {12, 7, 21}, 1.5};

/* One small program, or every @p step th. */
void test_programs(int step)
{
  same_as_direct("plate", kPlateSettings);
  int number = 0;
  for (const char *name : implicit_test::kProgramNames) {
    const std::string n = name;
    if (step > 0 ? number++ % step != 0 : n != "p1C0") {
      continue;
    }
    implicit_test::ModelFile file;
    Settings s;
    if (!implicit_test::read_model(UT_IMPLICIT_DATA_DIR, name, file)) {
      UT_CHECK(n.starts_with("p2D")); /* there are no such files of these two */
      continue;
    }
    UT_CHECK(implicit_test::read_text(std::string(UT_IMPLICIT_LANG_DATA_DIR) + "/programs/" + n + ".py", s.text));
    const double meters = implicit_test::meters_per_unit(name);
    s.unit = meters == 1 ? 0 : meters == 0.01 ? 1 : 2;
    std::copy(file.lo, file.lo + 3, s.low.begin());
    std::copy(file.hi, file.hi + 3, s.high.begin());
    s.detail = 3 * file.cell;
    same_as_direct(n, s);
  }
}

void test_list(const char *path)
{
  std::string lines;
  UT_CHECK(implicit_test::read_text(path, lines));
  std::string_view rest = lines, line;
  while (implicit_test::next_line(rest, line)) {
    Settings s;
    const std::string file = implicit_test::next_word(line);
    UT_CHECK(implicit_test::read_text(file, s.text));
    s.unit = implicit_test::next_whole(line);
    for (double &v : s.low) {
      v = implicit_test::next_number(line);
    }
    for (double &v : s.high) {
      v = implicit_test::next_number(line);
    }
    s.detail = implicit_test::next_number(line);
    same_as_direct(file, s);
  }
}

/* ---- ids ---- */

/* The ids of the faces of a body, by their triangles. */
std::map<Triangle, ident::PersistentId> ids_of(const shape::Body &body)
{
  const implicit_test::Contents contents(body);
  std::map<Triangle, ident::PersistentId> out;
  for (const auto &face : contents.parts.faces) {
    const int f = int(&face - contents.parts.faces.data());
    std::array<std::array<int64_t, 3>, 3> at;
    for (int i = 0; i < 3; i++) {
      for (int a = 0; a < 3; a++) {
        at[i][a] = contents.parts.vertices[int(contents.parts.corners[3 * f + i])].at[a].raw;
      }
    }
    std::rotate(at.begin(), std::min_element(at.begin(), at.end()), at.end());
    out[{at, "", "", 0, 0}] = face.id;
  }
  return out;
}

void test_ids()
{
  const auto balls = [](const char *radius) {
    return std::string("def sdf(p):\n"
                       "    a = part(sphere(move(p, (-0.5, 0, 0)), 0.3), 'left', 'steel')\n"
                       "    b = part(sphere(move(p, (0.5, 0, 0)), ") +
           radius + "), 'right', 'steel')\n    return union(a, b)\n";
  };
  NodeBench b({balls("0.3")});
  b.run_ok();
  const auto before = ids_of(b.body());
  std::set<ident::PersistentId> all;
  for (const auto &[triangle, id] : before) {
    all.insert(id);
  }
  UT_CHECK(all.size() == before.size());

  b.set_text(balls("0.35"));
  b.run_ok();
  int left = 0, same = 0;
  for (const auto &[triangle, id] : ids_of(b.body())) {
    if (std::get<0>(triangle)[2][0] < 0) {
      left++;
      const auto it = before.find(triangle);
      same += it != before.end() && it->second == id;
    }
  }
  UT_CHECK(left > 100 && same == left);

  /* The same text again is found in the cache. */
  b.set_text(balls("0.3"));
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && ids_of(b.body()) == before);
}

/* ---- the report ---- */

/* All lines of two reports. What the tests compare here has to be the same with every compiler. By hand the plate has a
 * surface of 507.4 cm2, the post of 125.7 and the cut ball of 100.5, and all three a volume of 596.9 cm3. */
void test_report()
{
  NodeBench b(kPlateSettings);
  b.run_ok();
  const std::string want =
      "Built with cells of 0.5 cm for a detail of 1.5 cm. Gaps, walls and ridges thinner than 0.75 cm are uncertain.\n"
      "Size: x from -9.998 to 9.998, y from -5.005 to 5.005, z from -1.001 to 21 cm.\n"
      "Volume: 598.4 cm3, with 6400 triangles.\n"
      "2 separate solid pieces, 0 closed hollows inside.\n"
      "The pieces after the largest:\n"
      "- volume 84.18 cm3, x from -3.015 to 3.015, y from -3.015 to 3.015, z from 16.98 to 21 cm\n"
      "Named parts:\n"
      "- plate (steel): surface 507.8 cm2, x from -9.998 to 9.998, y from -5.005 to 5.005, z from -1.001 to 1.001 cm\n"
      "- post (oak): surface 126.2 cm2, x from -2.014 to 2.014, y from -2.014 to 2.014, z from 1.001 to 9.998 cm\n"
      "- without a name: surface 101.1 cm2, x from -3.015 to 3.015, y from -3.015 to 3.015, z from 16.98 to 21 cm\n"
      "WARNING: the shape reaches the border of its space and is cut off there.\n";
  if (b.report() != want) {
    fprintf(stderr, "the report is:\n%s", b.report().c_str());
  }
  UT_CHECK(b.report() == want);
  const auto bounds = [](const shape::Body &body, int axis) {
    int64_t most = 0;
    for (const auto &v : implicit_test::Contents(body).parts.vertices) {
      most = std::max<int64_t>(most, v.at[axis].raw);
    }
    return double(most) / 8192;
  };
  UT_CHECK(std::fabs(bounds(b.body(), 0) - 0.1) < 0.0002);

  /* A hollow ball, and something that the cells can't show. */
  NodeBench hollow({"def sdf(p):\n"
                    "    shell = cut(sphere(p, 0.8), sphere(p, 0.5))\n"
                    "    return union(shell, box(move(p, (0.9, 0.9, 0.9)), 0.1, 0.1, 0.004))\n"});
  hollow.run_ok();
  const std::string said = hollow.report();
  const bool found = said.find("1 separate solid piece, 1 closed hollow inside.\nClosed hollows:\n- volume 0.5") !=
                         std::string::npos &&
                     said.find("WARNING: something may be missing because it is smaller than a cell, at 1 place. The "
                               "largest lies between (0.8") != std::string::npos &&
                     said.find("Named parts") == std::string::npos;
  if (!found) {
    fprintf(stderr, "the report is:\n%s", said.c_str());
  }
  UT_CHECK(found);
}

/* ---- errors ---- */

const std::string kBall = "def sdf(p):\n    return sphere(p, 0.5)\n";

void test_errors()
{
  const auto with = [](const std::string &text) { return Settings{text}; };
  UT_CHECK(NodeBench(with("")).refuses("the program has to define a function `sdf(p)`"));
  UT_CHECK(NodeBench(with("def sdf(p):\n    return spere(p, 0.5)\n")).refuses("line 2, column 12: "));

  Settings s = with(kBall);
  s.detail = 0;
  UT_CHECK(NodeBench(s).refuses("detail has to be a number above 0; input detail"));
  s.detail = 0.001;
  UT_CHECK(
      NodeBench(s).refuses("smaller than 6 steps of the grid of a body (0.733 mm). A cell is a third of the detail"));
  s = with(kBall);
  s.high = {-2, 1, 1};
  UT_CHECK(NodeBench(s).refuses("the space of the model is empty"));
  UT_CHECK(NodeBench(with("def sdf(p):\n    return sphere(p, 0.5) + 3\n")).refuses("there is no surface"));
  UT_CHECK(NodeBench(with("def sdf(p):\n"
                          "    d = sphere(p, 0.5)\n"
                          "    return d + 0.01*np.log(p[:, 2] + 0.2)\n"))
               .refuses("line 3: the formula gives no number at a point in the space of the model. The place is ("));

  /* A detail that is too small names one that works. A body has an id for each triangle and each vertex. */
  s = with(kBall);
  s.detail = 0.03;
  NodeBench fine(s);
  fine.options.limits.max_ids = 40000;
  UT_CHECK(fine.refuses("too many triangles") && fine.refuses("A detail of about "));
  const std::string said = fine.r.error.describe().c_str();
  s.detail = strtod(said.c_str() + said.find("about ") + 6, nullptr);
  NodeBench fits(s);
  fits.options.limits.max_ids = 40000;
  UT_CHECK(s.detail > 0.03 && s.detail < 0.15 && fits.attempt());
}

/* What the commands ask before they change a document. */
void test_check()
{
  const auto check = [](const shape::ImplicitSettings &s) {
    string why;
    return shape::check_implicit(s, why) ? std::string() : std::string(why.c_str());
  };
  UT_CHECK(check({kBall}) == "");
  UT_CHECK(check({"def sdf(p):\n    return spere(p, 1)\n"}).starts_with("line 2, column 12: "));
  UT_CHECK(check({.text = kBall, .detail = 0}) == "detail has to be a number above 0");
  UT_CHECK(check({.text = kBall, .detail = NAN}) == "detail has to be a number above 0");
  UT_CHECK(check({.text = kBall, .low = {0, 0, 1}}).starts_with("low has to be below high"));
}

void test_table()
{
  OpTable empty;
  string why;
  UT_CHECK(!shape::add_implicit_ops(empty, why) && why.size() > 0);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--list")) {
    test_list(argv[2]);
    return ut_test_end();
  }
  const int step = argc == 3 && !strcmp(argv[1], "--all") ? atoi(argv[2]) : 0;
  test_programs(step);
  if (step <= 0) {
    test_ids();
    test_report();
    test_errors();
    test_check();
    test_table();
  }
  return ut_test_end();
}
