/* proc/: grids of samples, in the text and outside it (docs/plans/2026-12-23-evaluator-core/grids.md).
 * It writes files into a folder of its own in the build tree and removes the folder at the end.
 * --times prints how long some things take, and checks little. */

#include "support/proc_bench.h"

#include <chrono>
#include <cstring>
#include <filesystem>

using namespace ubertopo::test;

using Kind = ValueSlot::Kind;

/* ---- The table: two grid types, and ops on them ---- */

static void give_whole(OpCall &c, int output, int64_t v)
{
  c.give(output, whole(v));
}

/* The sum of the samples, the first sample, and the size. */
static void stats(OpCall &c)
{
  const Grid &g = c.grid(0);
  double sum = 0;
  for (int r = 0; r < g.rows(); r++) {
    for (int k = 0; k < g.columns(); k++) {
      sum += g.at(r, k);
    }
  }
  c.give_number(0, sum);
  give_whole(c, 1, g.rows());
  give_whole(c, 2, g.columns());
}

/* A structural and a value parameter before two grids, to check that each index finds its own. */
static void two(OpCall &c)
{
  const Grid &a = c.grid(2), &b = c.grid(3);
  c.give_number(0, a.at(0, 0) * c.param(1).f[0] + b.at(b.rows() - 1, b.columns() - 1));
}

/* A point for each row of a snapshot, with the document's id, and one for each sample. */
static void points(OpCall &c)
{
  Elements out;
  for (const SnapshotRow &row : c.param(0).rows) {
    out.items.push_back(Element{row.id, {}, 1});
  }
  const Grid &g = c.grid(1);
  for (int r = 0; r < g.rows(); r++) {
    for (int k = 0; k < g.columns(); k++) {
      out.items.push_back(Element{c.make_id(r, k), {}, uint64_t(g.at(r, k))});
    }
  }
  c.give(0, make_object(std::move(out)));
}

struct GridTable {
  OpTable table;
  TypeId samples, mask;
};

static GridTable make_grid_table()
{
  GridTable t{element_table().table, 0, 0};
  string why;
  TypeDef def;
  def.kind = TypeKind::Grid;
  def.name = "samples";
  t.samples = t.table.add_type(def, why);
  def.name = "mask";
  t.mask = t.table.add_type(def, why);
  UT_CHECK(t.samples >= 0 && t.mask >= 0 && !t.table.has_literal(t.samples));
  OpDef op = make_op("grid.stats", 1, {}, {{"sum", kFloat}, {"rows", kInt}, {"columns", kInt}},
                     {{"heights", t.samples, false, Value()}});
  op.fn = stats;
  UT_CHECK(t.table.add_op(op, why) >= 0);
  op = make_op("grid.two", 1, {}, {{"y", kFloat}},
               {{"mode", kInt, true, Value()},
                {"factor", kFloat, false, Value()},
                {"a", t.samples, false, Value()},
                {"b", t.mask, false, Value()}});
  op.fn = two;
  UT_CHECK(t.table.add_op(op, why) >= 0);
  op = make_op("grid.points", 1, {}, {{"out", element_table().points}},
               {{"rows", element_table().rows, false, Value()}, {"heights", t.samples, false, Value()}});
  op.fn = points;
  UT_CHECK(t.table.add_op(op, why) >= 0);
  return t;
}

static const GridTable &grids()
{
  static const GridTable t = make_grid_table();
  return t;
}

static GridPtr make(int64_t rows, int64_t columns, const std::vector<double> &samples)
{
  Vector<double, 1> v;
  for (double x : samples) {
    v.append(x);
  }
  string why;
  GridPtr g = Grid::make(rows, columns, std::move(v), why);
  UT_CHECK(bool(g) == (why.size() == 0));
  return g;
}
static GridPtr random_grid(int rows, int columns, uint64_t seed = 3)
{
  Random rng(seed);
  std::vector<double> v;
  for (int i = 0; i < rows * columns; i++) {
    v.push_back(double(rng.below(20001) - 10000) / 7.0);
  }
  return make(rows, columns, v);
}
static double sum_of(const Grid &g)
{
  double sum = 0;
  for (double v : g.samples()) {
    sum += v;
  }
  return sum;
}
static bool same(const Grid &a, const Grid &b)
{
  return a.rows() == b.rows() && a.columns() == b.columns() && a.hash() == b.hash() &&
         a.samples().size() == b.samples().size() &&
         memcmp(a.samples().data(), b.samples().data(), a.samples().size() * sizeof(double)) == 0;
}

static bool says(const Error &error, ErrorCode code, const std::string &part)
{
  if (error.code == code && std::string(error.describe().c_str()).find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "error: %s\n  wanted: %s\n", error.describe().c_str(), part.c_str());
  return false;
}
static bool contains(const string &s, const std::string &part)
{
  if (std::string(s.c_str()).find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "text: %s\n  wanted: %s\n", s.c_str(), part.c_str());
  return false;
}
static std::string hex(Hash128 h)
{
  string out;
  append_hash(out, h); /* not hex(): check_shared_symbols */
  return out.c_str();
}

/* ---- Sources ---- */

static const char *const kFolder = UT_PROC_GRID_DIR;

static std::string file_name(Hash128 hash)
{
  return std::string(kFolder) + "/" + hex(hash) + ".grid";
}
static void write_bytes(const std::string &path, std::string_view bytes)
{
  FILE *f = fopen(path.c_str(), "wb");
  UT_CHECK(f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f) {
    fclose(f);
  }
}
static std::string read_bytes(const std::string &path)
{
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  UT_CHECK(f != nullptr);
  char buffer[4096];
  for (size_t n; f && (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  if (f) {
    fclose(f);
  }
  return out;
}

/* Counts what it is asked for. */
struct Counting : DataSource {
  const DataSource &from;
  mutable int asked = 0;
  explicit Counting(const DataSource &source) : from(source) {}
  GridPtr find(Hash128 hash, string &why) const override
  {
    asked++;
    return from.find(hash, why);
  }
};

/* Gives the same grid for every hash, or nothing and no reason. */
struct Fixed : DataSource {
  GridPtr grid;
  explicit Fixed(GridPtr g) : grid(std::move(g)) {}
  GridPtr find(Hash128, string &) const override
  {
    return grid;
  }
};

/* ---- Graphs ---- */

static Bench stats_bench(const Value &v)
{
  Bench b;
  b.table = &grids().table;
  b.use(graph_text("def d1 root\n  out 1 float \"sum\"\n  out 2 int \"rows\"\n  out 3 int \"columns\"\n"
                   "  node 5 grid.stats\n  result 1 = 5 sum\n  result 2 = 5 rows\n  result 3 = 5 columns\n"));
  b.set("d1", 5, v);
  return b;
}
static bool gave(const Bench &b, const Grid &g)
{
  return b.r.outputs.size() == 3 && b.r.outputs[0].value().f[0] == sum_of(g) &&
         b.r.outputs[1].value().i == g.rows() && b.r.outputs[2].value().i == g.columns();
}
static Hash128 graph_of(const Bench &b)
{
  return write_graph(b.program, *b.table, b.layout).hash;
}
static std::string text_of(const Bench &b)
{
  return std::string(view(write_values(b.program, *b.table, b.layout, b.values, graph_of(b))));
}
static bool reads(const Bench &b, const std::string &text, RunValues &out, Error &error)
{
  return read_values(text, b.program, *b.table, b.layout, graph_of(b), Limits(), out, error);
}
static bool refused(const Bench &b, const std::string &text, ErrorCode code, const std::string &part)
{
  RunValues out;
  Error error;
  return !reads(b, text, out, error) && says(error, code, part);
}
/* The same bench with the values that a text has. */
static Bench reread(const Bench &b, const std::string &text)
{
  Bench out = b;
  out.cache.clear();
  Error error;
  if (!reads(b, text, out.values, error)) {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
  }
  return out;
}
static bool valid(const Bench &b, Error &error)
{
  return check_values(b.program, *b.table, b.layout, b.values, error);
}

/* ---- The object ---- */

static void test_make()
{
  const GridPtr g = make(2, 3, {1, 2, 3, 4, 5, 6});
  UT_CHECK(g && g->rows() == 2 && g->columns() == 3 && g->at(0, 2) == 3 && g->at(1, 0) == 4);
  UT_CHECK(same(*g, *make(2, 3, {1, 2, 3, 4, 5, 6})));
  std::set<Hash128> hashes;
  for (const GridPtr &one : {g, make(3, 2, {1, 2, 3, 4, 5, 6}), make(1, 6, {1, 2, 3, 4, 5, 6}),
                             make(2, 3, {1, 2, 3, 4, 6, 5}), make(1, 1, {0.0}), make(1, 1, {-0.0}), make(0, 0, {})}) {
    hashes.insert(one->hash());
  }
  UT_CHECK(hashes.size() == 7);
  UT_CHECK(make(0, 0, {})->hash() == empty_grid_hash());
  /* the same on every compiler and system: files are named by it */
  UT_CHECK(hex(g->hash()) == "38db011d1d8361281a4324e09c337406");

  const struct {
    int64_t rows, columns;
    std::vector<double> samples;
    const char *why;
  } wrong[] = {
      {1, 2, {0, NAN}, "isn't finite"},
      {1, 2, {INFINITY, 0}, "isn't finite"},
      {2, 1, {0, -INFINITY}, "isn't finite"},
      {2, 2, {1, 2, 3}, "rows times columns"},
      {2, 2, {1, 2, 3, 4, 5}, "rows times columns"},
      {0, 5, {}, "or neither"},
      {5, 0, {}, "or neither"},
      {-1, -1, {1}, "or neither"},
      {-1, 3, {}, "or neither"},
      {kMaxGridSamples + 1, 1, {}, "16777216"},
      {4096, 4097, {}, "16777216"},
      {int64_t(1) << 32, int64_t(1) << 32, {}, "16777216"},
      {INT64_MAX, 2, {}, "16777216"},
  };
  for (const auto &w : wrong) {
    Vector<double, 1> v;
    for (double x : w.samples) {
      v.append(x);
    }
    string why;
    UT_CHECK(!Grid::make(w.rows, w.columns, std::move(v), why) && contains(why, w.why));
  }
  UT_CHECK(check_grid_size(4096, 4096) == ValueFault::Ok && check_grid_size(kMaxGridSamples, 1) == ValueFault::Ok);
}

/* ---- T6: in the text and in a file ---- */

static void test_text_and_file()
{
  const FolderData folder(kFolder);
  for (const GridPtr &g : {random_grid(64, 64), random_grid(17, 241), random_grid(4096, 1), random_grid(1, 4097)}) {
    const bool small = g->samples().size() == 4096;
    string why;
    UT_CHECK(write_grid(kFolder, *g, why));
    const GridPtr loaded = folder.find(g->hash(), why);
    UT_CHECK(loaded && loaded.get() != g.get() && same(*loaded, *g));

    Bench b = stats_bench(grid_value(grids().samples, g));
    Error error;
    UT_CHECK(valid(b, error));
    const std::string text = text_of(b);
    const std::string line = "\ngrid d1/5.heights samples " + hex(g->hash()) + " " + std::to_string(g->rows()) + " " +
                             std::to_string(g->columns()) + "\n";
    UT_CHECK(text.find(line + (small ? "  row " : "end\n")) != std::string::npos);
    Bench again = reread(b, text);
    const Value &v = again.values.defs[0][0];
    UT_CHECK(text_of(again) == text);
    UT_CHECK(bool(v.object) == small && (!small || same(*as_grid(v.object.get()), *g)));

    /* one op key: the results of the first run serve the values from the text and from the file */
    b.run_ok();
    UT_CHECK(gave(b, *g) && b.runs("grid.stats") == 1);
    const Hash128 result = b.r.outputs[0].hash();
    b.values = again.values;
    b.run_ok();
    UT_CHECK(gave(b, *g) && b.runs("grid.stats") == 0 && b.hits("grid.stats") == 1);
    b.set("d1", 5, grid_value(grids().samples, loaded));
    UT_CHECK(text_of(b) == text);
    b.run_ok();
    UT_CHECK(b.runs("grid.stats") == 0 && b.hits("grid.stats") == 1);

    /* and without the cache */
    const Counting counting(folder);
    again.options.data = &counting;
    again.run_ok();
    UT_CHECK(gave(again, *g) && again.r.outputs[0].hash() == result && again.runs("grid.stats") == 1);
    UT_CHECK(counting.asked == (small ? 0 : 1));
  }
}

static void test_types_and_order()
{
  Bench b;
  b.table = &grids().table;
  b.use(graph_text("def d1 root\n  out 1 points \"out\"\n  out 2 float \"y\"\n  node 5 grid.points\n  node 6 grid.two\n"
                   "    param mode 1\n  node 7 grid.points\n  result 1 = 5 out\n  result 2 = 6 y\n"));
  Value rows;
  rows.rows.append(SnapshotRow{document_id(1), {1}});
  rows.rows.append(SnapshotRow{document_id(2), {2}});
  const GridPtr g = make(2, 2, {1, 0.5, -0.0, 1e-9});
  b.set("d1", 5, rows);
  b.set("d1", 5, grid_value(grids().samples, g), Kind::Param, 1);
  b.set("d1", 6, number(3), Kind::Param, 1);
  b.set("d1", 6, grid_value(grids().samples, g), Kind::Param, 2);
  b.set("d1", 6, grid_value(grids().mask, make(1, 2, {7, 8})), Kind::Param, 3);
  const std::string s = text_of(b), h = hex(g->hash());
  /* grids are among the snapshots, in the order of the graph's text */
  const std::string lines = "\ngrid d1/5.heights samples " + h + " 2 2\n  row 1 0.5\n  row -0 1e-09\ngrid d1/6.a samples " +
                            h + " 2 2\n  row 1 0.5\n  row -0 1e-09\ngrid d1/6.b mask ";
  UT_CHECK(s.find("\nvalue d1/6.factor 3\nrows d1/5.rows ") != std::string::npos && s.find(lines) != std::string::npos);
  UT_CHECK(s.find("\nrows d1/7.rows ") > s.find("\ngrid d1/6.b "));
  UT_CHECK(s.find("\ngrid d1/7.heights samples " + hex(empty_grid_hash()) + " 0 0\nend\n") != std::string::npos);
  Bench again = reread(b, s);
  UT_CHECK(text_of(again) == s);
  /* the ids of the document may be in the output, as without a grid */
  again.run_ok();
  UT_CHECK(again.ids(0).size() == 6 && again.ids(0).count(document_id(1)) && again.r.outputs[1].value().f[0] == 11);

  /* equal samples of two types are two values */
  UT_CHECK(!(Datum(*b.table, grid_value(grids().samples, g)).hash() == Datum(*b.table, grid_value(grids().mask, g)).hash()));
}

/* ---- The empty grid ---- */

static void test_empty()
{
  Value alone;
  alone.type = grids().samples;
  Bench b = stats_bench(alone);
  const Fixed nothing{GridPtr()};
  const Counting counting(nothing);
  b.options.data = &counting;
  Error error;
  UT_CHECK(valid(b, error));
  b.run_ok();
  UT_CHECK(gave(b, *make(0, 0, {})) && counting.asked == 0);
  const std::string line = "samples " + hex(empty_grid_hash()) + " 0 0\nend\n";
  UT_CHECK(text_of(b).find(line) != std::string::npos);

  /* made from the type alone, from a grid, or read: one value */
  for (const Value &v : {grid_value(grids().samples, make(0, 0, {})), reread(b, text_of(b)).values.defs[0][0]}) {
    b.set("d1", 5, v);
    UT_CHECK(valid(b, error));
    b.run_ok();
    UT_CHECK(b.runs("grid.stats") == 0 && b.hits("grid.stats") == 1 && text_of(b).find(line) != std::string::npos);
  }
  const std::string other = hex(random_grid(2, 2)->hash());
  UT_CHECK(refused(b, replaced(text_of(b), hex(empty_grid_hash()), other), ErrorCode::WrongType, "don't have the hash"));
}

/* ---- Values that a caller made wrongly ---- */

static void test_wrong_values()
{
  const TypeId type = grids().samples;
  const GridPtr small = random_grid(3, 4), large = random_grid(70, 70);
  auto wrong = [&](Value v, ErrorCode code, const char *part) {
    Bench b = stats_bench(Value());
    b.values.defs[0][0] = std::move(v);
    Error error;
    return !valid(b, error) && says(error, code, part) && says(error, code, "d1/5.heights") && error.node == 5;
  };
  const Hash128 h = large->hash();
  Error error;
  UT_CHECK(valid(stats_bench(grid_value(type, GridName{h, 70, 70})), error));
  UT_CHECK(wrong(grid_value(type, GridName{small->hash(), 3, 4}), ErrorCode::WrongType, "has to come with them"));
  UT_CHECK(wrong(grid_value(type, GridName{h, 0, 5}), ErrorCode::WrongType, "or neither"));
  UT_CHECK(wrong(grid_value(type, GridName{h, -70, -70}), ErrorCode::WrongType, "or neither"));
  UT_CHECK(wrong(grid_value(type, GridName{h, 0, 0}), ErrorCode::WrongType, "the hash of one that has some"));
  UT_CHECK(wrong(grid_value(type, GridName{h, 4096, 4097}), ErrorCode::TooLarge, "16777216"));
  UT_CHECK(wrong(grid_value(type, GridName{h, INT64_MAX, INT64_MAX}), ErrorCode::TooLarge, "16777216"));
  UT_CHECK(wrong(grid_value(grids().mask, large), ErrorCode::WrongType, "isn't a samples"));
  UT_CHECK(wrong(Value(), ErrorCode::WrongType, "isn't a samples"));
  UT_CHECK(wrong(number(1), ErrorCode::WrongType, "isn't a samples"));
  for (const GridName &name : {GridName{h, 70, 71}, GridName{h, 100, 49}, GridName{small->hash(), 70, 70}, GridName{}}) {
    Value v = grid_value(type, large);
    v.grid = name;
    UT_CHECK(wrong(v, ErrorCode::WrongType, "names another grid"));
  }
}

/* ---- What is refused as a type or a socket ---- */

static void test_refused_types()
{
  OpTable t = grids().table;
  string why;
  const int types = t.type_count(), ops = t.op_count();
  const TypeId grid = grids().samples;
  UT_CHECK(t.add_op(make_op("x", 1, {input("g", grid)}, {}), why) < 0 && contains(why, "an input can't have"));
  UT_CHECK(t.add_op(make_op("x", 1, {input("g", grid, true)}, {}), why) < 0 && contains(why, "an input can't have"));
  UT_CHECK(t.add_op(make_op("x", 1, {}, {{"g", grid}}), why) < 0 && contains(why, "can't be an output"));
  UT_CHECK(t.add_op(make_op("x", 1, {}, {}, {{"g", grid, true, Value()}}), why) < 0 && contains(why, "a parameter can't have"));
  const Value v = grid_value(grid, random_grid(2, 2));
  UT_CHECK(t.add_op(make_op("x", 1, {}, {}, {{"g", grid, false, v}}), why) < 0 && contains(why, "a parameter can't have"));
  UT_CHECK(t.add_feedback(grid, why) < 0 && contains(why, "can't be fed back"));
  UT_CHECK(t.add_list(ListDef{"l", {{"g", grid, {}}}, ""}, why) == kNoType && contains(why, "a field can't have"));
  TypeDef def;
  def.kind = TypeKind::Grid;
  def.name = "samples";
  UT_CHECK(t.add_type(def, why) == kNoType && contains(why, "is a type already"));
  def.name = "other";
  def.fns = list_fns();
  UT_CHECK(t.add_type(def, why) == kNoType && contains(why, "has functions"));
  UT_CHECK(t.type_count() == types && t.op_count() == ops);

  /* as a socket of an interface */
  UT_CHECK(says(load("ubertopo-proc 1\ndef d1 root\n  in 1 samples \"g\"\nend\n", t).error, ErrorCode::WrongType,
                "interface socket 1 is a grid"));
  UT_CHECK(says(load("ubertopo-proc 1\ndef d1 group\n  out 1 samples \"g\"\n  result 1 = value\ndef d2 root\n"
                     "  node 1 group d1\nend\n",
                     t)
                    .error,
                ErrorCode::WrongType, "interface socket 1 is a grid"));

  /* in a state, which a text could name although add_feedback() refuses it */
  for (const std::string &value : {std::string("samples 0"), std::string("samples \"\""), std::string("mask none"),
                                   "samples " + hex(empty_grid_hash()) + " 0 0"}) {
    State state;
    Error error;
    UT_CHECK(!read_state("ubertopo-state 1\nstate 5 " + value + "\nend\n", t, Limits(), state, error));
    UT_CHECK(says(error, ErrorCode::WrongType, "a state can't hold a value of type"));
  }
  string out = "x";
  UT_CHECK(!append_literal(out, t, v) && view(out) == "x");
}

/* ---- Hostile texts ---- */

static void test_wrong_text()
{
  const GridPtr g = make(2, 3, {1, 2, 3, 4, 5, 6});
  const Bench b = stats_bench(grid_value(grids().samples, g));
  const std::string s = text_of(b), h = hex(g->hash());
  const char *head = "expected the grid's type, its hash and its numbers of rows and columns";
  auto size = [&](const char *to) { return replaced(s, h + " 2 3", h + " " + to); };
  UT_CHECK(refused(b, size("3 2"), ErrorCode::Malformed, "a number for each column"));
  UT_CHECK(refused(b, size("1 3"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(b, size("3 3"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(b, size("0 0"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(b, size("0 5"), ErrorCode::Malformed, "or neither"));
  UT_CHECK(refused(b, size("5 0"), ErrorCode::Malformed, "or neither"));
  UT_CHECK(refused(b, size("-2 -3"), ErrorCode::Malformed, "or neither"));
  UT_CHECK(refused(b, size("02 3"), ErrorCode::NotCanonical, "this line would be"));
  UT_CHECK(refused(b, size("2"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, size("2 3 1"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, size("2.0 3"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, size("99999999999999999999 1"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, size("4096 4097"), ErrorCode::TooLarge, "16777216"));
  UT_CHECK(refused(b, size("4294967296 4294967296"), ErrorCode::TooLarge, "16777216"));
  UT_CHECK(refused(b, size("9223372036854775807 2"), ErrorCode::TooLarge, "16777216"));
  UT_CHECK(refused(b, size("4096 4096"), ErrorCode::Malformed, "no rows, as a grid of more than 4096"));
  UT_CHECK(refused(b, replaced(s, "samples", "mask"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, replaced(s, h, h.substr(1)), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, replaced(s, h, "../../../../../../../../../../ab"), ErrorCode::Malformed, head));
  UT_CHECK(refused(b, replaced(s, h, hex(empty_grid_hash())), ErrorCode::WrongType, "don't have the hash"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 4"), ErrorCode::WrongType, "don't have the hash"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 nan"), ErrorCode::NotFinite, "NaN"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 -inf"), ErrorCode::NotFinite, "infinity"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 1e999"), ErrorCode::NotFinite, "out of a double's range"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 x"), ErrorCode::Malformed, "a number"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 3.0"), ErrorCode::NotCanonical, "row 1 2 3"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2"), ErrorCode::Malformed, "a number for each column"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "row 1 2 3 4"), ErrorCode::Malformed, "a number for each column"));
  UT_CHECK(refused(b, replaced(s, "row 1 2 3", "line 1 2 3"), ErrorCode::Malformed, "a number for each column"));
  UT_CHECK(refused(b, replaced(s, "grid d1", "value d1"), ErrorCode::MissingInput, "expected `grid d1/5.heights`"));
  UT_CHECK(refused(b, replaced(s, "5.heights", "6.heights"), ErrorCode::MissingInput, "grid d1/5.heights"));
  for (size_t n = 0; n < s.size(); n++) {
    RunValues out;
    Error error;
    UT_CHECK(!reads(b, s.substr(0, n), out, error) && error.message.size() > 0);
  }

  /* 4,096 samples without their rows, and 4,097 with them */
  const Bench most = stats_bench(grid_value(grids().samples, random_grid(64, 64)));
  std::string text = text_of(most);
  text.erase(text.find("  row"));
  UT_CHECK(refused(most, text + "end\n", ErrorCode::Malformed, "as many rows"));
  const Bench more = stats_bench(grid_value(grids().samples, random_grid(4097, 1)));
  text = text_of(more);
  UT_CHECK(text.size() < 200);
  text.insert(text.size() - 4, "  row 1\n");
  UT_CHECK(refused(more, text, ErrorCode::Malformed, "no rows, as a grid of more than 4096"));
}

/* Random damage: an error, or a text that is written the same. */
static void test_damaged_text()
{
  Random rng(78);
  const Bench benches[] = {stats_bench(grid_value(grids().samples, make(2, 3, {1, 2.5, 3, -4, 5, 6}))),
                           stats_bench(grid_value(grids().samples, random_grid(4097, 1)))};
  int accepted = 0;
  for (int i = 0; i < 6000; i++) {
    const Bench &b = benches[i % 2];
    std::string s = text_of(b);
    const size_t from = s.find("\ngrid ");
    for (int n = 1 + rng.below(2); n > 0; n--) {
      const size_t at = from + size_t(rng.below(int(s.size() - from)));
      switch (rng.below(3)) {
      case 0:
        s[at] = " \n0123456789.-\"abx"[rng.below(17)];
        break;
      case 1:
        s.erase(at, 1 + size_t(rng.below(6)));
        break;
      default:
        s.insert(at, s.substr(from + size_t(rng.below(int(s.size() - from))), size_t(rng.below(12))));
        break;
      }
      s.resize(std::max(s.size(), from + 2), '\n');
    }
    RunValues out;
    Error error;
    if (reads(b, s, out, error)) {
      accepted++;
      UT_CHECK(std::string(view(write_values(b.program, *b.table, b.layout, out, graph_of(b)))) == s);
    }
    else {
      UT_CHECK(error.code != ErrorCode::None && error.message.size() > 0);
    }
  }
  UT_CHECK(accepted > 50 && accepted < 5000);
}

/* ---- Hostile files ---- */

static void test_file_form()
{
  const GridPtr g = make(2, 3, {1, 2, 3, 4, 5, 6});
  string why;
  UT_CHECK(write_grid(kFolder, *g, why));
  std::string expected = "ubertopo-grid 1\nsize 2 3\n";
  /* 1 to 6 as little-endian doubles, written here by hand */
  const unsigned char high[6][2] = {{0xf0, 0x3f}, {0, 0x40}, {8, 0x40}, {0x10, 0x40}, {0x14, 0x40}, {0x18, 0x40}};
  for (const auto &two_bytes : high) {
    expected += std::string(6, '\0') + char(two_bytes[0]) + char(two_bytes[1]);
  }
  UT_CHECK(read_bytes(file_name(g->hash())) == expected);
  /* over a file that is there, and the empty grid */
  write_bytes(file_name(g->hash()), expected + "more");
  UT_CHECK(write_grid(kFolder, *g, why) && read_bytes(file_name(g->hash())) == expected);
  UT_CHECK(write_grid(kFolder, *make(0, 0, {}), why));
  UT_CHECK(read_bytes(file_name(empty_grid_hash())) == "ubertopo-grid 1\nsize 0 0\n");
  UT_CHECK(FolderData(kFolder).find(empty_grid_hash(), why)->rows() == 0);
  UT_CHECK(!write_grid(string(kFolder) + "/no/such", *g, why) && contains(why, "can't open"));
}

static void test_wrong_files()
{
  const GridPtr g = make(2, 3, {1, 2, 3, 4, 5, 6});
  const FolderData folder(kFolder);
  const std::string path = file_name(g->hash());
  string why;
  UT_CHECK(write_grid(kFolder, *g, why));
  const std::string good = read_bytes(path);
  auto wrong = [&](const std::string &bytes, const std::string &part) {
    write_bytes(path, bytes);
    string text;
    return !folder.find(g->hash(), text) && contains(text, part) && contains(text, hex(g->hash()) + ".grid");
  };
  const char *head = "doesn't start with the lines";
  auto size = [&](const char *to) { return replaced(good, "size 2 3", to); };
  UT_CHECK(wrong(good.substr(0, good.size() - 1), "cut off"));
  UT_CHECK(wrong(good.substr(0, 25), "cut off"));
  UT_CHECK(wrong(good + '\0', "something after"));
  UT_CHECK(wrong(good + good, "something after"));
  UT_CHECK(wrong("", head));
  UT_CHECK(wrong(replaced(good, "grid 1", "grid 2"), head));
  UT_CHECK(wrong(replaced(good, "1\nsize", "1\r\nsize"), head));
  UT_CHECK(wrong(size("size 02 3"), head));
  UT_CHECK(wrong(size("size 2  3"), head));
  UT_CHECK(wrong(size("size 2"), head));
  UT_CHECK(wrong(size("size 2 3 1"), head));
  UT_CHECK(wrong(size("size 99999999999999999999 1"), head));
  UT_CHECK(wrong(size("size 3 2"), "has the hash"));
  UT_CHECK(wrong(size("size 1 6"), "has the hash"));
  UT_CHECK(wrong(size("size 2 4"), "cut off"));
  UT_CHECK(wrong(size("size 4096 4096"), "cut off")); /* and nothing was allocated for it */
  UT_CHECK(wrong(size("size 4096 4097"), "wrong size: a grid can't have more"));
  UT_CHECK(wrong(size("size 4294967296 4294967296"), "wrong size: a grid can't have more"));
  UT_CHECK(wrong(size("size 9223372036854775807 2"), "wrong size: a grid can't have more"));
  UT_CHECK(wrong(size("size 2305843009213693952 8"), "wrong size: a grid can't have more"));
  UT_CHECK(wrong(size("size 0 6"), "wrong size: a grid needs both"));
  UT_CHECK(wrong(size("size -2 -3"), "wrong size: a grid needs both"));
  for (const unsigned char last : {0x7f, 0xff}) { /* NaN and infinity in the last sample */
    std::string s = good;
    s[s.size() - 1] = char(last);
    s[s.size() - 2] = char(0xf0);
    UT_CHECK(wrong(s, "isn't finite"));
    s[s.size() - 3] = 1;
    UT_CHECK(wrong(s, "isn't finite"));
  }
  /* each byte changed, and the file cut off everywhere */
  for (size_t i = 0; i < good.size(); i++) {
    std::string s = good;
    s[i] = char(s[i] ^ 1);
    UT_CHECK(wrong(s, ""));
    UT_CHECK(wrong(good.substr(0, i), i < 25 ? head : "cut off"));
  }
  /* another grid's file under this name */
  const GridPtr other = random_grid(2, 3);
  UT_CHECK(write_grid(kFolder, *other, why));
  UT_CHECK(wrong(read_bytes(file_name(other->hash())), "has the hash " + hex(other->hash())));

  write_bytes(path, good);
  UT_CHECK(same(*folder.find(g->hash(), why), *g));
  std::filesystem::remove(path);
  UT_CHECK(!folder.find(g->hash(), why) && contains(why, "doesn't exist"));
  std::filesystem::create_directory(path); /* a folder with the file's name */
  why = string();
  UT_CHECK(!folder.find(g->hash(), why) && why.size() > 0);
  std::filesystem::remove(path);
  UT_CHECK(!FolderData("").find(g->hash(), why) && !FolderData(string(kFolder) + "/none").find(g->hash(), why));
}

/* ---- What a run asks for ---- */

/* A run that fails leaves nothing in the cache, and works once the data is there. */
static bool fails_and_recovers(Bench b, const DataSource *data, const Grid &g, const std::string &part)
{
  b.options.data = data;
  const std::string all = "parameter heights: no data for the grid " + hex(g.hash());
  if (!b.fails(ErrorCode::Data, part.c_str()) || !says(b.r.error, ErrorCode::Data, all) || b.r.error.node != 5 ||
      b.cache.size() != 0 || b.r.stats.op_runs != 0) {
    return false;
  }
  MemoryData memory;
  memory.add(GridPtr(&g));
  b.options.data = &memory;
  b.run_ok();
  return gave(b, g) && b.cache.size() == 1 && b.runs("grid.stats") == 1;
}

static void test_missing_data()
{
  const GridPtr g = random_grid(100, 50), other = random_grid(100, 50, 4);
  const Bench b = stats_bench(grid_value(grids().samples, GridName{g->hash(), 100, 50}));
  const std::string size = " of 100 x 50 samples: ";
  const MemoryData empty;
  const Fixed nothing{GridPtr()}, wrong{other};
  const FolderData folder(kFolder);
  UT_CHECK(fails_and_recovers(b, nullptr, *g, size + "the run has no source of data"));
  UT_CHECK(fails_and_recovers(b, &empty, *g, size + "it isn't among the grids in memory"));
  UT_CHECK(fails_and_recovers(b, &nothing, *g, size + "the source of data doesn't have it"));
  UT_CHECK(fails_and_recovers(b, &wrong, *g, size + "the source of data gave one with the hash " + hex(other->hash())));
  UT_CHECK(fails_and_recovers(b, &folder, *g, "doesn't exist"));

  string why;
  UT_CHECK(write_grid(kFolder, *g, why));
  const std::string path = file_name(g->hash()), good = read_bytes(path);
  std::string changed = good;
  changed[good.size() / 2] = char(changed[good.size() / 2] ^ 4);
  write_bytes(path, changed);
  UT_CHECK(fails_and_recovers(b, &folder, *g, "has the hash"));
  write_bytes(path, good.substr(0, good.size() / 2));
  UT_CHECK(fails_and_recovers(b, &folder, *g, "the file is cut off"));
  write_bytes(path, good + "\n");
  UT_CHECK(fails_and_recovers(b, &folder, *g, "something after its samples"));
  write_bytes(path, good);
  Bench ok = b;
  ok.options.data = &folder;
  ok.run_ok();
  UT_CHECK(gave(ok, *g));

  /* inside a group: the error has the instance */
  Bench inner;
  inner.table = &grids().table;
  inner.use(graph_text("def d1 group\n  out 1 float \"sum\"\n  node 5 grid.stats\n  result 1 = 5 sum\n"
                       "def d2 root\n  out 1 float \"sum\"\n  node 30 group d1\n  result 1 = 30 1\n"));
  inner.set("d1", 5, grid_value(grids().samples, GridName{g->hash(), 100, 50}));
  UT_CHECK(inner.fails(ErrorCode::Data, "no data for the grid") && inner.r.error.node == 5);
  UT_CHECK(view(inner.r.error.instance) == "30/5" && view(inner.r.error.def_label) == "d1");
}

/* A text with the right hash and a wrong size. The reader can't notice, and the run does. */
static void test_wrong_size()
{
  const GridPtr g = random_grid(1000, 1000);
  MemoryData memory;
  memory.add(g);
  Bench right = stats_bench(grid_value(grids().samples, g));
  right.options.data = &memory;
  right.run_ok();
  for (const char *size : {"1000 2000", "2000 500", "999 1000", "4096 4096"}) {
    Bench b = right;
    Error error;
    const std::string text = replaced(text_of(right), " 1000 1000\n", " " + std::string(size) + "\n");
    UT_CHECK(reads(right, text, b.values, error));
    /* also if the cache has the right one's result */
    UT_CHECK(b.fails(ErrorCode::Data, "the grid with that hash has 1000 x 1000 samples") && b.cache.size() == 1);
    b.cache.clear();
    UT_CHECK(b.fails(ErrorCode::Data, "the grid with that hash has 1000 x 1000 samples") && b.cache.size() == 0);
  }
  /* a size that would be a small grid needs rows */
  UT_CHECK(refused(right, replaced(text_of(right), " 1000 1000\n", " 10 10\n"), ErrorCode::Malformed, "as many rows"));
}

static void test_asked_once()
{
  const GridPtr g = random_grid(80, 80), other = random_grid(80, 80, 9);
  std::string defs = "def d1 root\n";
  for (int i = 0; i < 10; i++) {
    defs += "  out " + std::to_string(100 + i) + " float \"sum\"\n";
  }
  for (int i = 0; i < 11; i++) { /* the last isn't linked to a result */
    defs += "  node " + std::to_string(10 + i) + " grid.stats\n";
  }
  for (int i = 0; i < 10; i++) {
    defs += "  result " + std::to_string(100 + i) + " = " + std::to_string(10 + i) + " sum\n";
  }
  Bench b;
  b.table = &grids().table;
  b.use(graph_text(defs));
  for (int i = 0; i < 11; i++) {
    b.set("d1", 10 + i, grid_value(grids().samples, GridName{(i == 10 ? other : g)->hash(), 80, 80}));
  }
  MemoryData memory;
  memory.add(g); /* not the one that no result needs */
  const Counting counting(memory);
  b.options.data = &counting;
  b.run_ok();
  UT_CHECK(b.runs("grid.stats") == 10 && counting.asked == 1);
  /* each run asks again, and only for what the cache doesn't have */
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.runs("grid.stats") == 10 && counting.asked == 2);

  /* unchanged: from the cache, with a source that has nothing, and without one */
  const Fixed nothing{GridPtr()};
  const Counting empty(nothing);
  b.options.data = &empty;
  b.run_ok();
  UT_CHECK(b.runs("grid.stats") == 0 && b.hits("grid.stats") == 10 && empty.asked == 0);
  b.options.data = nullptr;
  b.run_ok();
  UT_CHECK(b.r.outputs[9].value().f[0] == sum_of(*g));

  /* one op with the same samples as two types */
  Bench pair;
  pair.table = &grids().table;
  pair.use(graph_text("def d1 root\n  out 1 float \"y\"\n  node 6 grid.two\n    param mode 1\n  result 1 = 6 y\n"));
  pair.set("d1", 6, number(2), Kind::Param, 1);
  pair.set("d1", 6, grid_value(grids().samples, GridName{g->hash(), 80, 80}), Kind::Param, 2);
  pair.set("d1", 6, grid_value(grids().mask, GridName{g->hash(), 80, 80}), Kind::Param, 3);
  const Counting twice(memory);
  pair.options.data = &twice;
  pair.run_ok();
  UT_CHECK(twice.asked == 1 && pair.r.outputs[0].value().f[0] == g->at(0, 0) * 2 + g->at(79, 79));
}

/* ---- By hand ---- */

template <typename F> static double ms(const F &f)
{
  const auto start = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static void times()
{
  string why;
  for (const int side : {1000, 4096}) {
    Vector<double, 1> samples;
    samples.resize(size_t(side) * size_t(side));
    for (int i = 0; i < side * side; i++) {
      samples[i] = i * 0.1;
    }
    GridPtr g, loaded;
    printf("%d x %d samples\n", side, side);
    printf("  make: %.1f ms\n", ms([&] { g = Grid::make(side, side, std::move(samples), why); }));
    printf("  write the file: %.1f ms\n", ms([&] { UT_CHECK(write_grid(kFolder, *g, why)); }));
    const FolderData folder(kFolder);
    printf("  read the file: %.1f ms\n", ms([&] { loaded = folder.find(g->hash(), why); }));
    UT_CHECK(loaded && same(*loaded, *g));
    loaded = GridPtr();
    Bench b = stats_bench(grid_value(grids().samples, g));
    Error error;
    std::string text;
    printf("  check the values: %.4f ms\n", ms([&] { UT_CHECK(valid(b, error)); }));
    printf("  write and read the values' text: %.4f ms\n", ms([&] { b = reread(b, text_of(b)); }));
    b.options.data = &folder;
    printf("  first run, with the file: %.1f ms\n", ms([&] { b.run_ok(); }));
    printf("  again from the cache: %.4f ms\n", ms([&] { b.run_ok(); }));
  }
  Bench b = stats_bench(grid_value(grids().samples, random_grid(64, 64)));
  std::string text;
  printf("64 x 64 samples: write the text %.2f ms", ms([&] { text = text_of(b); }));
  printf(" (%zu bytes), read it %.2f ms\n", text.size(), ms([&] { b = reread(b, text); }));
}

int main(int argc, char **argv)
{
  std::error_code error;
  std::filesystem::remove_all(kFolder, error);
  std::filesystem::create_directories(kFolder, error);
  UT_CHECK(!error);
  if (argc > 1 && strcmp(argv[1], "--times") == 0) {
    times();
  }
  else {
    test_make();
    test_text_and_file();
    test_types_and_order();
    test_empty();
    test_wrong_values();
    test_refused_types();
    test_wrong_text();
    test_damaged_text();
    test_file_form();
    test_wrong_files();
    test_missing_data();
    test_wrong_size();
    test_asked_once();
  }
  std::filesystem::remove_all(kFolder, error);
  UT_CHECK(!error && !std::filesystem::exists(kFolder));
  return ut_test_end();
}
