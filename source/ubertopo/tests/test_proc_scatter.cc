/* proc/nodes: field.noise, random.value, random.turn, column.by_text and column.join_text
 * (docs/plans/2026-12-27-vegetation-stand/ops.md).
 *
 *   test_proc_scatter --hashes   prints the hashes that every compiler has to give, after a change
 *   test_proc_scatter --spread   prints which part of the ground lies above which value of the noise */

#include "support/scatter_bench.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}

using Given = std::map<std::string, From>;

/* The values of the op at the points, or the error. */
struct Column {
  std::string error;
  std::vector<double> values;
  Hash128 hash;
};
Column run_op(const char *op, const char *input, const std::vector<Point> &points, Given given)
{
  DefMaker d(scatter_table(), "d1");
  given.insert({input, add_points(d, points)});
  d.out("column", d.add(op, given));
  ScatterBench b(d);
  Column out;
  if (!b.attempt()) {
    out.error = b.r.error.describe().c_str();
    return out;
  }
  const Cells &cells = b.column(0).cells();
  out.hash = cells.hash();
  if (cells.type() == CellType::Float) {
    out.values = floats_of(cells);
  }
  return out;
}

/* ---- field.noise ---- */

std::vector<double> noise(const std::vector<Point> &points, double size, int octaves, int seed = 1)
{
  const Column c = run_op("field.noise", "points", points,
                          {{"seed", whole(seed)}, {"size", number(size)}, {"octaves", whole(octaves)}});
  UT_CHECK(is_text(c.error, "") && c.values.size() == points.size());
  return c.values;
}
std::string noise_error(const std::vector<Point> &points, double size, int64_t octaves)
{
  return run_op("field.noise", "points", points,
                {{"seed", whole(1)}, {"size", number(size)}, {"octaves", whole(octaves)}})
      .error;
}

/* A square grid of points around the origin that isn't in step with the cells of the noise. */
std::vector<Point> ground(int side, double step)
{
  std::vector<Point> out;
  for (int j = 0; j < side; j++) {
    for (int i = 0; i < side; i++) {
      out.push_back({(i - side / 2) * step + 0.31, (j - side / 2) * step - 0.17, ""});
    }
  }
  return out;
}
std::vector<Point> moved(std::vector<Point> points, double x, double y, double scale = 1)
{
  for (Point &p : points) {
    p.x = p.x * scale + x;
    p.y = p.y * scale + y;
  }
  return points;
}
double mean_square(const std::vector<double> &a, const std::vector<double> &b)
{
  double sum = 0;
  for (size_t i = 0; i < a.size(); i++) {
    sum += (a[i] - b[i]) * (a[i] - b[i]);
  }
  return sum / double(a.size());
}

void test_noise_values()
{
  /* 200 x 200 points and about 55 x 55 cells */
  const std::vector<Point> points = ground(200, 16.7);
  const std::vector<double> one = noise(points, 60, 1), two = noise(points, 60, 2);
  double low = 0, high = 0, mean = 0;
  int middle = 0;
  for (const double v : one) {
    low = std::min(low, v);
    high = std::max(high, v);
    mean += v / double(one.size());
    middle += std::fabs(v) < 0.155;
  }
  UT_CHECK(low >= -0.7072 && low < -0.55 && high <= 0.7072 && high > 0.55 && std::fabs(mean) < 0.02);
  UT_CHECK(middle > 0.4 * double(one.size()) && middle < 0.6 * double(one.size()));

  /* the second octave is added to the first and has half its height, and its own cells */
  std::vector<double> second;
  double most = 0;
  for (size_t i = 0; i < one.size(); i++) {
    second.push_back(two[i] - one[i]);
    most = std::max(most, std::fabs(second.back()));
  }
  UT_CHECK(most <= 0.3537 && most > 0.27);
  UT_CHECK(std::fabs(correlation(one, second)) < 0.03);
  UT_CHECK(std::fabs(correlation(one, noise(points, 60, 1, 2))) < 0.03);

  /* it follows from the place alone: other rows, another order, twice the size for places twice as far */
  std::vector<Point> turned(points.rbegin(), points.rend());
  std::vector<double> back = noise(turned, 60, 3);
  std::reverse(back.begin(), back.end());
  UT_CHECK(back == noise(points, 60, 3));
  UT_CHECK(back == noise(moved(points, 0, 0, 2), 120, 3));
  UT_CHECK(back != noise(points, 61, 3));
}

/* Without jumps, also where the cells and the signs of the coordinates change, and with no corner of a cell where all
 * octaves are 0. */
void test_noise_is_smooth()
{
  std::vector<Point> line;
  for (int i = -4000; i < 4000; i++) {
    line.push_back({i * 0.01, i * 0.003, ""});
  }
  const std::vector<double> v = noise(line, 4, 1);
  double most = 0, bend = 0;
  for (size_t i = 2; i < v.size(); i++) {
    most = std::max(most, std::fabs(v[i] - v[i - 1]));
    bend = std::max(bend, std::fabs(v[i] - 2 * v[i - 1] + v[i - 2]));
  }
  /* a step is 0.0026 cells */
  UT_CHECK(most < 0.0026 * 2.5 && most > 0.0026 * 0.5 && bend < 0.0026 * 0.0026 * 15);

  std::vector<Point> corners;
  for (int i = 0; i < 400; i++) {
    corners.push_back({(i % 20 - 10) * 60.0, (i / 20 - 10) * 60.0, ""});
  }
  double sum = 0;
  for (const double c : noise(corners, 60, 3)) {
    sum += std::fabs(c) / 400;
  }
  UT_CHECK(sum > 0.05);
}

/* How much the noise changes over a part of a cell is about the same in every direction. */
double unlike_directions(int octaves)
{
  const std::vector<Point> points = ground(220, 9.7);
  const std::vector<double> at = noise(points, 60, octaves, 5);
  double least = INFINITY, most = 0;
  for (int k = 0; k < 8; k++) {
    const double angle = k * 3.141592653589793 / 8;
    const double d = mean_square(at, noise(moved(points, 20 * std::cos(angle), 20 * std::sin(angle)), 60, octaves, 5));
    least = std::min(least, d);
    most = std::max(most, d);
  }
  return most / least;
}

void test_noise_edges()
{
  UT_CHECK(has(noise_error({{0, 0, ""}}, 0, 1), "field.noise: size has to be at least 0.01 m"));
  UT_CHECK(has(noise_error({{0, 0, ""}}, -60, 1), "size has to be"));
  UT_CHECK(has(noise_error({{0, 0, ""}}, 60, 0), "field.noise: octaves has to be from 1 to 16"));
  UT_CHECK(has(noise_error({{0, 0, ""}}, 60, 17), "octaves has to be"));
  UT_CHECK(has(noise_error({{0, 0, ""}, {1e30, 0, ""}}, 60, 1), "field.noise: row 1 (id "));
  UT_CHECK(has(noise_error({{0, -1e30, ""}}, 60, 1), ") is too far from the origin for noise of this size"));
  UT_CHECK(has(noise_error({{1e12, 0, ""}}, 0.01, 16), "too far"));

  UT_CHECK(noise({}, 60, 3).empty());
  /* as far as a profile's coordinates go, with the finest cells, and as good as near the origin */
  for (const double v : noise(moved(ground(20, 0.013), 0x1p26, -0x1p26), 0.01, 16)) {
    UT_CHECK(std::fabs(v) <= 1.42);
  }
  const std::vector<Point> far = moved(ground(100, 16.7), 6e7, -6e7);
  double sum = 0;
  for (const double v : noise(far, 60, 1)) {
    sum += v * v / double(far.size());
  }
  UT_CHECK(sum > 0.03 && sum < 0.09);
  /* a size that makes all points one */
  const std::vector<double> flat = noise(ground(10, 1), 1e300, 3);
  UT_CHECK(*std::max_element(flat.begin(), flat.end()) - *std::min_element(flat.begin(), flat.end()) < 1e-9);

  /* a column can't have a NaN, so the op that would make one fails, and not the noise */
  DefMaker nan(scatter_table(), "d1");
  const std::string zeros = nan.add("random.value", {{"items", add_points(nan, {{0, 0, ""}})}, {"to", number(0)}, {"name", "a"}});
  const std::string odd = nan.add("column.math", {{"a", zeros}, {"b", zeros}, {"op", "div"}});
  const std::string places = nan.add("column.frame", {{"at", nan.add("column.vec3", {{"x", odd}, {"y", odd}, {"z", odd}})}});
  const std::string lost = set_column(nan, add_points(nan, {{0, 0, ""}}), "frame", places);
  nan.out("column", nan.add("field.noise", {{"points", lost}, {"size", number(60)}}));
  UT_CHECK(ScatterBench(nan).fails(ErrorCode::OpFailed, "column.math"));

  DefMaker d(scatter_table(), "d1");
  const std::string rows = d.add("point.rows", {{"items", point_list({{0, 0, ""}})}});
  d.out("column", d.add("field.noise", {{"points", rows}, {"seed", whole(1)}, {"size", number(60)}}));
  UT_CHECK(ScatterBench(d).fails(ErrorCode::OpFailed, "\"frame\""));
}

/* ---- random.value and random.turn ---- */

constexpr int kMany = 20000;
/* four times what is to be expected of kMany rows */
constexpr double kNoRelation = 0.03;

std::vector<double> values(double from, double to, const char *name = "a", int seed = 1, int count = kMany)
{
  const Column c =
      run_op("random.value", "items", std::vector<Point>(count),
             {{"seed", whole(seed)}, {"from", number(from)}, {"to", number(to)}, {"name", name}});
  UT_CHECK(is_text(c.error, "") && int(c.values.size()) == count);
  return c.values;
}
std::string value_error(double from, double to)
{
  return run_op("random.value", "items", std::vector<Point>(1),
                {{"seed", whole(1)}, {"from", number(from)}, {"to", number(to)}, {"name", "a"}})
      .error;
}

void test_random_value()
{
  const std::vector<double> plain = values(0, 1);
  UT_CHECK(unevenness(plain, 16) < 32 && unevenness(plain, 100) < 160);
  UT_CHECK(std::fabs(correlation(plain, values(0, 1, "b"))) < kNoRelation);
  UT_CHECK(std::fabs(correlation(plain, values(0, 1, "a", 2))) < kNoRelation);
  UT_CHECK(std::vector<double>(plain.begin(), plain.end() - 1) !=
           std::vector<double>(plain.begin() + 1, plain.end()));
  /* a row keeps its number when there are more rows */
  const std::vector<double> some = values(0, 1, "a", 1, 100);
  UT_CHECK(std::equal(some.begin(), some.end(), plain.begin()));

  /* other limits spread the same draws */
  const std::vector<double> wide = values(-2, 6);
  for (int i = 0; i < kMany; i++) {
    UT_CHECK(wide[i] == -2 + plain[i] * 8);
  }
  /* the last one, also where most sums are rounded up to it */
  const double next = std::nextafter(1.0, 2.0);
  for (const double v : values(1, next)) {
    UT_CHECK(v == 1);
  }
  for (const double v : values(0x1p53, 0x1p53 + 4)) {
    UT_CHECK(v == 0x1p53 || v == 0x1p53 + 2);
  }
  for (const double v : values(0.7, 0.7, "a", 1, 10)) {
    UT_CHECK(v == 0.7);
  }
  UT_CHECK(values(0, 1, "a", 1, 0).empty() && values(0, 1, "a", 1, 1).size() == 1);
  UT_CHECK(has(value_error(1, 0), "random.value: from is greater than to"));
  UT_CHECK(!value_error(NAN, 1).empty() && !value_error(0, NAN).empty() && !noise_error({{0, 0, ""}}, NAN, 1).empty());
  UT_CHECK(has(value_error(-1e308, 1e308), "random.value: to - from isn't finite"));
}

/* A species, a size and a turn for each row, all with one seed and one name. */
struct Draws {
  std::vector<double> size, angle;
  std::vector<double> is_oak;
};
Draws draw_all()
{
  DefMaker d(scatter_table(), "d1");
  const std::string rows = add_points(d, std::vector<Point>(kMany));
  const Given given = {{"items", rows}, {"seed", whole(1)}, {"name", "a"}};
  Given picks = given;
  picks.insert({"choices", choice_list({{"oak", 0.5}, {"pine", 0.5}})});
  d.out("column", d.add("random.pick", picks));
  d.out("column", d.add("random.value", given));
  const std::string turns = d.add("random.turn", given);
  d.out("column", turns);
  d.out("coll", d.add("place.turn", {{"items", rows}, {"each", turns}}));
  d.out("coll", rows);
  ScatterBench b(d);
  b.run_ok();

  Draws out;
  out.size = floats_of(b.column(1).cells());
  const Cells &turned = *b.coll(3).find("frame");
  UT_CHECK(b.coll(3).ids()->hash() == b.coll(4).ids()->hash());
  for (int row = 0; row < kMany; row++) {
    out.is_oak.push_back(b.column(0).cells().text(row) == "oak");
    const Frame f = frame_in(b.column(2).cells(), row);
    UT_CHECK(has_one_form(f) && f.at[0] == 0 && f.at[1] == 0 && f.at[2] == 0 && f.turn[1] == 0 && f.turn[2] == 0);
    const FrameMatrix m = matrix_of(f);
    UT_CHECK(m.m[2][2] == 1 && m.m[2][0] == 0 && std::fabs(m.m[0][0] - matrix_of(frame_in(turned, row)).m[0][0]) < 1e-14);
    const double angle = std::atan2(m.m[1][0], m.m[0][0]) / 6.283185307179586;
    out.angle.push_back(angle < 0 ? std::min(angle + 1, 0.9999999999999999) : angle);
  }
  return out;
}

void test_random_turn()
{
  const Draws d = draw_all();
  UT_CHECK(unevenness(d.angle, 16) < 32 && unevenness(d.angle, 100) < 160);
  /* no direction, line or cross that the turns prefer */
  for (const int k : {1, 2, 4, 8}) {
    double x = 0, y = 0;
    for (const double a : d.angle) {
      x += std::cos(6.283185307179586 * k * a) / kMany;
      y += std::sin(6.283185307179586 * k * a) / kMany;
    }
    UT_CHECK(std::fabs(x) < 0.02 && std::fabs(y) < 0.02);
  }
  /* size, turn and species with one seed and one name have nothing to do with each other */
  UT_CHECK(std::fabs(correlation(d.size, d.angle)) < kNoRelation);
  UT_CHECK(std::fabs(correlation(d.size, d.is_oak)) < kNoRelation);
  UT_CHECK(std::fabs(correlation(d.angle, d.is_oak)) < kNoRelation);

  for (const int rows : {0, 1}) {
    const Column c =
        run_op("random.turn", "items", std::vector<Point>(rows), {{"seed", whole(1)}, {"name", "a"}});
    UT_CHECK(is_text(c.error, ""));
  }
}

/* ---- column.by_text and column.join_text ---- */

Value text_numbers(const std::vector<std::pair<std::string, double>> &entries)
{
  const OpTable &t = scatter_table();
  const TypeId type = t.find_type(kTextNumberType);
  ListBuilder b(t.type(type)->list);
  for (const auto &e : entries) {
    const Value v[2] = {text_value(e.first.c_str()), number(e.second)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

const std::vector<Point> kSpecies = {{0, 0, "pine"}, {1, 0, "oak"}, {2, 0, "hazel"}, {3, 0, "oak"}};

/* The numbers as a text, or the error. @p added comes in through the input `before`. */
std::string by_text(const std::vector<Point> &points, const std::vector<std::pair<std::string, double>> &entries,
                    const char *added = nullptr, const char *column = "text")
{
  DefMaker d(scatter_table(), "d1");
  Given given = {{"numbers", text_numbers(entries)}, {"keys", get_column(d, add_points(d, points), column)}};
  if (added) {
    given.insert({"before", d.add("text_number.add", {{"text", text_value(added)}, {"number", number(7)}})});
  }
  d.out("column", d.add("column.by_text", given));
  ScatterBench b(d);
  return b.attempt() ? cells_text(b.column(0).cells()) : b.r.error.describe().c_str();
}

void test_by_text()
{
  UT_CHECK(is_text(by_text(kSpecies, {{"oak", 4}, {"pine", 3}, {"hazel", 1.5}}), "float 3 4 1.5 4"));
  UT_CHECK(is_text(by_text(kSpecies, {{"hazel", 1.5}, {"unused", 9}, {"pine", 3}}, "oak"), "float 3 7 1.5 7"));
  UT_CHECK(is_text(by_text({{0, 0, ""}}, {{"", 2}}), "float 2"));
  UT_CHECK(is_text(by_text({}, {}), "float"));
  const std::string missing = by_text(kSpecies, {{"oak", 4}, {"pine", 3}, {"Hazel", 1}});
  UT_CHECK(has(missing, "column.by_text: row 2 (id ") && has(missing, ") has the text \"hazel\", which has no number"));
  UT_CHECK(has(by_text(kSpecies, {}), "row 0 (id "));
  UT_CHECK(has(by_text(kSpecies, {{"oak", 4}, {"oak", 3}}), "\"oak\""));
  UT_CHECK(has(by_text(kSpecies, {{"oak", 4}}, "oak"), "\"oak\""));
  UT_CHECK(has(by_text(kSpecies, {{"oak", 4}}, nullptr, "at"), "column.by_text: keys is a column of vec3, not of string"));
}

std::string join(const std::vector<Point> &points, const char *between, bool turned, const char *a = "text",
                 bool fewer = false)
{
  DefMaker d(scatter_table(), "d1");
  const std::string rows = add_points(d, points);
  const std::string sizes = d.add("random.pick", {{"items", rows}, {"seed", whole(1)}, {"name", "size"},
                                                  {"choices", choice_list({{"1", 1}})}});
  std::string b = turned ? d.add("x.turn", {{"items", sizes}}) : sizes;
  if (fewer) {
    const std::string some =
        d.add("filter", {{"items", set_column(d, rows, "size", sizes)},
                         {"flags", d.add("column.is", {{"a", get_column(d, rows, "text")}, {"text", text_value("oak")}})}});
    b = get_column(d, some, "size");
  }
  d.out("column", d.add("column.join_text",
                        {{"a", get_column(d, rows, a)}, {"b", b}, {"between", text_value(between)}}));
  ScatterBench bench(d);
  return bench.attempt() ? cells_text(bench.column(0).cells()) : bench.r.error.describe().c_str();
}

void test_join_text()
{
  for (const bool turned : {false, true}) {
    UT_CHECK(is_text(join(kSpecies, " ", turned), "string pine 1 oak 1 hazel 1 oak 1"));
  }
  UT_CHECK(is_text(join({{0, 0, ""}, {0, 0, "x"}}, "", false), "string 1 x1"));
  UT_CHECK(is_text(join({}, "-", false), "string"));
  UT_CHECK(has(join(kSpecies, " ", false, "at"), "column.join_text: a is a column of vec3, not of string"));
  UT_CHECK(has(join(kSpecies, " ", false, "text", true), "of a has no value in b"));

  /* the rows are matched by id, and each has its own two texts */
  DefMaker d(scatter_table(), "d1");
  const std::string texts = get_column(d, add_points(d, kSpecies), "text");
  d.out("column", d.add("column.join_text", {{"a", texts}, {"b", d.add("x.turn", {{"items", texts}})}}));
  ScatterBench b(d);
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "string pinepine oakoak hazelhazel oakoak"));

  /* more bytes than a column may have, which it says before it copies any */
  UT_CHECK(has(join(std::vector<Point>(300), std::string(1000000, 'x').c_str(), false),
               "column.join_text: the texts of all rows are too long together"));
}

/* ---- Two depths, a table without the ops, and hashes ---- */

/* All five ops at once. */
std::string add_columns(DefMaker &d, const std::string &rows)
{
  const std::string high = d.add(
      "field.noise", {{"points", rows}, {"seed", whole(3)}, {"size", number(60)}, {"octaves", whole(4)}});
  const std::string size = d.add("random.value", {{"items", rows}, {"seed", whole(3)}, {"from", number(0.8)},
                                                  {"to", number(1.2)}, {"name", "size"}});
  const std::string turn = d.add("random.turn", {{"items", rows}, {"seed", whole(3)}, {"name", "turn"}});
  const std::string text = get_column(d, rows, "text");
  std::string out = set_column(d, rows, "noise", high);
  out = set_column(d, out, "size", size);
  out = set_column(d, out, "turn", turn);
  out = set_column(d, out, "radius",
                   d.add("column.by_text",
                         {{"keys", text}, {"numbers", text_numbers({{"oak", 4}, {"pine", 3}, {"hazel", 1.5}})}}));
  return set_column(d, out, "name",
                    d.add("column.join_text", {{"a", text}, {"b", text}, {"between", text_value(" and ")}}));
}

void test_depths()
{
  DefMaker d(scatter_table(), "d1");
  d.out("coll", add_columns(d, add_points(d, kSpecies)));
  ScatterBench b;
  use_two_depths(b, d, {"coll"});
  b.run_ok();
  UT_CHECK(b.coll(0).columns().size() == 9);
  UT_CHECK(same_but_ids(b.coll(0), b.coll(1)));

  /* the same op twice in one graph gives the same numbers */
  DefMaker twice(scatter_table(), "d1");
  const std::string rows = add_points(twice, kSpecies);
  for (int i = 0; i < 2; i++) {
    twice.out("coll", add_columns(twice, rows));
  }
  ScatterBench t(twice);
  t.run_ok();
  UT_CHECK(t.r.outputs[0].content_hash() == t.r.outputs[1].content_hash());
}

void test_table()
{
  const struct {
    const char *name;
    bool (*add)(OpTable &, string &);
  } parts[] = {{"field.noise", add_field_noise},
               {"random.value", add_random_value},
               {"random.turn", add_random_turn},
               {"column.by_text", add_column_by_text},
               {"column.join_text", add_column_join_text}};
  for (const auto &p : parts) {
    OpTable bare;
    string why;
    UT_CHECK(!p.add(bare, why) &&
             is_text(why.c_str(), (std::string(p.name) + " needs the types coll and column in the table first").c_str()));
    UT_CHECK(building_table().find_op(p.name) < 0);
    UT_CHECK(scatter_table().op(scatter_table().find_op(p.name))->tier == OpTier::Exact);
  }
}

/* Of 2500 points: the noise, the values and the turns. */
const char *const kHashes[] = {
    "8ad8c1d9ad020da6e0d7117bf37331e5",
    "985365c81a02fefcedcb3c2ee25e6212",
    "8664dcffefc3c44f7766b3e947834b6e",
};

std::vector<std::string> all_hashes()
{
  const std::vector<Point> points = ground(50, 17.3);
  const Column columns[] = {
      run_op("field.noise", "points", points,
             {{"seed", whole(-7)}, {"size", number(47.3)}, {"octaves", whole(5)}}),
      run_op("random.value", "items", points,
             {{"seed", whole(-7)}, {"from", number(-0.3)}, {"to", number(1.7)}, {"name", "size"}}),
      run_op("random.turn", "items", points, {{"seed", whole(-7)}, {"name", "turn"}})};
  std::vector<std::string> out;
  for (const Column &c : columns) {
    string text;
    append_hash(text, c.hash);
    out.push_back(text.c_str());
  }
  return out;
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

/* 1,048,576 points in 16 squares of 3.9 km x 3.9 km, each with a seed of its own and a size of 60 m. */
void print_spread()
{
  const double limits[] = {-0.6, -0.5, -0.4, -0.3, -0.2, -0.1, 0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6};
  printf("octaves");
  for (const double l : limits) {
    printf(" %5.1f", l);
  }
  printf("   least    most   deviation   directions\n");
  const std::vector<Point> points = ground(256, 15.3);
  for (int octaves = 1; octaves <= 5; octaves++) {
    std::vector<double> v;
    for (int seed = 0; seed < 16; seed++) {
      const std::vector<double> part = noise(points, 60, octaves, seed);
      v.insert(v.end(), part.begin(), part.end());
    }
    std::sort(v.begin(), v.end());
    printf("%7d", octaves);
    for (const double l : limits) {
      const double above = double(v.end() - std::upper_bound(v.begin(), v.end(), l)) / double(v.size());
      printf(" %5.1f", 100 * above);
    }
    double square = 0;
    for (const double x : v) {
      square += x * x / double(v.size());
    }
    printf("   %.3f   %.3f   %.3f   %.3f\n", v.front(), v.back(), std::sqrt(square), unlike_directions(octaves));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--spread")) {
    print_spread();
    return ut_test_end();
  }
  test_noise_values();
  test_noise_is_smooth();
  UT_CHECK(unlike_directions(1) < 1.15 && unlike_directions(4) < 1.15);
  test_noise_edges();
  test_random_value();
  test_random_turn();
  test_by_text();
  test_join_text();
  test_depths();
  test_table();
  test_hashes();
  return ut_test_end();
}
