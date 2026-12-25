#pragma once

/* Measures one op of a graph: alone, and with the run around it, in which only it runs and the cache has the rest. */

#include "proc_placements.h"

#include <algorithm>
#include <chrono>

namespace ubertopo::test {

class OpTimer {
public:
  using Clock = std::chrono::steady_clock;
  static double ms_since(Clock::time_point start)
  {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  }
  static double median(std::vector<double> times)
  {
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
  }

  /** Its table is @p table with the op `timed`, which does what the op @p name does. */
  explicit OpTimer(const char *name, const OpTable &table = placement_table()) : name_(name), table_(table)
  {
    OpDef op = *table_.op(table_.find_op(name));
    fn() = op.fn;
    op.name = "timed";
    op.inputs.append(InputDef{"again", kInt, false, Value()}); /* another number makes it run again */
    again_ = int(op.inputs.size()) - 1;
    op.fn = timed;
    string why;
    UT_CHECK(table_.add_op(std::move(op), why) >= 0);
  }
  const OpTable &table() const
  {
    return table_;
  }

  /** Runs @p d several times, whose node `timed` has the output @p made, and prints the medians. */
  void print(const DefMaker &d, const std::string &made, const char *what)
  {
    constexpr int kRuns = 15;
    PlaceBench b;
    b.table = &table_;
    use_defs(b, {&d});
    std::vector<double> alone, all;
    for (int i = 0; i <= kRuns; i++) {
      b.set("d1", std::stoi(made), whole(i), ValueSlot::Kind::Input, again_);
      const auto start = Clock::now();
      b.run_ok();
      if (i > 0) { /* the first one makes the inputs too */
        all.push_back(ms_since(start));
        alone.push_back(ms());
        UT_CHECK(b.r.stats.op_runs == 1);
      }
    }
    printf("  %-17s %-20s %8.2f ms in the op, %8.2f ms the run\n", name_, what, median(alone), median(all));
  }

private:
  static OpFn &fn()
  {
    static OpFn f = nullptr;
    return f;
  }
  static double &ms()
  {
    static double v = 0;
    return v;
  }
  static void timed(OpCall &call)
  {
    const auto start = Clock::now();
    fn()(call);
    ms() = ms_since(start);
  }

  const char *name_;
  OpTable table_;
  int again_ = 0;
};

/** @p rows rows that have a frame and `next`. */
inline std::string add_many_frames(DefMaker &d, int rows)
{
  const std::string items = d.add("x.next", {{"items", d.add("series", {{"count", whole(rows)}})}});
  const std::string x = get_column(d, items, "number");
  const std::string at = d.add("column.vec3", {{"x", x}, {"y", x}, {"z", x}});
  return set_column(d, items, "frame", d.add("column.frame", {{"at", at}}));
}

} // namespace ubertopo::test
