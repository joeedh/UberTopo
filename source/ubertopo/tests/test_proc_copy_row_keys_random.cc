/* RunOptions::copy_row_keys on random graphs (docs/plans/2026-12-29-clicked-rows.md, section 5). The graphs copy
 * assemblies in groups within groups, and change the keys of the places on the way. Each assembly that a group gives
 * comes with the table that its copies stand on, so the test knows every part's key without the option.
 *
 *   test_proc_copy_row_keys_random [--long] [--graphs N] [--first SEED]
 *   test_proc_copy_row_keys_random --times     prints what the option costs, with everything in the cache */

#include "support/proc_copy_row_keys.h"
#include "support/proc_rig.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* A table of places, and how many rows it has at most. */
struct Places {
  std::string from;
  int rows = 0;
};
constexpr int kMostRows = 4;

/* An assembly with one table, and the places on which its copies stand. */
struct Copies {
  std::string parts;
  Places at;
  /* How many parts it has at most, for each part that its definition gets. Copies of copies soon get many. */
  int times = 1;
  /* The parts are copies themselves. */
  bool nested = false;
  /* It comes from a switch, so it has the ids of another one. */
  bool chosen = false;
};
constexpr int kMostTimes = 48;

/* An output of the root with tables of copies, and the outputs with the places of each. -1: parts without copies. */
struct Shown {
  int output = 0;
  std::vector<int> places;
};

class KeyGraphMaker {
public:
  KeyGraphMaker(Random &rng, bool faults) : rng_(rng), faults_(faults)
  {
    for (int left = 2 + rng_.below(3); left >= 0; left--) {
      add_definition(left == 0);
    }
  }

  std::vector<const DefMaker *> defs() const
  {
    std::vector<const DefMaker *> all;
    for (const DefMaker &def : defs_) {
      all.push_back(&def);
    }
    return all;
  }

  std::vector<Shown> shown;
  int nested = 0;

private:
  struct Pool {
    std::vector<Places> tables;
    std::vector<Copies> copies;
  };

  From some_text(const From &given)
  {
    return rng_.below(3) ? given : From(text_value(("k" + std::to_string(rng_.below(5))).c_str()));
  }

  /* Rows for copies: often a table that others use too, often with new keys, and sometimes with none. */
  Places places(DefMaker &d, Pool &pool, const From &text)
  {
    const int fresh = 1 + rng_.below(3);
    Places at = rng_.below(4) ? pool.tables[size_t(rng_.below(int(pool.tables.size())))] :
                                Places{add_row(d, fresh), fresh};
    if (rng_.below(2)) {
      at.from = add_key_text(d, at.from, some_text(text));
    }
    switch (rng_.below(16)) {
    case 0:
      at.from = add_filter(d, at.from, "key", "m1");
      break;
    case 1:
      if (at.rows * 2 <= kMostRows) {
        const std::string part = add_part(d, 2, {{"a"}, {"b", "", {0, 0, 1}}});
        at = {add_connectors(d, add_instances(d, at.from, part)), at.rows * 2};
      }
      break;
    case 2:
      /* not into the pool, as all others need the column */
      return {remove_column(d, at.from, "key"), at.rows};
    case 3:
      at.from = set_column(d, at.from, "key", d.add("column.text", {{"rows", at.from}, {"text", text_value("")}}));
      break;
    case 4:
      at = {add_places(d, {{"yard"}, {""}, {"lot", 50}}), 3};
      break;
    default:
      break;
    }
    pool.tables.push_back(at);
    return at;
  }

  /* Copies of @p from, or of what the definition got if they would be too many. */
  void copy(DefMaker &d, Pool &pool, const Copies &from, const Copies &given, const From &text)
  {
    const Places at = places(d, pool, text);
    const Copies &of = from.times * at.rows <= kMostTimes ? from : given;
    std::vector<PoseEntry> poses;
    if (faults_ && rng_.below(12) == 0) {
      poses.push_back({"nothere"});
    }
    /* what comes into a group can be a copy */
    pool.copies.push_back({add_copies(d, of.parts, at.from, poses, key_table()), at, of.times * at.rows,
                           &of == &from || !defs_.empty()});
  }

  static std::string label(size_t def)
  {
    return "d" + std::to_string(def + 1);
  }

  /* A group gets parts, places and a text, and gives an assembly of copies with its places. A definition always calls
   * the one before it, so there are up to four levels, and often others too. */
  void add_definition(bool root)
  {
    DefMaker d(key_table(), label(defs_.size()).c_str());
    const Copies given{root ? add_box(d) : d.in("assembly"), {}, 1, !root};
    Pool pool;
    pool.tables.push_back(root ? Places{add_row(d, 3), 3} : Places{d.in("coll"), kMostRows});
    const From text = root ? From(text_value("kr")) : From(d.in("string"));

    copy(d, pool, given, given, text);
    for (int k = defs_.empty() ? 0 : root ? 3 : 1 + rng_.below(2); k > 0; k--) {
      const size_t which = k == 1 ? defs_.size() - 1 : size_t(rng_.below(int(defs_.size())));
      const Copies &last = pool.copies.back();
      const Copies &of = rng_.below(3) && last.times * times_[which] <= kMostTimes ? last : given;
      places(d, pool, text);
      const Value name = text_value(("k" + std::to_string(k)).c_str());
      const std::vector<std::string> out =
          d.group(label(which).c_str(), 2, {of.parts, pool.tables.back().from, name});
      pool.copies.push_back({out[0], {out[1], kMostRows}, of.times * times_[which], &of == &last});
    }
    if (rng_.below(3) == 0) {
      const Copies &a = pool.copies[size_t(rng_.below(int(pool.copies.size())))], &b = pool.copies.back();
      const Value yes = flag_value(rng_.below(2) != 0);
      const std::string both = d.add("switch.assembly", {{"choice", yes}, {"no", a.parts}, {"yes", b.parts}});
      const std::string at = d.add("switch.coll", {{"choice", yes}, {"no", a.at.from}, {"yes", b.at.from}});
      const Copies chosen{both, {at, std::max(a.at.rows, b.at.rows)}, std::max(a.times, b.times), a.nested && b.nested,
                          true};
      pool.copies.push_back(chosen);
    }
    if (rng_.below(3) == 0) {
      copy(d, pool, Copies(pool.copies.back()), given, text);
    }

    if (root) {
      show(d, pool, given.parts);
    }
    else {
      d.out("assembly", pool.copies.back().parts);
      d.out("coll", pool.copies.back().at.from);
    }
    times_.push_back(pool.copies.back().times);
    defs_.push_back(std::move(d));
  }

  void show(DefMaker &d, Pool &pool, const std::string &parts)
  {
    int outputs = 0;
    std::vector<int> places;
    for (const Copies &c : pool.copies) {
      places.push_back(-1);
      if (rng_.below(4) == 0) {
        continue; /* its parts must not be in the result, unless another output has them */
      }
      d.out("assembly", c.parts);
      d.out("coll", c.at.from);
      shown.push_back({outputs, {outputs + 1}});
      places.back() = outputs + 1;
      outputs += 2;
      nested += c.nested;
    }
    /* tables of several assemblies in one, also from a copy that no output has yet */
    if (rng_.below(2)) {
      std::vector<std::pair<const char *, std::string>> tables = {{"plain", first_table(d, parts)}};
      Shown mixed{outputs++, {-1}};
      std::vector<size_t> which;
      for (size_t i = pool.copies.size(); i-- > 0 && which.size() < 2;) {
        if (!pool.copies[i].chosen) {
          tables.push_back({which.empty() ? "a" : "b", first_table(d, pool.copies[i].parts)});
          which.push_back(i);
        }
      }
      d.out("assembly", add_tables(d, tables));
      for (const size_t i : which) {
        if (places[i] < 0) {
          d.out("coll", pool.copies[i].at.from);
        }
        mixed.places.push_back(places[i] < 0 ? outputs++ : places[i]);
      }
      shown.push_back(mixed);
    }
    if (outputs == 0) {
      d.out("assembly", parts);
      shown.push_back({0, {-1}});
    }
  }
  std::string first_table(DefMaker &d, const std::string &parts)
  {
    return d.add("test.table", {{"parts", parts}, {"at", whole(0)}});
  }

  Random &rng_;
  const bool faults_;
  std::vector<DefMaker> defs_;
  /* For each of them, Copies::times of what it gives. */
  std::vector<int> times_;
};

struct Count {
  int runs = 0, failed = 0, mixed = 0, parts = 0, unkeyed = 0, nested = 0;
  /* Runs in which two parts name the same row in `copy_of` and have different keys. */
  int two_keys = 0;
  int64_t hits = 0, op_runs = 0;
  /* Runs in which the cache had every result, and those in which it had some. */
  int all_hits = 0, some_hits = 0;
};

/* What the keys have to be, from the outputs alone. An output that failed has no parts. */
std::string keys_wanted(const KeyBench &b, const std::vector<Shown> &shown, PartKeys &want, Count &count)
{
  std::map<PersistentId, std::set<std::string>> keys_of_row;
  for (const Shown &s : shown) {
    if (b.r.outputs[s.output].is_none()) {
      continue;
    }
    const AssemblyTables &tables = b.tables(s.output);
    if (tables.size() != int(s.places.size())) {
      return "another number of tables";
    }
    for (int t = 0; t < tables.size(); t++) {
      const Collection &items = tables.items(t);
      if (s.places[size_t(t)] < 0) {
        count.unkeyed += items.size();
        continue;
      }
      if (b.r.outputs[s.places[size_t(t)]].is_none()) {
        return "copies without their places";
      }
      if (!add_part_keys(items, b.coll(s.places[size_t(t)]), want)) {
        return "copy_of doesn't fit the order of the copies";
      }
      for (int i = 0; i < items.size(); i++) {
        const auto key = want.find((*items.ids())[i]);
        count.unkeyed += key == want.end();
        keys_of_row[(*items.find(kCopyOfColumn)->refs())[i]].insert(key == want.end() ? "" : key->second);
      }
    }
  }
  bool two = false;
  for (const auto &[row, keys] : keys_of_row) {
    two |= keys.size() > 1;
  }
  count.two_keys += two;
  count.parts += int(want.size());
  return "";
}

/* Other texts here and there, so that the cache has only some of the results. */
void change_texts(KeyBench &b, KeyBench &plain, Random &rng)
{
  for (size_t d = 0; d < b.values.defs.size(); d++) {
    for (size_t i = 0; i < b.values.defs[d].size(); i++) {
      Value &v = b.values.defs[d][i];
      if (v.type == kString && v.s.size() > 1 && view(v.s)[0] == 'k' && rng.below(3) == 0) {
        v = text_value(("k" + std::to_string(rng.below(5))).c_str());
      }
    }
  }
  plain.values = b.values;
}

/* Rounds: an empty cache, the same again, other texts, an empty cache again. */
std::string compare(uint64_t seed, Count &count)
{
  Random rng(seed);
  const bool faults = rng.below(3) == 0;
  KeyGraphMaker maker(rng, faults);
  KeyBench b(maker.defs()), plain(maker.defs());
  b.options.each_output = plain.options.each_output = faults ? rng.below(4) != 0 : rng.below(4) == 0;
  plain.options.copy_row_keys = false;
  count.nested += maker.nested;
  for (int round = 0; round < 4; round++) {
    const std::string where = "round " + std::to_string(round) + ": ";
    if (round == 2) {
      change_texts(b, plain, rng);
    }
    else if (round == 3) {
      b.cache.clear();
      plain.cache.clear();
    }
    const bool ok = b.attempt();
    if (ok != plain.attempt()) {
      return where + "only one of the runs works";
    }
    std::string why = run_difference(b, plain);
    if (plain.r.copy_row_keys.parts.size() + plain.r.copy_row_keys.texts.size() > 0) {
      why = "keys without the option";
    }
    if (!ok && !faults) {
      why = b.r.error.describe().c_str();
    }
    PartKeys want;
    const int parts = count.parts;
    if (why.empty() && b.r.outputs.size() > 0) {
      why = keys_wanted(b, maker.shown, want, count);
    }
    if (why.empty()) {
      why = wrong_keys(b.r.copy_row_keys, want);
    }
    if (!why.empty()) {
      return where + why;
    }
    count.runs++;
    count.failed += !ok;
    count.mixed += !ok && count.parts > parts;
    count.hits += b.r.stats.cache_hits;
    count.op_runs += b.r.stats.op_runs;
    count.all_hits += b.r.stats.op_runs == 0 && b.r.stats.cache_hits > 0;
    count.some_hits += round == 2 && b.r.stats.op_runs > 0 && b.r.stats.cache_hits > 0;
  }
  return "";
}

void compare_all(uint64_t first, int graphs)
{
  Count count;
  int differ = 0;
  for (int i = 0; i < graphs; i++) {
    const std::string why = compare(first + uint64_t(i), count);
    if (!why.empty() && ++differ <= 5) {
      fprintf(stderr, "graph %llu: %s\n", (unsigned long long)first + i, why.c_str());
    }
  }
  printf("%d graphs: %d differ. %d runs, %d with an error, %d of them with copies all the same\n", graphs, differ,
         count.runs, count.failed, count.mixed);
  printf("  %d parts with a key, %d without, %d outputs with copies of copies, %d runs with one row and two keys\n",
         count.parts, count.unkeyed, count.nested, count.two_keys);
  printf("  %lld calls and %lld results from the cache; it had all of them in %d runs, and some after a change in %d\n",
         (long long)count.op_runs, (long long)count.hits, count.all_hits, count.some_hits);
  UT_CHECK(differ == 0);
  if (graphs >= 100) { /* or the test says little */
    UT_CHECK(count.two_keys > graphs && count.nested > graphs && count.all_hits > graphs / 2 &&
             count.some_hits > graphs / 4 && count.mixed > graphs / 10 && count.unkeyed > graphs);
  }
}

/* ---- What it costs ---- */

double middle(std::vector<double> ms)
{
  std::sort(ms.begin(), ms.end());
  return ms[ms.size() / 2];
}

void print_times()
{
  const struct {
    int copyings, rows, changes;
  } cases[] = {{1, 10000, 0}, {1, 300, 380}, {50, 200, 0}, {1, 5000, 380}, {1, 60000, 0}};
  for (const auto &c : cases) {
    DefMaker d(key_table(), "d1");
    const std::string parts = add_box(d);
    for (int i = 0; i < c.copyings; i++) {
      std::string at = add_row(d, c.rows);
      for (int k = 0; k < c.changes; k++) {
        at = copy_column(d, at, "key", k % 2 ? "one" : "two");
      }
      d.out("assembly", add_copies(d, parts, at));
    }
    KeyBench b({&d});
    b.run_ok();
    std::vector<double> ms[2];
    for (int i = 0; i < 82; i++) { /* in turns, so that other work on the machine meets both alike */
      b.options.copy_row_keys = i % 2;
      const auto start = std::chrono::steady_clock::now();
      b.run_ok();
      ms[i % 2].push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    printf("%3d x %6d copies, %3d tables on the way: %.3f ms without the option, %.3f ms with it\n", c.copyings, c.rows,
           c.changes, middle(ms[0]), middle(ms[1]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  int graphs = 200;
  uint64_t first = 1;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      graphs = 20000;
    }
    else if (i + 1 < argc && !strcmp(argv[i], "--graphs")) {
      graphs = atoi(argv[++i]);
    }
    else if (i + 1 < argc && !strcmp(argv[i], "--first")) {
      first = uint64_t(atoll(argv[++i]));
    }
    else if (!strcmp(argv[i], "--times")) {
      print_times();
      return ut_test_end();
    }
  }
  const auto start = std::chrono::steady_clock::now();
  compare_all(first, graphs);
  printf("%.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return ut_test_end();
}
