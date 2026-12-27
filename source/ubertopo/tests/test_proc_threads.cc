/* proc/: four runs at once (proc/run/run.h), each by a worker with everything of its own. Each evaluates the
 * fence of data/proc, a graph with a list, a large grid and a switch, and the power line, whose wires are kept in the
 * worker's cache. It has to give what one gives alone.
 * The thread sanitizer in CI (gcc-tsan) says whether they share anything. It leaves out test_proc_run, so
 * this is a program of its own, and has to stay short. A worker may not use UT_CHECK or the static tables
 * of the other tests. */

#include "support/proc/spike_ops.h"
#include "support/proc_bench.h"

#include "ubertopo/proc/nodes/columns/compare.h"
#include "ubertopo/proc/value/data_source.h"
#include "ubertopo/shape/all_ops.h"

#include <atomic>
#include <chrono>
#include <thread>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr int kWorkers = 4;
constexpr int kFrames = 3;
/** Above 4,096 samples, so that they come from the data source. */
constexpr int kSide = 70;

using Lines = std::vector<std::string>;

/** Read once. The workers only read it. */
struct Files {
  std::string graph, frames[kFrames], expected;
  /** The power line, its values, and those with a corner somewhere else. */
  std::string line, line_values[2];
};

std::string read_file(const std::string &name)
{
  const std::string path = std::string(UT_PROC_DATA_DIR) + "/" + name;
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    fprintf(stderr, "can't open %s\n", path.c_str());
    UT_CHECK(false);
    return out;
  }
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  fclose(f);
  return out;
}

const char *const kSizes = R"(def d1 root
  in 101 float "level"
  out 201 body "body"
  node 1 math.compare
    param op less
    a = in 101
    b = value
  node 2 size.add
    before = none
    height = value
  node 3 w.height
    before = 2 items
  node 4 body.box
    size_x = 3 height
    size_y = 3 height
    size_z = 3 height
  node 5 body.extrude
    body = 4 body
    face = 4 top
    distance = 3 height
  node 6 switch.body
    choice = 1 flag
    no = 4 body
    yes = 5 body
  result 201 = 6 value
)";

/* The mean of the samples, and to it the heights of the list. */
void height(OpCall &c)
{
  const Records r = c.records(1, 0);
  if (!r) {
    return;
  }
  const Grid &g = c.grid(0);
  double sum = 0;
  for (int i = 0; i < g.rows(); i++) {
    for (int k = 0; k < g.columns(); k++) {
      sum += g.at(i, k);
    }
  }
  sum /= double(g.rows()) * double(g.columns());
  for (int e = 0; e < r.size(); e++) {
    sum += r.list->value(e, 0).f[0];
  }
  c.give_number(0, sum);
}

class Worker {
public:
  Lines lines;

  Worker()
  {
    string why;
    ListDef list;
    list.name = "size";
    list.fields.append(FieldDef{"height", kFloat, Value()});
    TypeDef grid;
    grid.name = "samples";
    grid.kind = TypeKind::Grid;
    if (!add_number_ops(table_, why) || !add_compare_op(table_, why) || !proc_spike::add_spike_ops(table_, types_, why) ||
        table_.add_switch(types_.body, why) < 0 || (sizes_ = table_.add_list(list, why)) < 0 ||
        (samples_ = table_.add_type(grid, why)) < 0)
    {
      say("the table", why);
      return;
    }
    if (!shape::add_all_ops(line_table_, why)) {
      say("the table of the line", why);
      return;
    }
    /* the default holds a list, which is why a table can't be shared */
    ListBuilder b(table_.type(sizes_)->list);
    const Value entry = number(0.25);
    b.append(&entry);
    OpDef op = make_op("w.height", 1, {input("before", sizes_, true)}, {{"height", kFloat}},
                       {{"heights", samples_, false, Value()},
                        {"sizes", sizes_, false, list_value(sizes_, b.finish())}});
    op.fn = height;
    op.tier = OpTier::Exact;
    if (table_.add_op(op, why) < 0) {
      say("the op", why);
      return;
    }
    Vector<double, 1> samples;
    for (int i = 0; i < kSide * kSide; i++) {
      samples.append(1 + 0.001 * double(i % 97));
    }
    const GridPtr made = Grid::make(kSide, kSide, std::move(samples), why);
    grid_ = GridName{made->hash(), kSide, kSide};
    data_.add(made);
  }

  /** Twice, the second time from the cache. */
  void work(const Files &files)
  {
    for (int round = 0; round < 2; round++) {
      fence(files, round);
      sizes(round);
      power_line(files, round);
    }
  }

private:
  void say(const char *what, const string &text)
  {
    lines.push_back(std::string(what) + ": " + text.c_str());
  }
  std::string hex(Hash128 h) const
  {
    proc::string out;
    proc::append_hash(out, h); /* not hex(): check_shared_symbols */
    return out.c_str();
  }

  bool read(const OpTable &table, const std::string &text, Program &program, Layout &layout)
  {
    Error error;
    if (!read_graph(text, table, Limits(), program, layout, error)) {
      say("the graph", error.describe());
      return false;
    }
    return true;
  }

  bool run_once(const OpTable &table, Cache &cache, const Program &program, const Layout &layout,
                const RunValues &values, const State &state, int round, RunResult &r)
  {
    RunOptions options;
    options.tier = RunTier::Strict;
    options.data = &data_;
    if (!run(program, table, layout, values, state, cache, options, r)) {
      say("the run", r.error.describe());
      return false;
    }
    if (round > 0 && r.stats.op_runs != 0) {
      lines.push_back("an op ran again");
    }
    return true;
  }

  void fence(const Files &files, int round)
  {
    Program program;
    Layout layout;
    if (!read(table_, files.graph, program, layout)) {
      return;
    }
    State state;
    for (int i = 0; i < kFrames; i++) {
      RunValues values;
      Error error;
      RunResult r;
      if (!read_values(files.frames[i], program, table_, layout, hash_graph_text(files.graph), Limits(), values, error)) {
        return say("the values", error.describe());
      }
      if (!run_once(table_, cache_, program, layout, values, state, round, r)) {
        return;
      }
      state = r.state;
      const std::string start = "frame " + std::to_string(i + 1);
      lines.push_back(start + " body " + hex(r.outputs[0].content_hash()));
      lines.push_back(start + " state " + hex(hash_state(state)));
    }
  }

  void sizes(int round)
  {
    Program program;
    Layout layout;
    if (!read(table_, graph_text(kSizes), program, layout)) {
      return;
    }
    Vector<ValueSlot> slots;
    value_slots(program, table_, program.root, slots);
    RunValues values;
    values.defs.resize(program.defs.size());
    for (const ValueSlot &s : slots) {
      values.defs[program.root].append(s.type == samples_ ? grid_value(samples_, grid_) :
                                       s.type == sizes_   ? table_.op(table_.find_op("w.height"))->params[1].default_value :
                                                            number(0.5));
    }
    for (double level : {0.0, 1.0}) {
      values.inputs = Vector<Value>{number(level)};
      RunResult r;
      if (!run_once(table_, cache_, program, layout, values, State(), round, r)) {
        return;
      }
      lines.push_back("level " + std::to_string(int(level)) + " body " + hex(r.outputs[0].content_hash()));
    }
  }

  /** Each worker makes the wires itself, and finds only its own. */
  void power_line(const Files &files, int round)
  {
    Program program;
    Layout layout;
    if (!read(line_table_, files.line, program, layout)) {
      return;
    }
    for (const std::string &text : files.line_values) {
      RunValues values;
      Error error;
      RunResult r;
      if (!read_values(text, program, line_table_, layout, hash_graph_text(files.line), Limits(), values, error)) {
        return say("the values of the line", error.describe());
      }
      if (!run_once(line_table_, line_cache_, program, layout, values, State(), round, r)) {
        return;
      }
      std::string line = std::to_string(r.stats.kept_made) + " wires made, " + std::to_string(r.stats.kept_hits) + " found";
      for (const Datum &v : r.outputs) {
        line += " " + hex(v.content_hash());
      }
      lines.push_back(line);
    }
  }

  OpTable table_, line_table_;
  proc_spike::SpikeTypes types_;
  TypeId sizes_ = kNoType, samples_ = kNoType;
  GridName grid_;
  MemoryData data_;
  Cache cache_, line_cache_;
};

} // namespace

int main()
{
  Files files;
  files.graph = read_file("fence.graph.txt");
  files.expected = read_file("fence.expected.txt");
  for (int i = 0; i < kFrames; i++) {
    files.frames[i] = read_file("fence.frame" + std::to_string(i + 1) + ".values.txt");
  }
  files.line = read_file("power_line.graph.txt");
  files.line_values[0] = files.line_values[1] = read_file("power_line.values.txt");
  std::string &moved = files.line_values[1];
  const std::string row = "row \"e\" 264 42 0";
  UT_CHECK(moved.find(row) != std::string::npos);
  moved.replace(moved.find(row), row.size(), "row \"e\" 264 45 0");

  const auto start = std::chrono::steady_clock::now();
  Lines got[kWorkers];
  std::atomic<int> ready{0};
  std::vector<std::thread> threads;
  for (Lines &mine : got) {
    threads.emplace_back([&files, &ready, &mine] {
      Worker w;
      ready++;
      while (ready < kWorkers) {
        std::this_thread::yield();
      }
      w.work(files);
      mine = std::move(w.lines);
    });
  }
  for (std::thread &t : threads) {
    t.join();
  }
  printf("%d workers: %.2f s\n", kWorkers,
         std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

  /* one alone, after the others, so that nothing is ready for them that a first run makes */
  Worker alone;
  alone.work(files);
  std::string frames;
  for (int i = 0; i < 2 * kFrames && i < int(alone.lines.size()); i++) {
    frames += alone.lines[size_t(i)] + "\n";
  }
  UT_CHECK(frames == files.expected);
  UT_CHECK(alone.lines.size() == 2 * (kFrames * 2 + 4));
  /* the first line makes all of its wires, and the second only those of the last spans */
  const bool has_lines = alone.lines.size() >= 10;
  UT_CHECK(has_lines && alone.lines[8].find(" wires made, 0 found") != std::string::npos);
  UT_CHECK(has_lines && alone.lines[9].find(", 0 found") == std::string::npos);
  UT_CHECK(alone.lines.size() < 8 || alone.lines[6] != alone.lines[7]); /* the switch had two sides */
  for (const Lines &mine : got) {
    UT_CHECK(mine == alone.lines);
  }
  if (ubertopo::test::failures()) {
    for (const std::string &line : got[0]) {
      fprintf(stderr, "%s\n", line.c_str());
    }
  }
  return ut_test_end();
}
