/* proc/run/cache.h: the limit of the evaluator's cache, what is thrown out and what that costs, and
 * RunLimits::max_bytes (docs/plans/2026-12-23-evaluator-core/runner.md, "The cache"; tests.md, T1 and T2).
 *
 *   test_proc_cache            the tests
 *   test_proc_cache --measure  estimates against litestl's count of allocated bytes, and times */

#include "support/proc/fence.h"
#include "support/proc_graphs.h"
#include "support/proc_sizes.h"

#include "ubertopo/proc/value/data_source.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- What finds an entry ---- */

/* One op of three gets another function, and says so by its build. The cache serves both tables. */
void test_build()
{
  const auto make = [](uint64_t build, OpFn middle) {
    OpTable t;
    string why;
    const OpFn plus_one = [](OpCall &c) { c.give_number(0, c.number(0) + 1); };
    for (const char *name : {"b.first", "b.middle", "b.last"}) {
      const bool is_middle = !strcmp(name, "b.middle");
      OpDef op = make_op(name, 1, {InputDef{"x", kFloat, false, number(0)}}, {{"y", kFloat}});
      op.fn = is_middle ? middle : plus_one;
      op.build = is_middle ? build : 0;
      UT_CHECK(t.add_op(op, why) >= 0);
    }
    return t;
  };
  const OpFn twice = [](OpCall &c) { c.give_number(0, c.number(0) * 2); };
  const OpFn thrice = [](OpCall &c) { c.give_number(0, c.number(0) * 3); };
  const OpFn sum = [](OpCall &c) { c.give_number(0, c.number(0) + c.number(0)); };
  const OpTable first = make(0, twice), second = make(5, thrice), third = make(6, sum);
  Bench b;
  b.table = &first;
  b.use(graph_text("def d1 root\n  out 1 float \"y\"\n  node 5 b.first\n    x = value\n  node 6 b.middle\n    x = 5 y\n"
                   "  node 7 b.last\n    x = 6 y\n  result 1 = 7 y\n"));
  const auto gives = [&](const OpTable &t, double y, int64_t runs) {
    b.table = &t;
    b.run_ok();
    return b.r.outputs[0].value().f[0] == y && b.r.stats.op_runs == runs && b.r.stats.cache_hits == 3 - runs;
  };
  UT_CHECK(gives(first, 3, 3) && gives(second, 4, 2) && gives(first, 3, 0) && gives(second, 4, 0));
  UT_CHECK(gives(third, 3, 1)); /* what comes after an equal result is found */
  UT_CHECK(b.cache.size() == 6);
}

/* ---- What is thrown out ---- */

/* Three chains of two ops. Each value parameter gives its chain another result. */
const char *const kChains = R"(def d1 root
  out 1 float "a"
  out 2 float "b"
  out 3 float "c"
  node 11 t.num
  node 12 t.num
  node 13 t.num
  result 1 = 11 out
  result 2 = 12 out
  result 3 = 13 out
)";

void test_order()
{
  Bench b(graph_text(kChains));
  UT_CHECK(b.cache.limit() == int64_t(512) << 20 && b.cache.bytes() == 0 && b.cache.size() == 0);
  b.run_ok();
  UT_CHECK(b.cache.size() == 3 && b.r.stats.thrown_out.entries == 0 && b.r.stats.thrown_out.bytes == 0);
  const int64_t each = b.cache.bytes() / 3;
  UT_CHECK(each * 3 == b.cache.bytes() && each > 300 && each < 800);
  const Vector<Hash128> first = b.cache.keys();

  /* node 12 gets another value: its old entry is now the longest unused, and the others keep their order */
  b.set("d1", 12, whole(5));
  b.run_ok();
  Vector<Hash128> keys = b.cache.keys();
  UT_CHECK(b.r.stats.op_runs == 1 && keys.size() == 4);
  UT_CHECK(keys[0] == first[1] && keys[1] == first[0] && keys[3] == first[2]);

  /* a lower limit does nothing before a run ends */
  b.cache.set_limit(3 * each);
  UT_CHECK(b.cache.size() == 4 && b.cache.limit() == 3 * each);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && b.r.stats.thrown_out.entries == 1 && b.r.stats.thrown_out.bytes == each);
  UT_CHECK(b.cache.size() == 3 && b.cache.bytes() == 3 * each && !b.cache.remove(*b.table, first[1]));
  b.set("d1", 12, whole(0));
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 1 && b.cache.size() == 3);

  /* one byte less, and one more entry goes: the one that was looked up first */
  b.cache.set_limit(3 * each - 1);
  b.run_ok();
  keys = b.cache.keys();
  UT_CHECK(b.r.stats.op_runs == 0 && keys.size() == 2 && keys[0] == first[1] && keys[1] == first[2]);

  b.cache.clear();
  UT_CHECK(b.cache.size() == 0 && b.cache.bytes() == 0 && b.cache.keys().size() == 0);
  UT_CHECK(b.cache.limit() == 3 * each - 1);
}

/* A run that fails throws out as well, and keeps what it made if there is room. */
void test_failed_run()
{
  const std::string text = graph_text(R"(def d1 root
  out 1 body "a"
  node 11 t.box
    a = value
  node 12 t.merge
    a = 11 out
    b = 11 out
  result 1 = 12 out
)");
  Bench b(text);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "both bodies have an element"));
  UT_CHECK(b.cache.size() == 1 && b.r.stats.op_runs == 2 && b.r.stats.thrown_out.entries == 0);
  b.cache.set_limit(0);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "both bodies have an element"));
  UT_CHECK(b.cache.size() == 0 && b.cache.bytes() == 0 && b.r.stats.thrown_out.entries == 1);
  UT_CHECK(b.r.stats.op_runs == 1 && b.r.stats.cache_hits == 1);
}

/* A strict run that is refused is no run for the cache, even if the limit is too low for what is there. */
void test_refused_strict_run()
{
  OpTable table = element_table().table;
  OpDef op = make_op("any.fast", 1, {}, {{"out", kFloat}});
  op.fn = [](OpCall &c) { c.give_number(0, 3); };
  string why;
  UT_CHECK(table.add_op(op, why) >= 0);
  Bench b;
  b.table = &table;
  b.use(graph_text("def d1 root\n  out 1 float \"a\"\n  out 2 float \"b\"\n  node 7 any.fast\n  node 8 t.num\n"
                   "  result 1 = 7 out\n  result 2 = 8 out\n"));
  b.run_ok();
  const Vector<Hash128> before = b.cache.keys();
  const int64_t bytes = b.cache.bytes();
  b.cache.set_limit(0);
  b.options.tier = RunTier::Strict;
  UT_CHECK(b.fails(ErrorCode::NotStrict, "op any.fast isn't exact"));
  const Vector<Hash128> after = b.cache.keys();
  UT_CHECK(before.size() == 2 && after.size() == 2 && after[0] == before[0] && after[1] == before[1]);
  UT_CHECK(b.cache.bytes() == bytes && b.r.stats.thrown_out.entries == 0 && b.r.stats.cache_hits == 0);
  b.options.tier = RunTier::Fast;
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && b.r.stats.thrown_out.entries == 2 && b.cache.size() == 0);
}

/* ---- Objects count once ---- */

/** A body in the root goes through @p count instances of a group. With @p different each has a body of its
 * own. The body is a box at each of @p posts stations, or one box if that is 0. */
SpikeBench instances(int count, int posts, bool different)
{
  std::string text = "def d1 group\n  in 1 body \"body\"\n  out 2 body \"body\"\n  result 2 = in 1\ndef d2 root\n";
  std::string nodes, results;
  const auto box = [](int id) {
    return "  node " + std::to_string(id) + " body.box\n    size_x = value\n    size_y = value\n    size_z = value\n";
  };
  nodes = box(1);
  if (posts > 0) {
    nodes += "  node 2 doc.curve\n  node 3 curve.stations\n    path = 2 path\n    spacing = value\n"
             "  node 4 body.place\n    body = 1 body\n    points = 3 points\n";
  }
  for (int i = 0; different && i < count; i++) {
    nodes += box(10 + i);
  }
  for (int i = 0; i < count; i++) {
    const std::string n = std::to_string(200000 + i), id = std::to_string(100000 + i);
    text += "  out " + n + " body \"b\"\n";
    const std::string source = different ? std::to_string(10 + i) : posts > 0 ? "4" : "1";
    nodes += "  node " + id + " group d1\n    1 = " + source + " body\n";
    results += "  result " + n + " = " + id + " 2\n";
  }
  SpikeBench b;
  b.limits.max_interface = 1000;
  b.use(graph_text(text + nodes + results));
  /* the values in the order of value_slots(): all sizes differ a little */
  double size = 1;
  for (int d : b.layout.order) {
    for (Value &v : b.values.defs[d]) {
      if (v.type == spike_table().types.curve) {
        v.rows.append(SnapshotRow{path_id(0), {0, 0, 0, 0}});
        v.rows.append(SnapshotRow{path_id(1), {2.5 * (posts - 1), 0, 0, 0}});
      }
      else {
        v.f[0] = size += 1e-4;
      }
    }
  }
  if (posts > 0) {
    b.set("d2", 3, number(2.5 * (1 - 1e-9)), ValueSlot::Kind::Input, 1);
  }
  return b;
}

void test_sizes()
{
  for (int stations : {10, 100}) {
    Fence f;
    straight(f, stations);
    f.run_ok();
    UT_CHECK(good_size("the fence", measure(f)));
    Fence g(wrapped(read_file("fence.graph.txt")));
    copy_values(f, g);
    g.run_ok();
    UT_CHECK(good_size("the fence in a group", measure(g)));
  }
  SpikeBench boxes = instances(200, 0, true);
  boxes.run_ok();
  UT_CHECK(boxes.cache.size() == 600 && good_size("200 boxes", measure(boxes)));

  /* one body in 1,000 instances: one object, and an unchanged run repeats nothing */
  SpikeBench one = instances(1000, 25, false);
  one.run_ok();
  UT_CHECK(one.cache.size() == 4 + 2000 && one.r.stats.thrown_out.entries == 0);
  const Object *body = one.r.outputs[0].object();
  bool shared = true;
  for (const Datum &v : one.r.outputs) {
    shared = shared && v.object() == body;
  }
  UT_CHECK(shared);
  one.run_ok();
  UT_CHECK(one.r.stats.op_runs == 0 && one.r.stats.rename_hits == 2000 && one.r.stats.renames.values == 0);
  UT_CHECK(good_size("one body in 1000 instances", measure(one)));

  /* it goes with its last holder */
  SpikeBench few = instances(3, 25, false);
  few.run_ok();
  const int64_t object = few.cache.object_bytes(*few.table, few.r.outputs[0].type(), *few.r.outputs[0].object());
  Vector<Hash128> keys = few.cache.keys();
  int64_t largest = 0;
  for (size_t i = 0; i < keys.size(); i++) {
    const int64_t before = few.cache.bytes();
    UT_CHECK(few.cache.remove(*few.table, keys[int(i)]) && !few.cache.remove(*few.table, keys[int(i)]));
    const int64_t gone = before - few.cache.bytes();
    UT_CHECK(gone > 0 && (gone > object) == (i + 1 == keys.size()));
    largest = std::max(largest, gone);
  }
  UT_CHECK(largest > object && few.cache.bytes() == 0 && few.cache.size() == 0);
}

/* ---- RunLimits::max_bytes ---- */

int64_t run_bytes(const RunStats &s)
{
  return s.given_bytes + s.result_bytes + s.renamed_bytes;
}

void test_max_bytes()
{
  SpikeBench b = instances(1000, 25, false);
  b.run_ok();
  const RunStats all = b.r.stats;
  const int64_t body = b.cache.object_bytes(*b.table, b.r.outputs[0].type(), *b.r.outputs[0].object());
  const int64_t ids = all.renamed_bytes;
  /* the body once; and 2,000 books, of which the 1,000 inside a group list the 14 x 25 ids of vertices and faces, which
   * are all from outside. They have no room for more. */
  UT_CHECK(all.result_bytes > body && all.result_bytes < 2 * body);
  const int64_t listed = 1000 * 350 * int64_t(sizeof(IdBook::Level));
  UT_CHECK(ids > listed && ids < listed + 2000 * 600);
  /* from the cache it is the same */
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && run_bytes(b.r.stats) == run_bytes(all) && b.r.stats.renamed_bytes == ids);

  b.options.limits.max_bytes = run_bytes(all);
  b.run_ok();
  for (const bool cached : {true, false}) {
    if (!cached) {
      b.cache.clear();
    }
    b.options.limits.max_bytes = run_bytes(all) - 1;
    /* the last group node that is evaluated */
    UT_CHECK(b.fails(ErrorCode::TooLarge, "d2/100999 (instance 100999): the values of the run take too many bytes"));
    b.options.limits.max_bytes = body + ids / 2;
    UT_CHECK(b.fails(ErrorCode::TooLarge, "the values of the run take too many bytes") && b.r.error.node > 100000);
    b.options.limits.max_bytes = body / 2;
    UT_CHECK(b.fails(ErrorCode::TooLarge, "d2/4 (instance 4)"));
    b.options.limits.max_bytes = 1000;
    UT_CHECK(b.fails(ErrorCode::TooLarge, "take too many bytes"));
    UT_CHECK(b.r.stats.op_runs == 0 && b.r.stats.cache_hits == 0);
  }

  /* a body for each instance, with a limit that is enough for one body and all ids */
  SpikeBench same = instances(1000, 0, false), other = instances(1000, 0, true);
  same.run_ok();
  /* room for the literals of the other one as well */
  other.run_ok();
  other.cache.clear();
  other.options.limits.max_bytes = run_bytes(same.r.stats) + other.r.stats.given_bytes;
  UT_CHECK(other.fails(ErrorCode::TooLarge, "the values of the run take too many bytes") && other.r.error.node >= 10);
  same.options.limits.max_bytes = other.options.limits.max_bytes;
  same.run_ok();
}

/* A switch passes on the value of its side, which counts once. A literal that is too large names its node. */
void test_what_counts_once()
{
  const char *const plain = R"(def d1 root
  out 1 body "a"
  node 11 t.box
    a = value
  node 12 t.odd
    a = value
  result 1 = 11 out
)";
  const char *const switched = R"(def d1 root
  out 1 body "a"
  node 11 t.box
    a = value
  node 12 t.odd
    a = value
  node 13 switch.body
    choice = 12 out
    no = 11 out
    yes = 11 out
  result 1 = 13 value
)";
  Bench a(graph_text(plain)), b(graph_text(switched));
  a.run_ok();
  b.run_ok();
  /* what is more is the choice, one Datum with a bool */
  const Datum choice(*b.table, [] {
    Value v;
    v.type = kBool;
    return v;
  }());
  UT_CHECK(b.r.stats.result_bytes == a.r.stats.result_bytes + choice.own_bytes() && a.r.stats.renamed_bytes == 0);

  Bench s(graph_text("def d1 root\n  out 1 string \"s\"\n  node 4 t.num\n  node 5 t.num\n"
                     "  result 1 = value\n"));
  s.run_ok();
  const int64_t small = s.r.stats.given_bytes;
  Value &long_text = s.values.defs[0].last();
  for (int i = 0; i < 100000; i++) {
    long_text.s += 'a';
  }
  s.options.limits.max_bytes = small + 100000;
  UT_CHECK(s.fails(ErrorCode::TooLarge, "take too many bytes") && s.r.error.node == 0 && s.r.error.def == 0);
  s.options.limits.max_bytes = small + 200000;
  s.run_ok();
  s.options.limits.max_bytes = small / 2;
  UT_CHECK(s.fails(ErrorCode::TooLarge, "take too many bytes") && s.r.error.node == 5);
}

/* ---- Grids ---- */

struct GridBench : Bench {
  OpTable own = element_table().table;
  GridPtr grid;
  MemoryData data;

  explicit GridBench(int side)
  {
    string why;
    TypeDef def;
    def.kind = TypeKind::Grid;
    def.name = "samples";
    const TypeId samples = own.add_type(def, why);
    OpDef op = make_op("grid.last", 1, {}, {{"v", kFloat}}, {{"heights", samples, false, Value()}});
    op.fn = [](OpCall &c) { c.give_number(0, c.grid(0).at(c.grid(0).rows() - 1, 0)); };
    UT_CHECK(own.add_op(op, why) >= 0);
    table = &own;
    use(graph_text("def d1 root\n  out 1 float \"a\"\n  node 5 grid.last\n  node 6 grid.last\n  node 7 t.add\n"
                   "    a = 5 v\n    b = 6 v\n  result 1 = 7 out\n"));
    Vector<double, 1> v;
    for (int i = 0; i < side * side; i++) {
      v.append(double(i % 5));
    }
    grid = Grid::make(side, side, std::move(v), why);
    data.add(grid);
    for (int node : {5, 6}) {
      set("d1", node, grid_value(samples, GridName{grid->hash(), side, side}));
    }
    options.data = &data;
  }
};

/* A lost entry of an op with a grid needs the grid again. The grid counts, once for both ops. */
void test_grids()
{
  GridBench b(100);
  b.run_ok();
  const double out = b.r.outputs[0].value().f[0];
  const int64_t given = b.r.stats.given_bytes;
  UT_CHECK(b.r.stats.op_runs == 3 && given > b.grid->bytes() && given < b.grid->bytes() + 4000);
  UT_CHECK(b.grid->bytes() >= 80000 && b.grid->bytes() < 160000);
  b.options.data = nullptr;
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && b.r.stats.given_bytes < 4000);
  /* the results of the two grid ops, one after the other */
  for (int i = 0; i < 2; i++) {
    b.cache.remove(*b.table, b.cache.keys()[i]);
    UT_CHECK(b.fails(ErrorCode::Data, "the run has no source of data") && b.r.error.node == 5 + i);
    b.options.data = &b.data;
    b.run_ok();
    UT_CHECK(b.r.stats.op_runs == 1 && b.r.stats.given_bytes == given && b.r.outputs[0].value().f[0] == out);
    b.options.data = nullptr;
    b.run_ok();
  }
  b.cache.clear();
  b.options.data = &b.data;
  b.options.limits.max_bytes = b.grid->bytes();
  UT_CHECK(b.fails(ErrorCode::TooLarge, "d1/5 (instance 5): the values of the run take too many bytes"));
  UT_CHECK(b.r.stats.op_runs == 0);
  b.options.limits.max_bytes = b.grid->bytes() + 8000;
  /* T1 with a grid: room for all three entries, for one and for none */
  const int64_t limits[] = {Cache::kDefaultLimit, 800, 0};
  for (int i = 0; i < 3; i++) {
    b.cache.clear();
    b.cache.set_limit(limits[i]);
    b.run_ok();
    UT_CHECK(b.r.stats.op_runs == 3 && b.r.outputs[0].value().f[0] == out);
    b.run_ok();
    UT_CHECK(b.r.stats.op_runs == (i == 0 ? 0 : i == 1 ? 2 : 3) && b.r.outputs[0].value().f[0] == out);
  }
}

/* ---- T1: no limit changes a result ---- */

/** The bytes of the outputs and the state, or the error. */
std::string text_of(const RunResult &r)
{
  const OpTable &table = element_table().table;
  string out = r.error.describe();
  out += '\n';
  for (const Datum &v : r.outputs) {
    append_hash(out, v.hash());
    if (v.object()) {
      string bytes;
      table.type(v.type())->fns.write(*v.object(), bytes);
      append_quoted(out, view(bytes));
    }
    else if (!v.is_none()) {
      append_literal(out, table, v.value());
    }
    out += '\n';
  }
  append(out, view(write_state(table, r.state)));
  return std::string(view(out));
}

void test_limits(int graphs)
{
  constexpr int64_t kLimits[] = {Cache::kDefaultLimit, 10000, 0};
  int64_t op_runs[3] = {}, thrown[3] = {}, hits[3] = {};
  int differ = 0, over = 0;
  for (int seed = 1; seed <= graphs; seed++) {
    Random rng{uint64_t(seed)};
    RandomGraph g;
    GraphMaker maker(g, rng);
    maker.make();
    Cache caches[3];
    State states[3];
    for (int run = 0; run < 5; run++) {
      if (run > 0 && rng.below(4) != 0) {
        maker.change_values(6);
      }
      if (run > 0 && rng.below(3) == 0) {
        maker.change_graph();
      }
      std::string want;
      for (int i = 0; i < 3; i++) {
        caches[i].set_limit(kLimits[i]);
        RunResult r;
        proc::run(g.program, element_table().table, g.layout, g.values, states[i], caches[i], g.options, r);
        states[i] = r.state;
        const std::string got = text_of(r);
        want = i == 0 ? got : want;
        differ += got != want;
        over += caches[i].bytes() > kLimits[i];
        op_runs[i] += r.stats.op_runs;
        hits[i] += r.stats.cache_hits + r.stats.rename_hits;
        thrown[i] += r.stats.thrown_out.entries;
      }
    }
    UT_CHECK(caches[2].size() == 0 && caches[2].bytes() == 0);
  }
  printf("%d graphs, 5 runs each, with no limit, 10 kB and 0: %d differ\n", graphs, differ);
  for (int i = 0; i < 3; i++) {
    printf("  %lld ops run, %lld results found, %lld entries thrown out\n", (long long)op_runs[i], (long long)hits[i],
           (long long)thrown[i]);
  }
  UT_CHECK(differ == 0 && over == 0 && thrown[0] == 0 && thrown[1] > 0 && thrown[2] > thrown[1]);
  UT_CHECK(op_runs[0] < op_runs[1] && op_runs[1] < op_runs[2]);
}

/* ---- T2: a lost entry costs one op or one rename ---- */

int64_t lookups_missed(const RunStats &now, const RunStats &full)
{
  return full.cache_hits + full.rename_hits - now.cache_hits - now.rename_hits;
}

void test_lost_entries(int graphs)
{
  int used = 0, entries = 0, ops = 0, renames = 0, wrong = 0;
  for (int seed = 1; seed <= graphs; seed++) {
    Random rng{uint64_t(seed) + 100000};
    RandomGraph g;
    GraphMaker maker(g, rng);
    maker.make();
    const OpTable &table = element_table().table;
    State state;
    Cache cache;
    RunResult r;
    const auto run_once = [&] { return proc::run(g.program, table, g.layout, g.values, state, cache, g.options, r); };
    /* until the state stays */
    bool settled = false, ok = true;
    for (int i = 0; i < 8 && ok && !settled; i++) {
      ok = run_once();
      settled = ok && hash_state(r.state) == hash_state(state);
      state = r.state;
    }
    if (!settled) {
      continue;
    }
    cache.clear();
    UT_CHECK(run_once() && run_once());
    const RunStats full = r.stats;
    const std::string want = text_of(r);
    const Vector<Hash128> keys = cache.keys();
    wrong += full.op_runs != 0;
    used++;
    for (const Hash128 &key : keys) {
      entries++;
      UT_CHECK(cache.remove(table, key));
      const bool good = run_once();
      const int64_t missed = lookups_missed(r.stats, full);
      ops += int(r.stats.op_runs);
      renames += int(missed - r.stats.op_runs);
      wrong += !good || missed != 1 || r.stats.op_runs > 1 || cache.size() != keys.size() || text_of(r) != want;
    }
  }
  printf("%d of %d graphs settle: %d entries thrown out one at a time, %d ops and %d renames done again, "
         "%d wrong\n",
         used, graphs, entries, ops, renames, wrong);
  UT_CHECK(wrong == 0 && used > graphs / 2 && ops + renames == entries && ops > entries / 10 && renames > entries / 10);
}

/* ---- Measuring ---- */

void print_sizes()
{
  {
    const Body first; /* registers the names of the columns */
    const size_t before = litestl::alloc::getMemorySize();
    const Body empty;
    printf("an empty body takes %lld bytes besides its own block; the estimate for the whole is %lld\n",
           (long long)(litestl::alloc::getMemorySize() - before),
           (long long)spike_table().table.type(spike_table().types.body)->fns.bytes(empty));
  }
  printf("the cache after a first run, by its estimate and by litestl's count\n");
  for (int stations : {10, 100, 1000}) {
    Fence f;
    straight(f, stations);
    f.run_ok();
    const Datum &body = f.r.outputs[0];
    const int64_t counted = f.cache.object_bytes(*f.table, body.type(), *body.object());
    string why;
    proc_spike::BodyArrays arrays;
    UT_CHECK(proc_spike::read_body(f.body(0), arrays, why));
    const size_t before = litestl::alloc::getMemorySize();
    Body copy;
    UT_CHECK(proc_spike::build_body(arrays, copy.k, why));
    /* a Body on the stack: its own block isn't in litestl's count */
    print(("the fence's body, " + std::to_string(stations) + " stations").c_str(),
          Size{counted, int64_t(litestl::alloc::getMemorySize() - before) + int64_t(sizeof(Body)) + kBlockBytes});
    const RunStats s = f.r.stats;
    print("  its cache", measure(f));
    printf("  %-52s %10.3f MB given, %.3f MB results, %.3f MB renamed\n", "  its run", double(s.given_bytes) * 1e-6,
           double(s.result_bytes) * 1e-6, double(s.renamed_bytes) * 1e-6);
    Fence g(wrapped(read_file("fence.graph.txt")));
    copy_values(f, g);
    g.run_ok();
    const RunStats t = g.r.stats;
    print("  its cache, with the fence in one more group", measure(g));
    printf("  %-52s %10.3f MB given, %.3f MB results, %.3f MB renamed\n", "  its run", double(t.given_bytes) * 1e-6,
           double(t.result_bytes) * 1e-6, double(t.renamed_bytes) * 1e-6);
  }
  for (int posts : {0, 25, 1000}) {
    SpikeBench b = instances(1000, posts, false);
    b.run_ok();
    const std::string vertices = std::to_string(std::max(1, posts) * 8);
    print(("one body of " + vertices + " vertices in 1000 instances").c_str(), measure(b));
  }
  SpikeBench b = instances(1000, 0, true);
  b.run_ok();
  print("1000 bodies of 8 vertices, each in an instance", measure(b));
  Bench n(graph_text(kChains));
  n.run_ok();
  print("three numbers", measure(n));
}

/* Many small entries, of which each run needs none of the old ones. */
void print_trim_times()
{
  constexpr int kNodes = 1000;
  std::string nodes, text = "def d1 root\n";
  for (int i = 1; i <= kNodes; i++) {
    const std::string n = std::to_string(i);
    text += "  out " + std::to_string(kNodes + i) + " float \"n\"\n";
    nodes += "  node " + n + " t.num\n";
  }
  text += nodes;
  for (int i = 1; i <= kNodes; i++) {
    text += "  result " + std::to_string(kNodes + i) + " = " + std::to_string(i) + " out\n";
  }
  Bench b;
  b.limits.max_interface = kNodes;
  b.use(graph_text(text));
  int64_t next = 0;
  const auto fresh = [&] {
    for (Value &v : b.values.defs[0]) {
      v.i = next++;
    }
  };
  for (int entries : {10000, 100000, 1000000}) {
    b.cache.clear();
    b.cache.set_limit(Cache::kDefaultLimit * 8);
    while (int(b.cache.size()) < entries) {
      fresh();
      b.run_ok();
    }
    const int64_t bytes = b.cache.bytes();
    const double room = median_ms(21, [&] { b.run_ok(); });
    b.cache.set_limit(bytes);
    const double full = median_ms(21, [&] {
      fresh();
      b.run_ok();
    });
    UT_CHECK(b.r.stats.thrown_out.entries == kNodes);
    Cache copy = b.cache;
    b.r = RunResult();
    copy.set_limit(0);
    b.cache.clear();
    const auto start = std::chrono::steady_clock::now();
    const Cache::Thrown all = copy.trim(*b.table);
    const double one = ms_since(start);
    printf("%8d entries, %6.1f MB: 1000 lookups in %.3f ms; 1000 new results, with 1000 thrown out, in %.3f ms; "
           "all %lld thrown out in %.1f ms\n",
           entries, double(bytes) * 1e-6, room, full, (long long)all.entries, one);
  }
}

void print_fence_times()
{
  Fence f;
  straight(f, 1000);
  f.run_ok();
  f.run_ok();
  f.run_ok();
  printf("the fence with 1000 stations: unchanged %.4f ms", median_ms(201, [&] { f.run_ok(); }));
  UT_CHECK(f.r.stats.op_runs == 0);
  f.cache.set_limit(0);
  f.run_ok();
  printf(", with a limit of 0 %.1f ms", median_ms(5, [&] { f.run_ok(); }));
  f.cache.set_limit(Cache::kDefaultLimit);
  f.run_ok();
  double y = 0;
  printf(", its path changed %.1f ms", median_ms(9, [&] {
           straight(f, 1000, y += 1e-3);
           f.run_ok();
         }));
  /* each change leaves an old version behind, up to the limit */
  int runs = 0;
  while (f.r.stats.thrown_out.entries == 0 && runs++ < 100) {
    straight(f, 1000, y += 1e-3);
    f.run_ok();
  }
  printf(", with the cache full after %d more %.1f ms\n", runs, median_ms(9, [&] {
           straight(f, 1000, y += 1e-3);
           f.run_ok();
         }));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_sizes();
    print_fence_times();
    print_trim_times();
    return ut_test_end();
  }
  const auto start = std::chrono::steady_clock::now();
  test_build();
  test_order();
  test_failed_run();
  test_refused_strict_run();
  test_sizes();
  test_max_bytes();
  test_what_counts_once();
  test_grids();
  test_limits(300);
  test_lost_entries(150);
  printf("%.2f s\n", ms_since(start) / 1000);
  return ut_test_end();
}
