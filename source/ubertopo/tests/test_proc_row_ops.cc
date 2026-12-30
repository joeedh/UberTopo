/* row.number, row.text and row.seed, which read a row of a table, and place.points, which makes a table of places. The groups that
 * run for each row are in test_proc_rows.cc. */

#include "support/row_bench.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- place.points ---- */

struct PointsBench : RowBench {
  explicit PointsBench(const std::vector<Place> &places)
  {
    DefMaker root(row_table(), "d1");
    root.out("coll", root.add("place.points", {{"points", place_list(places)}}));
    use_defs(*this, {&root});
  }
  explicit PointsBench(const std::vector<Place> &places, int) : PointsBench(places)
  {
    run_ok();
  }
  Frame frame(int row) const
  {
    return placements(0).frame(row);
  }
};
PointsBench points(const std::vector<Place> &places)
{
  return PointsBench(places, 0);
}

bool same_bits(const Frame &a, const Frame &b)
{
  return !memcmp(a.at, b.at, sizeof(a.at)) && !memcmp(a.turn, b.turn, sizeof(a.turn));
}

void test_points()
{
  const PointsBench b = points({{"a", 1, 2, 0}, {"b", -3, 0.5, 90}, {"c", 0, 0, 180}, {"d", 5, 5, -90}});
  const Collection &items = b.coll(0);
  UT_CHECK(is_text(names_text(items), "frame key"));
  UT_CHECK(is_text(cells_text(*items.find("key")), "string a b c d"));
  /* the directions are whole numbers, and not nearly */
  UT_CHECK(is_text(frames_text(b.placements(0)), "1,2,0 x 1,0,0 z 0,0,1\n-3,0.5,0 x 0,1,0 z 0,0,1\n"
                                                 "0,0,0 x -1,0,0 z 0,0,1\n5,5,0 x 0,-1,0 z 0,0,1"));
  UT_CHECK(points({}).coll(0).size() == 0);
}

void test_directions()
{
  std::vector<Place> places;
  std::vector<double> angles;
  for (int i = -1500; i <= 1500; i++) {
    angles.push_back(i * 0.5 + (i % 7) * 0.01);
  }
  for (const double angle : angles) {
    places.push_back({"", 0, 0, angle});
  }
  const PointsBench b = points(places);
  double most = 0;
  for (size_t i = 0; i < angles.size(); i++) {
    const FrameMatrix m = matrix_of(b.frame(int(i)));
    const double a = angles[i] * 3.141592653589793 / 180;
    most = std::max({most, std::fabs(m.m[0][0] - std::cos(a)), std::fabs(m.m[1][0] - std::sin(a)), std::fabs(m.m[2][0])});
    UT_CHECK(m.m[2][2] == 1);
  }
  printf("directions are at most %.1e off\n", most);
  UT_CHECK(most < 4e-15);
  /* whole turns more change nothing, not even a bit, and no number is -0 */
  for (const double angle : {0.0, 12.5, 45.0, 90.0, 135.0, 180.0, 270.0, 300.25}) {
    const PointsBench turns = points({{"a", -0.0, 0, angle}, {"b", 0, -0.0, angle + 360}, {"c", 0, 0, angle - 720}});
    for (int i = 0; i < 3; i++) {
      UT_CHECK(same_bits(turns.frame(i), turns.frame(0)));
      for (int c = 0; c < 4; c++) {
        UT_CHECK(turns.frame(i).turn[c] != 0 || !std::signbit(turns.frame(i).turn[c]));
      }
      UT_CHECK(!std::signbit(turns.frame(i).at[0]) && !std::signbit(turns.frame(i).at[1]));
    }
  }
}

/* The ids and the draw keys are from the keys, and not from the places. */
void test_names()
{
  const PointsBench a = points({{"office", 1, 2, 3}, {"store", 4, 5, 6}});
  const PointsBench b = points({{"store", -4, 5, 0}, {"guard"}, {"office"}});
  UT_CHECK((*a.coll(0).ids())[0] == (*b.coll(0).ids())[2] && (*a.coll(0).ids())[1] == (*b.coll(0).ids())[0]);
  UT_CHECK((*a.coll(0).draw_keys())[0] == (*b.coll(0).draw_keys())[2]);
  UT_CHECK((*a.coll(0).draw_keys())[1] == (*b.coll(0).draw_keys())[0]);

  /* entries without a key have their place in the list instead, which isn't the same as that number as a key */
  const PointsBench none = points({{""}, {""}, {"0"}, {"1"}, {""}});
  std::set<PersistentId> ids, keys;
  for (int i = 0; i < 5; i++) {
    ids.insert((*none.coll(0).ids())[i]);
    keys.insert((*none.coll(0).draw_keys())[i]);
  }
  UT_CHECK(ids.size() == 5 && keys.size() == 5);

  /* draw keys don't change in a group, and ids do */
  DefMaker d1(row_table(), "d1");
  d1.out("coll", d1.add("place.points", {{"points", place_list({{"office"}, {"store"}})}}));
  DefMaker root(row_table(), "d2");
  root.out("coll", root.group("d1", 1)[0]);
  RowBench inside({&d1, &root});
  inside.run_ok();
  UT_CHECK(inside.coll(0).draw_keys()->hash() == a.coll(0).draw_keys()->hash());
  UT_CHECK(!(inside.coll(0).ids()->hash() == a.coll(0).ids()->hash()));
}

/* A list from outside and entries from nodes come before the op's own. */
void test_before()
{
  DefMaker d1(row_table(), "d1");
  const std::string first = d1.add("place_point.add", {{"key", text_value("a")}, {"x", number(1)}, {"y", number(0)}, {"direction", number(0)}});
  const std::string second = d1.add("place_point.add", {{"before", first}, {"key", text_value("b")}, {"x", number(2)}, {"y", number(0)}, {"direction", number(180)}});
  d1.out("coll", d1.add("place.points", {{"before", second}, {"points", place_list({{"c", 3, 0, 0}})}}));
  RowBench b({&d1});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("key")), "string a b c"));
  UT_CHECK(is_text(frames_text(b.placements(0)), "1,0,0 x 1,0,0 z 0,0,1\n2,0,0 x -1,0,0 z 0,0,1\n3,0,0 x 1,0,0 z 0,0,1"));
  b.set("d1", 3, place_list({{"b", 3, 0, 0}}));
  UT_CHECK(!b.attempt() && std::string(b.r.error.describe().c_str()).find("\"b\"") != std::string::npos);
  printf("%s\n", b.r.error.describe().c_str());
}

/* ---- Reading a row ---- */

/* The number or the text in the column @p name of three rows, or the error. */
struct Reader : RowBench {
  Reader(const char *name, const std::string &op = "row.number")
  {
    DefMaker d1(row_table(), "d1");
    const std::string row = d1.in("row");
    std::map<std::string, From> given = {{"row", row}, {"name", name}};
    if (op == "row.seed") {
      given.emplace("seed", d1.in("int"));
    }
    d1.out(op == "row.seed" ? "int" : op == "row.text" ? "string" : "float", d1.add(op.c_str(), given));
    DefMaker root(row_table(), "d2");
    std::vector<Cell> cells(3);
    for (int i = 0; i < 3; i++) {
      cells[size_t(i)].key = i + 1;
      cells[size_t(i)].i = 10 * i - 1;
      cells[size_t(i)].f = 0.25 * i;
      cells[size_t(i)].s = "text";
    }
    std::vector<From> inputs = {root.add("x.next", {{"items", root.add("cell.rows", {{"items", cell_list(cells)}})}})};
    if (op == "row.seed") {
      inputs.push_back(whole(1));
    }
    root.out("column", root.group("d1", 1, inputs)[0]);
    use_defs(*this, {&d1, &root});
  }
};

void test_number()
{
  Reader whole_numbers("i"), floats("f");
  whole_numbers.run_ok();
  floats.run_ok();
  UT_CHECK(is_text(whole_numbers.cells(0), "float -1 9 19") && is_text(floats.cells(0), "float 0 0.25 0.5"));
  const char *const wrong[][2] = {
      {"width", "row.number: row has no column \"width\"; it has \"b\", \"color\", \"f\", \"g\", \"i\", \"j\", \"key\", "
                "\"next\", \"s\", \"v2\", \"v3\", \"v4\"; input row is from d2/2 (instance 2)"},
      {"s", "row.number: the column \"s\" has values of the type string, not int or float; input row is from d2/2 "
            "(instance 2)"},
      {"next", "row.number: the column \"next\" has values of the type ref, not int or float; input row is from d2/2 "
               "(instance 2)"},
      {"v3", "row.number: the column \"v3\" has values of the type vec3, not int or float; input row is from d2/2 "
             "(instance 2)"}};
  for (const auto &w : wrong) {
    Reader b(w[0]);
    b.attempt();
    UT_CHECK(b.r.error.code == ErrorCode::OpFailed && is_text(b.r.error.message.c_str(), w[1]));
  }
}

void test_text()
{
  Reader texts("s", "row.text");
  texts.run_ok();
  UT_CHECK(is_text(texts.cells(0), "string text text text"));
  for (const auto &[name, type] : {std::pair("b", "bool"), std::pair("i", "int"), std::pair("f", "float"),
                                   std::pair("v2", "vec2"), std::pair("v3", "vec3"), std::pair("v4", "vec4"),
                                   std::pair("next", "ref")})
  {
    Reader b(name, "row.text");
    UT_CHECK(b.fails(ErrorCode::OpFailed, (std::string("row.text: the column \"") + name + "\" has values of the type " +
                                           type + ", not string; input row is from d2/2").c_str()));
  }
  UT_CHECK(Reader("name", "row.text").fails(ErrorCode::OpFailed, "row.text: row has no column \"name\"; it has \"b\", "));

  /* an empty text is a text too */
  DefMaker d1(row_table(), "d1");
  d1.out("string", d1.add("row.text", {{"row", d1.in("row")}, {"name", "key"}}));
  DefMaker root(row_table(), "d2");
  root.out("column", root.group("d1", 1, {root.add("place.points", {{"points", place_list({{"a"}, {""}, {"\"b c\""}})}})})[0]);
  RowBench b({&d1, &root});
  b.run_ok();
  const Cells &got = *b.column(0).shared_cells();
  UT_CHECK(got.text(0) == "a" && got.text(1) == "" && got.text(2) == "\"b c\"");
}

std::vector<int64_t> seeds_of(const char *name, int64_t seed)
{
  Reader b(name, "row.seed");
  b.set("d2", 3, whole(seed), ValueSlot::Kind::Input, 802);
  b.run_ok();
  std::vector<int64_t> out;
  for (int i = 0; i < 3; i++) {
    out.push_back(b.column(0).shared_cells()->whole(i));
  }
  return out;
}

void test_seed()
{
  const std::vector<int64_t> first = seeds_of("windows", 1);
  UT_CHECK(first == seeds_of("windows", 1));
  std::set<int64_t> all;
  for (const std::vector<int64_t> &seeds : {first, seeds_of("windows", 2), seeds_of("windows", -1), seeds_of("roof", 1)}) {
    for (const int64_t s : seeds) {
      UT_CHECK(s >= 0);
      all.insert(s);
    }
  }
  UT_CHECK(all.size() == 12);
  /* Later versions have to give the same, since what a seed decides may not change. */
  UT_CHECK(first == std::vector<int64_t>({1438700958883505593, 6923937786157825157, 4517943001969241877}));
}

/* Rows that differ only in their draw keys, as entries without a key do, get different seeds. */
void test_rows_without_keys()
{
  DefMaker d1(row_table(), "d1");
  d1.out("int", d1.add("row.seed", {{"row", d1.in("row")}, {"seed", whole(3)}, {"name", "s"}}));
  DefMaker root(row_table(), "d2");
  root.out("column", root.group("d1", 1, {root.add("place.points", {{"points", place_list({{""}, {""}, {""}})}})})[0]);
  RowBench b({&d1, &root});
  b.run_ok();
  const Cells &seeds = *b.column(0).shared_cells();
  UT_CHECK(seeds.whole(0) != seeds.whole(1) && seeds.whole(1) != seeds.whole(2) && seeds.whole(0) != seeds.whole(2));
}

/* A row can't be saved, because it can't be fed back. The type says so if a program asks for it anyway. */
void test_type()
{
  const OpTable &t = row_table();
  const TypeDef *type = t.type(t.find_type(kRowType));
  string why;
  UT_CHECK(!type->fns.read(ReadContext{t}, "", why) && is_text(why.c_str(), "a row can't be saved"));
}

} // namespace

int main()
{
  test_points();
  test_directions();
  test_names();
  test_before();
  test_number();
  test_text();
  test_seed();
  test_rows_without_keys();
  test_type();
  return ut_test_end();
}
