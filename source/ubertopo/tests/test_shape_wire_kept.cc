/* wire.span finds the wires of its earlier calls in the run's cache (OpCall::find_kept()), and only those that are the
 * same. docs/plans/2026-12-26-bodies-as-copies/wires-kept-test.md lists the wrong builds that a test here has to find. */

#include "support/placed_mesh_check.h"
#include "support/proc_rig.h"
#include "support/proc_site.h"
#include "support/shape_wires.h"

#include "ubertopo/shape/wire/wire_list.h"

#include <algorithm>
#include <chrono>
#include <set>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- Reading a run ---- */

/* A type's functions from the table. */
const TypeFns &fns_of(const OpTable &table, const Datum &v)
{
  return table.type(v.type())->fns;
}

/* All that a host gets: the hashes and the texts of the outputs and their wires, or the error. */
std::string seen(const OpTable &table, const RunResult &r)
{
  std::string out = r.error.describe().c_str();
  Vector<shape::PlacedBody, 1> bodies;
  string why;
  for (const Datum &v : r.outputs) {
    string bytes;
    fns_of(table, v).write(*v.object(), bytes);
    out += "\n" + hash_text(v.hash()) + " " + hash_text(v.content_hash()) + " " +
           hash_text(ident::derive(ident::tag::TestOnly, view(bytes)));
    UT_CHECK(add_bodies(table, v.type(), v, "output", bodies, why) != shape::BodyList::Wrong);
  }
  shape::PlacedMesh mesh;
  shape::WireList wires;
  UT_CHECK(build_placed_mesh({bodies.data(), bodies.size()}, shape::MeshLimits(), mesh, why));
  UT_CHECK(build_wire_list({mesh.placements.data(), mesh.placements.size()}, shape::kMostWires, wires, why));
  return out + "\n" + std::to_string(wires.count()) + " wires " + hash_text(wires.content);
}
/* The same graph with nothing kept. */
std::string seen_fresh(const Bench &b)
{
  Cache cache;
  RunResult r;
  proc::run(b.program, *b.table, b.layout, b.values, State(), cache, b.options, r);
  return seen(*b.table, r);
}
bool same_as_fresh(const Bench &b)
{
  return seen(*b.table, b.r) == seen_fresh(b);
}

/* What the last run made and found, for a message and to compare. */
struct Kept {
  int64_t made, found;
  bool operator==(const Kept &) const = default;
};
bool kept(const Bench &b, int64_t made, int64_t found)
{
  const Kept got = {b.r.stats.kept_made, b.r.stats.kept_hits};
  if (!(got == Kept{made, found})) {
    fprintf(stderr, "%lld made and %lld found\n", (long long)got.made, (long long)got.found);
  }
  return got == Kept{made, found};
}

const Prototype &proto(const Collection &wires, int row)
{
  return prototype_in(*wires.find(kPrototypeColumn), row);
}
/* The ids of a wire and of its ends, in the order of the values. */
std::vector<PersistentId> ids_of(const OpTable &table, const Collection &wires, int row)
{
  const Datum &body = proto(wires, row).content();
  IdList ids;
  fns_of(table, body).ids(*body.object(), ids);
  return {ids.elements.begin(), ids.elements.end()};
}
bool share_ids(const std::vector<PersistentId> &a, const std::vector<PersistentId> &b)
{
  const std::set<PersistentId> ids(b.begin(), b.end());
  return std::any_of(a.begin(), a.end(), [&](const PersistentId &id) { return ids.count(id) > 0; });
}

/* ---- A power line ---- */

constexpr int kPoles = 30;
/* The poles next to one that moved turn a little, so four spans change. Each has three conductors and an earth wire. */
constexpr int64_t kFewWires = 16;

/* A line along x. The pole in the middle is @p moved to the side. */
PathPoints poles(double moved, double y = 0)
{
  PathPoints out;
  for (int i = 0; i < kPoles; i++) {
    out.push_back({"p" + std::to_string(i), i * 40.0, y + (i == kPoles / 2 ? moved : 0)});
  }
  return out;
}
/* The different wires of a power line. The two calls of wire.span share none, as the earth wire is thinner. */
int64_t wires_in(const Site &s)
{
  return prototypes_of(s.rows(kConductorRows)) + prototypes_of(s.rows(kEarthRows));
}
/* Whether the last run made only the wires at the pole that moved. */
bool made_few(const Site &s)
{
  const RunStats &stats = s.r.stats;
  const bool good = s.runs("wire.span") == 2 && stats.kept_made > 0 && stats.kept_made <= kFewWires &&
                    stats.kept_made + stats.kept_hits == wires_in(s) && stats.kept_hits > 40;
  if (!good) {
    fprintf(stderr, "%lld calls, %lld made, %lld found, %lld wires\n", (long long)s.runs("wire.span"),
            (long long)stats.kept_made, (long long)stats.kept_hits, (long long)wires_in(s));
  }
  return good;
}
/* On ground that is hardly uneven, so that nearly every span has its own wire, but a pole that moves changes only the
 * height of the poles after it by less than a step. */
Site long_line(const OpTable &table = product_table())
{
  Site s("power_line", table);
  s.spacing(41).rise(3e-4).path(poles(0));
  return s;
}

void test_moved_pole()
{
  Site s = long_line();
  s.run_ok();
  const int64_t all = wires_in(s);
  UT_CHECK(kept(s, all, 0) && all > 45);
  s.path(poles(0.5)).run_ok();
  UT_CHECK(made_few(s) && same_as_fresh(s));
  printf("  %lld wires, and a pole that moves makes %lld\n", (long long)all, (long long)s.r.stats.kept_made);
  /* nothing changed, so the op isn't called */
  s.run_ok();
  UT_CHECK(kept(s, 0, 0) && s.r.stats.op_runs == 0);
}

/* Runs that don't use the wires, or none of them, don't lose them. */
void test_not_forgotten()
{
  Site s = long_line();
  s.run_ok();
  s.path(poles(0.5)).run_ok();
  /* undo: the whole result is there */
  s.path(poles(0)).run_ok();
  UT_CHECK(s.runs("wire.span") == 0 && kept(s, 0, 0));
  s.path(poles(0.6)).run_ok();
  UT_CHECK(made_few(s) && same_as_fresh(s));
  /* an edit that no wire depends on */
  s.give(kPoleMaterial, text_value("larch")).run_ok();
  UT_CHECK(s.r.stats.kept_made == 0);
  s.path(poles(0.7)).run_ok();
  UT_CHECK(made_few(s) && same_as_fresh(s));
  /* a run that fails before it gets to a wire, and one that fails in wire.span */
  s.path(poles(0.8)).options.limits.max_op_runs = 1;
  UT_CHECK(s.fails(ErrorCode::TooLarge, "too many ops") && kept(s, 0, 0));
  s.options.limits = RunLimits();
  s.give(kSag, number(0));
  UT_CHECK(s.fails(ErrorCode::OpFailed, "sag is 0"));
  s.give(kSag, number(1.2)).path(poles(0.9)).run_ok();
  UT_CHECK(made_few(s) && same_as_fresh(s));

  /* two lines in turn, with one cache as in a document */
  Site other = long_line();
  other.give(kOfSpan, number(35)).path(poles(0, 100));
  std::swap(s.cache, other.cache);
  other.run_ok();
  UT_CHECK(other.r.stats.kept_made > 45);
  for (int i = 1; i <= 3; i++) {
    std::swap(s.cache, other.cache);
    s.path(poles(1 + 0.1 * i)).run_ok();
    UT_CHECK(made_few(s) && same_as_fresh(s));
    std::swap(s.cache, other.cache);
    other.path(poles(1 + 0.1 * i, 100)).run_ok();
    UT_CHECK(made_few(other) && same_as_fresh(other));
  }
}

/* ---- The key ---- */

/* Three spans of different heights, and the second again in another direction and place. In another order they are
 * another input for wire.span, with the same wires. */
PairTable four_pairs(bool reversed = false)
{
  PairTable t;
  t.rows = {pair_at({0, 0, 0}, {40, 0, 0}), pair_at({40, 0, 0}, {80, 0, 3}), pair_at({80, 0, 3}, {120, 0, 1}),
            pair_at({500, 7, 90}, {500, 47, 93})};
  if (reversed) {
    std::reverse(t.rows.begin(), t.rows.end());
  }
  return t;
}

/* Every input of a wire's shape, each changed alone. */
void test_each_input()
{
  const Hung base = {1, 0.01, 0, "steel"};
  Hung sag = base, radius = base, material = base, of_span = base;
  sag.sag = 1.5;
  radius.radius = 0.02;
  material.material = "copper";
  of_span.of_span = 20;
  const Hung changed[] = {sag, radius, material, of_span};
  WireBench b;
  for (const Hung &w : changed) {
    b.cache.clear();
    b.of(four_pairs(), base);
    UT_CHECK(kept(b, 3, 0) && same_as_fresh(b));
    const Collection &wires = b.of(four_pairs(), w);
    UT_CHECK(kept(b, 3, 0) && same_as_fresh(b));
    const WireShape shape(body_of(wires, 0));
    UT_CHECK(shape.radius == w.radius && shape.material == w.material);
    /* both kinds are there now */
    b.of(four_pairs(true), base);
    UT_CHECK(kept(b, 0, 3) && same_as_fresh(b));
    b.of(four_pairs(true), w);
    UT_CHECK(kept(b, 0, 3) && same_as_fresh(b));
  }
  /* the direction and the place aren't in it */
  PairTable turned = four_pairs();
  for (FramePair &p : turned.rows) {
    for (Frame *f : {&p.from, &p.to}) {
      const double x = f->at[0];
      f->at[0] = 300 - f->at[1];
      f->at[1] = x;
      f->at[2] += 5;
    }
  }
  b.of(turned, base);
  UT_CHECK(kept(b, 0, 3) && same_as_fresh(b));
}

/* Calls in one graph have one cache and different nodes. In a group that is used twice, a node has the same number
 * twice. So here the calls that differ only in an input are instances of one group. */
void test_calls_of_one_graph()
{
  pair_tables().resize(1);
  pair_tables()[0] = four_pairs();
  const Hung kinds[] = {{1, 0.01, 0, "steel"}, {1.5, 0.01, 0, "steel"}, {1, 0.02, 0, "steel"}, {1, 0.01, 0, "copper"}};
  WireBench b(std::vector<const DefMaker *>{});
  DefMaker d(*b.table, "d1"), root(*b.table, "d2");
  const std::string sag = d.in("float"), radius = d.in("float"), material = d.in("string");
  d.out("coll", d.add("wire.span", {{"pairs", d.add("test.pairs", {})},
                                    {"sag", sag},
                                    {"radius", radius},
                                    {"of_span", number(0)},
                                    {"material", material}}));
  for (const Hung &w : kinds) {
    root.out("coll", root.group("d1", 1, {number(w.sag), number(w.radius), text_value(w.material)})[0]);
  }
  use_defs(b, {&d, &root});
  b.run_ok();
  UT_CHECK(b.runs("wire.span") == 4 && kept(b, 12, 0));
  for (int i = 0; i < 4; i++) {
    const WireShape shape(body_of(b.coll(i), 0));
    double middle[3];
    shape.at(0.5, middle);
    UT_CHECK(shape.radius == kinds[i].radius && shape.material == kinds[i].material);
    UT_CHECK(std::fabs(middle[2] + kinds[i].sag) < 1e-3);
  }
}

/* A wire has the ids of its node, so equal wires of two nodes are two bodies. */
void test_ids()
{
  pair_tables().resize(1);
  pair_tables()[0] = four_pairs();
  WireBench b(std::vector<const DefMaker *>{});
  const OpTable &table = *b.table;
  DefMaker d(table, "d1");
  const std::string pairs = d.add("test.pairs", {});
  d.out("coll", add_span(d, pairs, {}));
  d.out("coll", add_span(d, pairs, {}));
  use_defs(b, {&d});
  b.run_ok();
  UT_CHECK(kept(b, 6, 0));
  const std::vector<PersistentId> first = ids_of(table, b.coll(0), 0), second = ids_of(table, b.coll(1), 0);
  UT_CHECK(first.size() == 3 && second.size() == 3 && !share_ids(first, second));

  /* one node at two depths, with a cache that has the wires of both depths, or of the other one only */
  WireBench deep(std::vector<const DefMaker *>{});
  DefMaker one(table, "d1");
  one.out("coll", add_span(one, one.add("test.pairs", {}), {}));
  use_two_depths(deep, one, {"coll"});
  deep.run_ok();
  UT_CHECK(deep.runs("wire.span") == 2 && kept(deep, 6, 0) && same_as_fresh(deep));
  UT_CHECK(!share_ids(ids_of(table, deep.coll(0), 0), ids_of(table, deep.coll(1), 0)));
  WireBench flat(std::vector<const DefMaker *>{});
  use_defs(flat, {&one});
  flat.run_ok();
  UT_CHECK(kept(flat, 3, 0) && proto(flat.coll(0), 0).content().book().depth == 0);
  std::swap(flat.cache, deep.cache);
  deep.run_ok();
  UT_CHECK(kept(deep, 6, 0) && same_as_fresh(deep));
}

/* Another op, another version or build of the op and another kind don't find it, whatever the key is. A value that is there
 * stays. */
void test_whose_value()
{
  const auto make = [](uint32_t version, uint64_t build = 0) {
    OpTable t;
    string why;
    for (const char *name : {"keep.a", "keep.b"}) {
      OpDef op = make_op(name, version, {}, {{"found", kFloat}}, {{"kept", kFloat, false, Value()}});
      op.build = build;
      op.fn = [](OpCall &c) {
        const Hash128 key = ident::derive(ident::tag::TestOnly, "the same");
        const Datum value = c.find_kept("one", key);
        c.keep("one", key, Datum(c.table(), c.param(0)));
        c.keep("one", key, Datum(c.table(), number(99)));
        c.give_number(0, value.is_none() ? (c.find_kept("two", key).is_none() ? -1 : -2) : value.value().f[0]);
      };
      UT_CHECK(t.add_op(op, why) >= 0);
    }
    return t;
  };
  const OpTable first = make(1), second = make(2), corrected = make(2, 7);
  Bench b;
  b.table = &first;
  const std::string text = "def d1 root\n  out 1 float \"a\"\n  out 2 float \"b\"\n  node 5 keep.a\n  node 6 keep.b\n"
                           "  result 1 = 5 found\n  result 2 = 6 found\n";
  b.use(graph_text(text));
  const auto gives = [&](double kept_now, double found, int64_t made, int64_t hits) {
    b.set("d1", 5, number(kept_now));
    b.set("d1", 6, number(kept_now + 1));
    b.run_ok();
    return b.r.outputs[0].value().f[0] == found && b.r.outputs[1].value().f[0] == (found < 0 ? -1 : found + 1) &&
           kept(b, made, hits);
  };
  UT_CHECK(gives(3, -1, 2, 0));
  UT_CHECK(gives(5, 3, 0, 2));
  std::string other = graph_text(text);
  for (size_t at = 0; (at = other.find("op keep.", at)) != std::string::npos; at += 8) {
    other[other.find('\n', at) - 1] = '2';
  }
  b.table = &second;
  b.use(other);
  UT_CHECK(gives(7, -1, 2, 0));
  /* the same text with another function in the op, and then the old one again */
  b.table = &corrected;
  UT_CHECK(gives(9, -1, 2, 0));
  UT_CHECK(gives(11, 9, 0, 2));
  b.table = &second;
  UT_CHECK(gives(13, 7, 0, 2));
}

/* ---- Tables and limits ---- */

/* Each cache has wires of its own table, in which types can have other numbers. */
void test_two_tables()
{
  OpTable shifted;
  TypeDef crane;
  crane.name = "crane";
  string why;
  UT_CHECK(shifted.add_type(crane, why) >= 0 && generators::add_all_ops(shifted, why));
  Site a = long_line(), b = long_line(shifted);
  UT_CHECK(a.table->find_type(shape::kBodyType) != shifted.find_type(shape::kBodyType));
  a.run_ok();
  b.run_ok();
  UT_CHECK(kept(b, wires_in(a), 0) && seen(*a.table, a.r) == seen(shifted, b.r));
  for (const Site *s : {&a, &b}) {
    const Datum &wire = proto(s->rows(kConductorRows), 0).content();
    UT_CHECK(wire.type() == s->table->find_type(shape::kBodyType));
  }
}

void test_limit()
{
  Site s = long_line();
  s.run_ok();
  const int64_t all = wires_in(s);
  const std::string want = seen(*s.table, s.r);
  s.cache.clear();
  UT_CHECK(s.cache.size() == 0 && s.cache.bytes() == 0);
  s.run_ok();
  UT_CHECK(kept(s, all, 0) && seen(*s.table, s.r) == want);
  /* with a limit of 0, ops work as if there were no cache */
  s.cache.clear();
  s.cache.set_limit(0);
  for (int i = 0; i < 2; i++) {
    s.run_ok();
    UT_CHECK(kept(s, 0, 0) && s.cache.size() == 0 && s.cache.bytes() == 0 && seen(*s.table, s.r) == want);
  }
}

/* ---- Failures ---- */

void test_same_error_twice()
{
  WireBench b;
  PairTable pairs;
  /* the second wire can't be made, as it would hang down too far */
  pairs.rows = {pair_at({0, 0, 0}, {7000, 0, 0}), pair_at({0, 0, 0}, {10, 0, -6000})};
  std::string first;
  for (int i = 0; i < 3; i++) {
    UT_CHECK(b.refuses(pairs, {6000}, "): it would hang down to 9"));
    const std::string error = b.r.error.describe().c_str();
    first = i == 0 ? error : first;
    UT_CHECK(error == first && kept(b, i == 0, i > 0));
  }
  pairs.rows.resize(1);
  b.of(pairs, {6000});
  UT_CHECK(kept(b, 0, 1) && same_as_fresh(b));
}

/* ---- Lost entries ---- */

/* The place of each entry with a wire alone, found by what a run without it makes. */
void test_lost_entries()
{
  Site s("power_line");
  s.run_ok();
  const int64_t all = wires_in(s);
  const std::string want = seen(*s.table, s.r);
  const Cache full = s.cache;
  const Vector<Hash128> keys = full.keys();
  /* the two results of wire.span: without one, the op runs again */
  Vector<Hash128> results;
  for (const Hash128 &key : keys) {
    s.cache = full;
    UT_CHECK(s.cache.remove(*s.table, key));
    s.run_ok();
    UT_CHECK(s.r.stats.op_runs <= 1 && s.r.stats.kept_made == 0 && seen(*s.table, s.r) == want);
    if (s.runs("wire.span") == 1) {
      results.append(key);
      UT_CHECK(s.r.stats.kept_hits > 0);
    }
  }
  UT_CHECK(results.size() == 2);
  /* without both, all wires are found, but for one that is lost as well */
  int64_t lost = 0, others = 0;
  for (const Hash128 &key : keys) {
    if (key == results[0] || key == results[1]) {
      continue;
    }
    s.cache = full;
    for (const Hash128 &gone : {results[0], results[1], key}) {
      UT_CHECK(s.cache.remove(*s.table, gone));
    }
    s.run_ok();
    const int64_t made = s.r.stats.kept_made;
    UT_CHECK(s.runs("wire.span") == 2 && (made == 0 || made == 1) && made + s.r.stats.kept_hits == all);
    UT_CHECK(seen(*s.table, s.r) == want);
    (made ? lost : others)++;
  }
  printf("  %lld entries, %lld of them wires\n", (long long)keys.size(), (long long)lost);
  UT_CHECK(lost == all && others > 0);
}

/* ---- Random edits ---- */

/* After each edit the run gives what one without a cache gives, also if the cache is always too small. */
void test_random_edits(uint64_t seed, int64_t limit, int edits)
{
  Site s("power_line");
  s.cache.set_limit(limit);
  Random rng(seed);
  PathPoints points = {{"a", 0, 0}, {"b", 72, 21}, {"c", 132, 66}, {"d", 204, 87}, {"e", 264, 42}};
  std::vector<RunValues> before;
  int64_t made = 0, found = 0, thrown = 0;
  int failed = 0, wrong = 0;
  for (int i = 0; i < edits; i++) {
    const double value = 1 + rng.below(4);
    const RunValues old = s.values;
    switch (rng.below(12)) {
    case 0:
      s.spacing(25 + 5 * value);
      break;
    case 1:
      s.rise(value - 1);
      break;
    case 2:
      s.give(kSag, number(value < 2 ? 0 : value / 2)); /* 0 is an error */
      break;
    case 3:
      s.give(kEarthSag, number(value / 2));
      break;
    case 4:
      s.give(kWireRadius, number(value / 100));
      break;
    case 5:
      s.give(kEarthRadius, number(value / 100));
      break;
    case 6:
      s.give(kWireMaterial, text_value(value < 2 ? "" : value < 3 ? "wire" : "copper"));
      break;
    case 7:
      s.give(kOfSpan, number(value < 2 ? 0 : 20 * value));
      break;
    case 8:
    case 9:
      if (before.size() > 0) {
        s.values = before.back();
        before.pop_back();
      }
      break;
    default:
      points[size_t(rng.below(5))].y += value / 4;
      s.path(points);
    }
    if (rng.below(3) != 0) {
      before.push_back(old);
    }
    failed += !s.attempt();
    wrong += !same_as_fresh(s);
    made += s.r.stats.kept_made;
    found += s.r.stats.kept_hits;
    thrown += s.r.stats.thrown_out.entries;
    UT_CHECK(s.cache.bytes() <= limit);
  }
  printf("  %d edits, %d errors: %lld wires made, %lld found, %lld entries thrown out\n", edits, failed, (long long)made,
         (long long)found, (long long)thrown);
  UT_CHECK(wrong == 0 && failed > 0 && made > 0 && found > 0 && (thrown > 0) == (limit < Cache::kDefaultLimit));
}

} // namespace

int main()
{
  const auto start = std::chrono::steady_clock::now();
  test_moved_pole();
  test_not_forgotten();
  test_each_input();
  test_calls_of_one_graph();
  test_ids();
  test_whose_value();
  test_two_tables();
  test_limit();
  test_same_error_twice();
  test_lost_entries();
  test_random_edits(1, Cache::kDefaultLimit, 40);
  test_random_edits(2, 1'500'000, 80);
  printf("%.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return ut_test_end();
}
