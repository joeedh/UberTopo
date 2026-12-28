#pragma once

/* What each op of a table takes when a graph is run: time and new bytes in the cache. For measurements by hand. */

#include "proc_op_times.h"

#include "ubertopo/proc/run/cache.h"
#include "ubertopo/proc/run/op_call.h"

#include <map>

namespace ubertopo::test {

/** What the functions of the ops took in one run, and what the cache got from each op until the next one was called:
 * its results, and their copies with other ids if they entered or left a group. */
struct OpCosts {
  std::map<std::string, double> ms, bytes;
  const proc::Cache *cache = nullptr;
  std::string last;
  int64_t before = 0;

  void end_last()
  {
    if (cache) {
      bytes[last] += double(cache->bytes() - before);
      before = cache->bytes();
    }
  }
  /** Without a cache it counts only the time. */
  void start(const proc::Cache *of = nullptr)
  {
    *this = OpCosts();
    cache = of;
    before = of ? of->bytes() : 0;
  }
};
inline OpCosts costs;
inline std::map<std::string, proc::OpFn> op_fns;

inline void timed_op(proc::OpCall &call)
{
  costs.end_last();
  costs.last = call.op().name.c_str();
  const auto start = OpTimer::Clock::now();
  op_fns[costs.last](call);
  costs.ms[costs.last] += OpTimer::ms_since(start);
}

/** Every op of the table is counted in `costs` from now on. */
inline void count_ops(proc::OpTable &table)
{
  for (int i = 0; i < table.op_count(); i++) {
    proc::OpDef &op = const_cast<proc::OpDef &>(*table.op(i));
    if (op.fn && op.fn != timed_op) {
      op_fns[op.name.c_str()] = op.fn;
      op.fn = timed_op;
    }
  }
}

} // namespace ubertopo::test
