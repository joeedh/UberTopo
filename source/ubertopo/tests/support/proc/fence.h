#pragma once

/* The fence of data/proc, the proof graph of the bridge spike, for the tests that run it. The test needs the
 * compile definition UT_PROC_DATA_DIR. */

#include "spike_bench.h"

#include <algorithm>
#include <chrono>

namespace ubertopo::test {

inline PersistentId path_id(int vertex)
{
  return PersistentId{uint64_t(vertex + 1), 0xfce};
}

inline std::string read_file(const std::string &name)
{
  const std::string path = std::string(UT_PROC_DATA_DIR) + "/" + name;
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    fprintf(stderr, "can't open %s\n", path.c_str());
    UT_CHECK(false);
    exit(1);
  }
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  fclose(f);
  return out;
}

inline std::string values_name(int frame)
{
  return "fence.frame" + std::to_string(frame + 1) + ".values.txt";
}

struct Fence : SpikeBench {
  Hash128 graph;

  Fence() : Fence(read_file("fence.graph.txt")) {}
  explicit Fence(const std::string &text) : SpikeBench(text), graph(hash_graph_text(text)) {}

  /** Takes the values of a frame from its file, and runs. */
  void frame(int i)
  {
    load_values(read_file(values_name(i)));
    run_ok();
  }
  void load_values(const std::string &text)
  {
    Error error;
    if (!read_values(text, program, *table, layout, graph, Limits(), values, error)) {
      fprintf(stderr, "%s (the graph's hash is %s)\n", error.describe().c_str(), hex(graph).c_str());
      UT_CHECK(false);
      exit(1);
    }
  }
  int64_t math_runs() const
  {
    return runs("math.add") + runs("math.mul");
  }
};

/** Gives the fence a straight path with this many stations. */
inline void straight(Fence &f, int stations, double end_y = 0)
{
  f.load_values(read_file(values_name(0)));
  for (Vector<Value, 1> &def : f.values.defs) {
    for (Value &v : def) {
      if (v.rows.size() > 0) {
        v.rows.resize(2);
        v.rows[1].v[0] = 2.5 * (stations - 1);
        v.rows[1].v[1] = end_y;
      }
    }
  }
  /* a little less than 2.5, so that no rounding costs a step */
  f.values.inputs[1] = number(2.5 * (1 - 1e-9));
}

/** The fence's root as a group in another root, so that the whole fence leaves a group. */
inline std::string wrapped(std::string text)
{
  text.replace(text.find("def d6 root"), 11, "def d6 group");
  text.replace(text.rfind("end\n"), 4, R"(def d7 root
  in 1 float "height"
  in 2 float "spacing"
  out 3 body "body"
  node 10 group d6
    1 = in 1
    2 = in 2
  result 3 = 10 3
end
)");
  return text;
}

/* A Fence of the wrapped text with the values of the plain one. */
inline void copy_values(const Fence &from, Fence &to)
{
  for (size_t d = 0; d < from.values.defs.size(); d++) {
    for (size_t e = 0; e < to.program.defs.size(); e++) {
      if (view(to.program.defs[e].label) == view(from.program.defs[d].label)) {
        to.values.defs[e] = from.values.defs[d];
      }
    }
  }
  to.values.inputs = from.values.inputs;
}

/* ---- Times ---- */

inline double ms_since(std::chrono::steady_clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
/** The median time of @p rounds calls. */
template <typename F> double median_ms(int rounds, F &&f)
{
  std::vector<double> times;
  for (int i = 0; i < rounds; i++) {
    const auto start = std::chrono::steady_clock::now();
    f();
    times.push_back(ms_since(start));
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

} // namespace ubertopo::test
