#pragma once

/* Reads the files of data/proc, and measures times, for tests without coredcc. The test needs the compile
 * definition UT_PROC_DATA_DIR. */

#include "../ut_test.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace ubertopo::test {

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
