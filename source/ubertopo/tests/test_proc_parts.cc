/* TypeFns::parts and TypeFns::read's context (docs/plans/2026-12-24-placement-record/prototypes.md, "The cache counts
 * parts" and "Saved states"): the cache and RunLimits::max_bytes count what several values share once.
 *
 *   test_proc_parts            the tests
 *   test_proc_parts --measure  times with collections of 10,000 parts */

#include "support/proc_collections.h"
#include "support/proc_sizes.h"

#include "ubertopo/proc/run/state.h"
#include "ubertopo/proc/value/bytes.h"

#include <algorithm>
#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Values = Vector<Datum, 1>;

const OpTable &table()
{
  return collection_table();
}

/* ---- Values that share parts ---- */

/** Each has other numbers. */
CellsPtr numbers(int rows, int from)
{
  CellsBuilder b(CellType::Int, rows);
  for (int i = 0; i < rows; i++) {
    b.add_int(from + i);
  }
  string why;
  return b.finish(why);
}

Collection items_with(int rows)
{
  Rows out(rows);
  for (int i = 0; i < rows; i++) {
    out.add(document_id(i), ident::derive(ident::tag::TestOnly, "draw key", i));
  }
  return Collection(std::move(out));
}

template <typename T> Datum datum(const char *type, T content)
{
  return Datum(table(), table().find_type(type), make_object(std::move(content)), IdBook(), false);
}

template <typename... Ds> Values values_of(Ds... data)
{
  Values out;
  (out.append(std::move(data)), ...);
  return out;
}

/** Ten collections with three columns that all of them have and one of their own. */
std::vector<Values> ten_collections(int rows)
{
  Collection base = items_with(rows);
  for (const char *name : {"a", "b", "c"}) {
    base.set(name, numbers(rows, name[0] * 1000));
  }
  std::vector<Values> out;
  for (int i = 0; i < 10; i++) {
    Collection one = base;
    one.set("own", numbers(rows, i));
    out.push_back(values_of(datum(kCollType, std::move(one))));
  }
  return out;
}

/** Sharing of each kind, in an order in which the first ones hold the least. */
std::vector<Values> mixed_values()
{
  constexpr int kRows = 50;
  const Collection bare = items_with(kRows), other = items_with(kRows);
  Collection two = bare, same = bare, apart = other;
  const CellsPtr x = numbers(kRows, 1), y = numbers(kRows, 2);
  two.set("x", x);
  two.set("y", y);
  same.set("p", x); /* one object under two names is in the list of parts twice */
  same.set("q", x);
  apart.set("x", x);
  const Datum shared = datum(kCollType, two);
  Value number;
  number.type = kFloat;
  Rows none;
  return {
      values_of(datum(kColumnType, ColumnValues(bare.ids(), x))),
      values_of(datum(kCollType, bare)),
      values_of(shared),
      values_of(datum(kCollType, same)),
      values_of(datum(kColumnType, ColumnValues(other.ids(), y))),
      values_of(shared, Datum(), datum(kCollType, apart)), /* the outputs of one op */
      values_of(datum(kFrameType, FrameValue(Frame()))),
      values_of(Datum(table(), number)),
      values_of(datum(kCollType, Collection(std::move(none)))),
      values_of(shared),
  };
}

/* ---- What the cache has to count ---- */

/** By walking through the values instead of asking for their parts. */
std::map<const Object *, int64_t> objects_of(const std::vector<Values> &entries)
{
  std::map<const Object *, int64_t> out;
  for (const Values &values : entries) {
    for (const Datum &v : values) {
      const Object *object = v.held_object();
      if (!object) {
        continue;
      }
      out[object] = table().type(v.type())->fns.bytes(*object);
      const std::string_view type = view(table().type(v.type())->name);
      if (type == kCollType) {
        const Collection &c = static_cast<const Collection &>(*object);
        out[c.ids().get()] = c.ids()->bytes();
        out[c.draw_keys().get()] = c.draw_keys()->bytes();
        for (const Collection::Column &column : c.columns()) {
          out[column.cells.get()] = column.cells->bytes();
        }
      }
      else if (type == kColumnType) {
        const ColumnValues &c = static_cast<const ColumnValues &>(*object);
        out[c.rows().get()] = c.rows()->bytes();
        out[&c.cells()] = c.cells().bytes();
      }
    }
  }
  return out;
}
int64_t sum_of(const std::map<const Object *, int64_t> &objects)
{
  int64_t sum = 0;
  for (const auto &[object, bytes] : objects) {
    sum += bytes;
  }
  return sum;
}

Hash128 key(int i)
{
  return ident::derive(ident::tag::TestOnly, "entry", i);
}
int64_t bytes_with(const Values &values)
{
  Cache cache;
  cache.insert(table(), key(0), values);
  return cache.bytes();
}

/** What Cache::bytes() is with these entries. */
int64_t expected_bytes(const std::vector<Values> &entries)
{
  static const int64_t entry = bytes_with(values_of(Datum()));
  /* the place of an object in the cache's table */
  static const int64_t slot = [] {
    const Datum frame = datum(kFrameType, FrameValue(Frame()));
    return bytes_with(values_of(frame)) - entry - frame.own_bytes() - sum_of(objects_of({values_of(frame)}));
  }();
  UT_CHECK(slot >= 24 && slot < 100);
  const auto objects = objects_of(entries);
  int64_t sum = sum_of(objects) + int64_t(objects.size()) * slot;
  for (const Values &values : entries) {
    sum += entry + heap_bytes(values);
    for (const Datum &v : values) {
      sum += v.own_bytes();
    }
  }
  return sum;
}

Cache cache_with(const std::vector<Values> &entries)
{
  Cache cache;
  for (size_t i = 0; i < entries.size(); i++) {
    cache.insert(table(), key(int(i)), entries[i]);
  }
  return cache;
}

/* ---- The tests of the cache ---- */

void test_ten_collections()
{
  constexpr int kRows = 2000;
  const std::vector<Values> entries = ten_collections(kRows);
  Cache cache = cache_with(entries);
  UT_CHECK(cache.bytes() == expected_bytes(entries));
  /* ids, the ids in order (they are hashes, so their rows aren't) and draw keys of 16 bytes, three shared columns and
   * ten others of 8 */
  const int64_t shared = kRows * (3 * 16 + 3 * 8), own = kRows * 8;
  UT_CHECK(cache.bytes() > shared + 10 * own && cache.bytes() < (shared + 10 * own) * 11 / 10);

  /* what litestl gets back, once nobody else holds them */
  Cache alone = cache_with(ten_collections(kRows));
  Size s;
  s.counted = alone.bytes();
  const int64_t before = allocated_bytes();
  alone.clear();
  s.real = before - allocated_bytes();
  UT_CHECK(good_size("ten collections that share columns", s) && alone.bytes() == 0);
}

/** Throws the entries out in this order, and compares after each. */
bool counts_down(Cache cache, const std::vector<Values> &entries, const std::vector<int> &order)
{
  std::vector<bool> gone(entries.size());
  bool good = cache.bytes() == expected_bytes(entries);
  for (const int i : order) {
    good = good && cache.remove(table(), key(i));
    gone[size_t(i)] = true;
    std::vector<Values> left;
    for (size_t e = 0; e < entries.size(); e++) {
      if (!gone[e]) {
        left.push_back(entries[e]);
      }
    }
    good = good && cache.bytes() == expected_bytes(left);
  }
  return good && cache.bytes() == 0 && cache.size() == 0;
}

void test_ways_out()
{
  for (const std::vector<Values> &entries : {ten_collections(20), mixed_values()}) {
    const Cache cache = cache_with(entries);
    std::vector<int> order;
    for (int i = 0; i < int(entries.size()); i++) {
      order.push_back(i);
    }
    UT_CHECK(counts_down(cache, entries, order));
    std::reverse(order.begin(), order.end());
    UT_CHECK(counts_down(cache, entries, order));
    Random rng(3);
    for (int round = 0; round < 50; round++) {
      for (int i = int(order.size()) - 1; i > 0; i--) {
        std::swap(order[size_t(i)], order[size_t(rng.below(i + 1))]);
      }
      UT_CHECK(counts_down(cache, entries, order));
    }

    /* trim() takes the oldest until the rest fits, and makes the tables smaller at the end */
    Cache trimmed = cache;
    std::vector<Values> left = entries;
    while (!left.empty()) {
      const int64_t before = trimmed.bytes();
      trimmed.set_limit(before - 1);
      const Cache::Thrown thrown = trimmed.trim(table());
      UT_CHECK(thrown.entries >= 1 && thrown.bytes == before - trimmed.bytes());
      left.erase(left.begin(), left.begin() + thrown.entries);
      UT_CHECK(trimmed.size() == left.size() && trimmed.bytes() == expected_bytes(left));
    }
    UT_CHECK(trimmed.bytes() == 0);

    Cache cleared = cache;
    cleared.clear();
    UT_CHECK(cleared.bytes() == 0 && cleared.size() == 0);
    /* and it counts from the start again */
    cleared.insert(table(), key(0), entries[0]);
    UT_CHECK(cleared.bytes() == expected_bytes({entries[0]}));
  }
}

/* ---- RunLimits::max_bytes ---- */

/** Ten collections, each with a name of its own for one large column. */
CollBench ten_names(int rows)
{
  std::string outs, nodes, results;
  for (int i = 0; i < 10; i++) {
    const std::string out = std::to_string(901 + i), node = std::to_string(11 + i);
    outs += "  out " + out + " coll \"c\"\n";
    nodes += "  node " + node + " attr.set\n    param name \"n" + node + "\"\n";
    nodes += "    items = 1 items\n    values = 2 values\n";
    results += "  result " + out + " = " + node + " items\n";
  }
  CollBench b("def d1 root\n" + outs + "  node 1 series\n    first = value\n    count = value\n"
              "  node 2 attr.get\n    param name \"number\"\n    items = 1 items\n" + nodes + results);
  b.set("d1", 1, whole(rows), ValueSlot::Kind::Input, 1);
  return b;
}

void test_max_bytes()
{
  constexpr int kRows = 5000;
  CollBench b = ten_names(kRows);
  b.run_ok();
  /* the ids as they are and in order, the draw keys and one column of ints: 280 kB */
  const Collection &c = b.coll(0);
  const int64_t shared = c.ids()->bytes() + c.draw_keys()->bytes() + c.find("number")->bytes();
  UT_CHECK(shared > kRows * 56 && shared < kRows * 57);
  UT_CHECK(c.find("n11") == c.find("number") && b.coll(9).ids().get() == c.ids().get());
  const int64_t all = b.r.stats.given_bytes + b.r.stats.result_bytes + b.r.stats.renamed_bytes;
  UT_CHECK(all > shared && all < shared * 11 / 10);
  for (const bool cached : {true, false}) {
    const auto start = [&] {
      if (!cached) {
        b.cache.clear();
      }
    };
    start();
    b.options.limits.max_bytes = shared * 11 / 10;
    b.run_ok();
    UT_CHECK((b.r.stats.op_runs == 0) == cached);
    UT_CHECK(b.r.stats.given_bytes + b.r.stats.result_bytes + b.r.stats.renamed_bytes == all);
    start();
    b.options.limits.max_bytes = shared * 9 / 10;
    UT_CHECK(b.fails(ErrorCode::TooLarge, "d1/1 (instance 1): the values of the run take too many bytes"));
  }
}

/* ---- The context of read(), and the functions of a type ---- */

/** Its saved form is a depth. Like a prototype it needs the table and the limit to be read. */
class Deep : public Object {
public:
  explicit Deep(uint8_t d) : depth(d) {}
  uint8_t depth;
};

TypeFns deep_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { h.i32(static_cast<const Deep &>(v).depth); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return ObjectPtr(&v); };
  f.write = [](const Object &v, string &out) { out += char('0' + static_cast<const Deep &>(v).depth); };
  f.read = [](const ReadContext &from, std::string_view bytes, string &why) {
    if (from.table.find_type("deep") == kNoType) {
      why = "another table";
      return ObjectPtr();
    }
    if (bytes.size() != 1 || bytes[0] < '0' || bytes[0] - '0' > from.max_depth) {
      why = "it is too deep";
      return ObjectPtr();
    }
    return make_object(Deep(uint8_t(bytes[0] - '0')));
  };
  f.bytes = [](const Object &) { return kBlockBytes + int64_t(sizeof(Deep)); };
  return f;
}

void test_context()
{
  OpTable t;
  string why;
  TypeDef def;
  def.name = "deep";
  def.fns = deep_fns();
  const TypeId deep = t.add_type(def, why);
  UT_CHECK(deep >= 0);
  State state;
  StateEntry e;
  e.path.append(5);
  e.value = Datum(t, deep, make_object(Deep(3)), IdBook(), false);
  state.entries.append(std::move(e));
  const string text = write_state(t, state);
  for (const int max_depth : {0, 2, 3, 64}) {
    Limits limits;
    limits.max_depth = max_depth;
    State read;
    Error error;
    const bool good = read_state(view(text), t, limits, read, error);
    UT_CHECK(good == (max_depth >= 3));
    if (good) {
      UT_CHECK(hash_state(read) == hash_state(state));
    }
    else {
      UT_CHECK(error.code == ErrorCode::WrongType);
      UT_CHECK(std::string(error.message.c_str()).find("it is too deep") != std::string::npos);
    }
  }
}

void test_functions()
{
  const auto parts = [](const Object &, Vector<Part> &) {};
  TypeFns only, all = deep_fns();
  UT_CHECK(only.empty() && !only.complete() && all.complete() && !all.empty());
  only.parts = parts;
  UT_CHECK(!only.empty() && !only.complete());
  all.parts = parts;
  UT_CHECK(all.complete());
  OpTable t;
  string why;
  TypeDef def;
  def.name = "half";
  def.fns = only;
  UT_CHECK(t.add_type(def, why) == -1 && std::string(why.c_str()).find("only some of them") != std::string::npos);
  def.name = "whole";
  def.fns = all;
  UT_CHECK(t.add_type(def, why) >= 0);
}

/* ---- Many parts ---- */

/** With the ids and the draw keys it has that many parts. */
Values many_parts(int parts)
{
  Collection out = items_with(1);
  for (int i = 0; i < parts - 2; i++) {
    char name[16];
    snprintf(name, sizeof(name), "c%06d", i);
    out.set(name, numbers(1, i));
  }
  return values_of(datum(kCollType, std::move(out)));
}

void test_many_parts()
{
  const std::vector<Values> entries = {many_parts(10000)};
  UT_CHECK(objects_of(entries).size() == 10001);
  UT_CHECK(counts_down(cache_with(entries), entries, {0}));
}

double median(std::vector<double> ms)
{
  std::sort(ms.begin(), ms.end());
  return ms[ms.size() / 2];
}

void print_times()
{
  constexpr int kRounds = 101;
  for (const int parts : {10, 100, 1000, 10000}) {
    const Values one = many_parts(parts);
    std::vector<double> first, again, last;
    const auto time = [](std::vector<double> &out, const auto &work) {
      const auto start = std::chrono::steady_clock::now();
      work();
      out.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    };
    for (int round = 0; round < kRounds; round++) {
      Cache cache;
      time(first, [&] { cache.insert(table(), key(0), one); });
      time(again, [&] { cache.insert(table(), key(1), one); });
      cache.remove(table(), key(0));
      time(last, [&] { cache.remove(table(), key(1)); });
    }
    printf("%5d parts: the first insert %.4f ms, one more entry with it %.4f ms, the last remove %.4f ms\n", parts,
           median(first), median(again), median(last));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_ten_collections();
  test_ways_out();
  test_max_bytes();
  test_context();
  test_functions();
  test_many_parts();
  return ut_test_end();
}
