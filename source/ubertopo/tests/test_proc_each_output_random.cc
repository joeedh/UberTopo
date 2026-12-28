/* RunOptions::each_output on random graphs in which random calls fail: each output gives the same value or the same
 * error as a run of a graph with only this output (docs/plans/2026-12-28-failed-outputs.md, section 5). One kind of
 * graph has groups, switches and feedback, and the other has groups that run for each row of a table.
 *
 *   test_proc_each_output_random [--long] [--graphs N] [--first SEED]
 *   test_proc_each_output_random --plain N     prints a hash of what N graphs give without the option, with random
 *                                              limits: to compare two versions of the evaluator */

#include "support/proc_each_output.h"
#include "support/proc_graphs.h"
#include "support/row_bench.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr int kRounds = 3;

/* ---- Ops that fail ---- */

/* Chooses the calls that fail, by the op and its parameter. The same for all runs of a graph, as the cache expects. */
uint64_t fault_seed = 0;

void with_faults(OpCall &c)
{
  const OpTable &plain = element_table().table;
  const int op = plain.find_op(view(c.op().name));
  const bool has_number = c.op().params.size() > 0 && c.op().params[0].type == kInt;
  if (fault_seed && has_number) {
    const uint64_t dice = mix(fault_seed, uint64_t(op), uint64_t(c.param(0).i)) % 48;
    if (dice < 2) {
      return c.fail("a fault", c.op().inputs.size() > 0 ? int(c.op().inputs.size()) - 1 : -1);
    }
    if (dice == 2) {
      return; /* gives nothing, which is an error too */
    }
  }
  plain.op(op)->fn(c);
}

/* element_table() with the same types and ops at the same places. */
const OpTable &fault_table()
{
  static const OpTable table = [] {
    const OpTable &from = element_table().table;
    OpTable t;
    string why;
    for (int i = t.type_count(); i < from.type_count(); i++) {
      UT_CHECK(t.add_type(*from.type(i), why) == i);
    }
    while (t.op_count() < from.op_count()) {
      OpDef op = *from.op(t.op_count());
      const int at = t.op_count();
      if (op.role == OpRole::FeedbackRead) {
        UT_CHECK(t.add_feedback(op.outputs[0].type, why) == at); /* and the write */
      }
      else if (op.role == OpRole::Switch) {
        UT_CHECK(t.add_switch(op.outputs[0].type, why) == at);
      }
      else {
        op.fn = with_faults;
        UT_CHECK(t.add_op(std::move(op), why) == at);
      }
      if (t.op_count() == at) {
        break;
      }
    }
    return t;
  }();
  return table;
}

/* ---- Graphs with groups, switches and feedback ---- */

/* Calls @p use(graph, state) for each round of a graph, and gives the next one the state that it returns. */
template <typename Use> void element_rounds(uint64_t seed, Use &&use)
{
  Random rng(seed);
  RandomGraph g;
  GraphMaker maker(g, rng);
  maker.make();
  fault_seed = seed;
  for (int round = 0; round < kRounds; round++) {
    if (round > 0) {
      maker.change_values(6);
      if (rng.below(3) == 0) {
        maker.change_graph();
      }
    }
    g.state = use(Runnable{g.program, g.layout, g.values}, g.state);
  }
  fault_seed = 0;
}

/* ---- Graphs with groups that run for each row ---- */

/* Writes definitions of numbers, columns and tables. Each calls the one before it first, so that they are in the order
 * that a text needs. A division by zero fails, and so does a column that belongs to another table. */
class RowGraphMaker {
public:
  explicit RowGraphMaker(uint64_t seed) : rng_(seed) {}

  RowBench make()
  {
    const int groups = 1 + rng_.below(3);
    for (int i = 0; i <= groups; i++) {
      add_definition(i == groups);
    }
    std::vector<const DefMaker *> all;
    for (const Made &m : made_) {
      all.push_back(&m.def);
    }
    return RowBench(all);
  }
  /* Another number here and there. */
  void change_values(Bench &b)
  {
    for (Vector<Value, 1> &values : b.values.defs) {
      for (Value &v : values) {
        if (v.type == kFloat && rng_.below(6) == 0) {
          v.f[0] = rng_.below(4);
        }
      }
    }
  }

private:
  struct Made {
    DefMaker def;
    std::string label;
    bool has_row = false;
    /* 'f' for a number and 'c' for a table */
    std::string outs;
  };
  using Pool = std::map<char, std::vector<std::string>>;

  std::string any(const Pool &pool, char kind)
  {
    const std::vector<std::string> &from = pool.at(kind);
    /* often the last ones, for long ways through the graph */
    const int n = int(from.size());
    return from[size_t(rng_.below(2) ? n - 1 - rng_.below(n < 3 ? n : 3) : rng_.below(n))];
  }
  From any_number(const Pool &pool)
  {
    if (pool.at('f').empty() || rng_.below(4) == 0) {
      return number(rng_.below(5) == 0 ? 0 : 1 + rng_.below(3));
    }
    return any(pool, 'f');
  }

  /* The inputs of every group: the row if it has one, a table and a number. */
  void call(DefMaker &d, Pool &pool, const Made &group)
  {
    std::vector<From> inputs;
    bool mapped = false;
    if (group.has_row) {
      mapped = pool.at('r').empty() || rng_.below(2);
      inputs.push_back(any(pool, mapped ? 'c' : 'r'));
    }
    inputs.push_back(any(pool, 'c'));
    inputs.push_back(any_number(pool));
    const std::vector<std::string> outs = d.group(group.label.c_str(), int(group.outs.size()), inputs);
    for (size_t i = 0; i < outs.size(); i++) {
      pool[mapped ? 'l' : group.outs[i]].push_back(outs[i]);
    }
  }

  void add_node(DefMaker &d, Pool &pool)
  {
    const char *const math[] = {"math.add", "math.sub", "math.mul", "math.div"};
    const bool has_row = !pool['r'].empty(), has_column = !pool['l'].empty();
    switch (rng_.below(8)) {
    case 0:
      if (has_row) {
        pool['f'].push_back(d.add("row.number", {{"row", any(pool, 'r')}, {"name", "f"}}));
        return;
      }
      break;
    case 1:
      if (has_column) {
        pool['f'].push_back(d.add("x.sum", {{"values", any(pool, 'l')}}));
        return;
      }
      break;
    case 2:
      if (has_column) {
        pool['c'].push_back(set_column(d, any(pool, 'c'), "f", any(pool, 'l')));
        return;
      }
      break;
    case 3:
      pool['l'].push_back(get_column(d, any(pool, 'c'), "f"));
      return;
    case 4: {
      const From choice = has_row ? From(other_output(d.add("x.facts", {{"row", any(pool, 'r')}}), "flag")) :
                                    From(flag_value(rng_.below(2) != 0));
      pool['f'].push_back(
          d.add("switch.float", {{"choice", choice}, {"no", any_number(pool)}, {"yes", any_number(pool)}}));
      return;
    }
    case 5:
      if (!made_.empty()) {
        call(d, pool, made_[size_t(rng_.below(int(made_.size())))]);
        return;
      }
      break;
    default:
      break;
    }
    pool['f'].push_back(d.add(math[rng_.below(4)], {{"a", any_number(pool)}, {"b", any_number(pool)}}));
  }

  std::string add_table(DefMaker &d)
  {
    std::vector<RowEntry> rows;
    for (int i = rng_.below(4); i > 0; i--) {
      rows.push_back({int64_t(rows.size()) + 1, double(rng_.below(8) == 0 ? 0 : 1 + rng_.below(3)), "k"});
    }
    return add_rows(d, rows);
  }

  void add_definition(bool root)
  {
    const std::string label = "d" + std::to_string(made_.size() + 1);
    Made m{DefMaker(row_table(), label.c_str()), label, !root && rng_.below(4) != 0, ""};
    Pool pool = {{'r', {}}, {'c', {}}, {'l', {}}, {'f', {}}};
    if (m.has_row) {
      pool['r'].push_back(m.def.in("row"));
    }
    if (root) {
      pool['c'].push_back(add_table(m.def));
      pool['c'].push_back(add_table(m.def));
    }
    else {
      pool['c'].push_back(m.def.in("coll"));
      pool['f'].push_back(m.def.in("float"));
    }
    if (!made_.empty()) {
      call(m.def, pool, made_.back());
    }
    for (int i = 3 + rng_.below(root ? 8 : 5); i > 0; i--) {
      add_node(m.def, pool);
    }
    for (int i = (root ? 3 : 1) + rng_.below(3); i > 0; i--) {
      /* what a group gives for each row has to fit into a column */
      const char kinds[] = {'f', m.has_row ? 'f' : 'c', root ? 'l' : 'f'};
      const char kind = kinds[rng_.below(3)];
      if (!pool[kind].empty()) {
        m.def.out(kind == 'f' ? "float" : kind == 'l' ? "column" : "coll", any(pool, kind));
        m.outs += kind;
      }
    }
    if (m.outs.empty()) {
      m.def.out("coll", any(pool, 'c')); /* only a root can have no number */
      m.outs += 'c';
    }
    made_.push_back(std::move(m));
  }

  Random rng_;
  std::vector<Made> made_;
};

/* ---- The comparison ---- */

/* Now and then a limit of one value, which fails only the outputs that need it. */
RunOptions some_options(uint64_t seed)
{
  RunOptions options;
  Random rng(seed * 77);
  if (rng.below(6) == 0) {
    options.limits.max_ids = 2 + rng.below(8);
  }
  if (rng.below(6) == 0) {
    options.limits.max_depth = rng.below(3);
  }
  return options;
}

std::string compare_elements(uint64_t seed, EachCount &count)
{
  Cache warm, for_state;
  std::string why;
  element_rounds(seed, [&](const Runnable &g, const State &state) {
    const RunOptions options = some_options(seed);
    if (why.empty()) {
      why = compare_outputs(fault_table(), g, state, options, warm, count);
    }
    RunResult r;
    run(g.program, fault_table(), g.layout, g.values, state, for_state, options, r);
    return r.state;
  });
  return why;
}

std::string compare_rows(uint64_t seed, EachCount &count)
{
  RowGraphMaker maker(seed);
  RowBench b = maker.make();
  std::string why;
  for (int round = 0; round < kRounds && why.empty(); round++) {
    if (round > 0) {
      maker.change_values(b);
    }
    why = compare_outputs(*b.table, runnable(b), State(), some_options(seed), b.cache, count);
  }
  return why;
}

void compare_all(const char *what, std::string (*compare)(uint64_t, EachCount &), uint64_t first, int graphs)
{
  EachCount count;
  int differ = 0;
  for (int i = 0; i < graphs; i++) {
    const std::string why = compare(first + uint64_t(i), count);
    if (!why.empty() && ++differ <= 5) {
      fprintf(stderr, "%s, graph %llu: %s\n", what, (unsigned long long)first + i, why.c_str());
    }
  }
  printf("%d graphs %s: %d differ. %d outputs with a value, %d with an error, %d runs with both\n", graphs, what,
         differ, count.ready, count.failed, count.mixed);
  UT_CHECK(differ == 0);
  if (graphs >= 100) { /* or the test says little */
    UT_CHECK(count.failed > graphs && count.ready > graphs && count.mixed > graphs / 4);
  }
}

/* ---- Without the option ---- */

void print_plain(int graphs)
{
  Hasher128 h(ident::tag::TestOnly);
  int failed = 0, runs = 0;
  std::map<std::string, int> messages;
  for (int i = 1; i <= graphs; i++) {
    Random rng(uint64_t(i) * 13);
    RunOptions options = some_options(uint64_t(i));
    switch (rng.below(6)) {
    case 0:
      options.limits.max_steps = 1 + rng.below(60);
      break;
    case 1:
      options.limits.max_op_runs = 1 + rng.below(20);
      break;
    case 2:
      options.limits.max_bytes = 200 + rng.below(20000);
      break;
    case 3:
      options.limits.max_state = rng.below(3);
      break;
    default:
      break;
    }
    Cache cache;
    const auto add_run = [&](const OpTable &table, const Runnable &g, const State &state) {
      RunResult r;
      const bool ok = run(g.program, table, g.layout, g.values, state, cache, options, r);
      runs++;
      failed += !ok;
      messages[std::string(r.error.message.c_str()).substr(0, 24)]++;
      h.boolean(ok).i32(int(r.error.code)).str(view(r.error.describe())).i32(r.error.def).i64(r.error.node);
      h.u64(r.outputs.size());
      for (const Datum &v : r.outputs) {
        h.h128(v.hash());
      }
      h.h128(hash_state(r.state)).u64(r.dropped.size());
      const RunStats &s = r.stats;
      for (const int64_t n : {s.steps, s.op_runs, s.cache_hits, s.state_reads, s.rename_hits, s.kept_made, s.kept_hits,
                              s.given_bytes, s.result_bytes, s.renamed_bytes, s.thrown_out.entries, s.thrown_out.bytes,
                              cache.bytes(), int64_t(cache.size()), int64_t(s.renames.completed),
                              int64_t(s.renames.changed_back)}) {
        h.i64(n);
      }
      for (const Hash128 &key : cache.keys()) {
        h.h128(key);
      }
      return r.state;
    };
    element_rounds(uint64_t(i),
                   [&](const Runnable &g, const State &state) { return add_run(fault_table(), g, state); });
    cache.clear();
    RowGraphMaker maker{uint64_t(i)};
    RowBench b = maker.make();
    for (int round = 0; round < kRounds; round++) {
      add_run(*b.table, runnable(b), State());
      maker.change_values(b);
    }
  }
  for (const auto &[message, n] : messages) {
    printf("%7d  %s\n", n, message.c_str());
  }
  string hash;
  append_hash(hash, h.finish()); /* not hex(): check_shared_symbols */
  printf("%d runs, %d with an error: %s\n", runs, failed, hash.c_str());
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
    else if (i + 1 < argc && !strcmp(argv[i], "--plain")) {
      print_plain(atoi(argv[++i]));
      return ut_test_end();
    }
  }
  const auto start = std::chrono::steady_clock::now();
  compare_all("with groups, switches and feedback", compare_elements, first, graphs);
  compare_all("with a group for each row", compare_rows, first, graphs);
  printf("%.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return ut_test_end();
}
