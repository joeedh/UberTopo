#pragma once

/* A part of a UV sweep, for ctest: `--sample N R` runs the runs whose number is R modulo N, and leaves out the points of
 * a million triangles. Without it a sweep is whole. A run is a point in one coordinate type (and mode); neighbours
 * differ in their type, so an N that 3 doesn't divide gives every type its turn. */

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "gen/uv_cases/registry.h"

namespace ubertopo::test::uvcases {

class Sample {
public:
  Sample(int argc, char **argv)
  {
    for (int i = 1; i + 2 < argc; i++) {
      if (std::string_view(argv[i]) == "--sample") {
        every_ = std::max(1, atoi(argv[i + 1]));
        rest_ = atoi(argv[i + 2]);
        whole_ = false;
      }
    }
  }

  /** Whether the next run is in the sample. Call it once for each run of the sweep. */
  bool take(const CaseRun &run)
  {
    if (whole_) {
      return true;
    }
    if (std::string_view(run.def->id) == "Z1" && run.def->sweep[run.point].v[1] >= 1e6) {
      return false;
    }
    return number_++ % every_ == rest_;
  }

private:
  int every_ = 1, rest_ = 0, number_ = 0;
  bool whole_ = true;
};

} // namespace ubertopo::test::uvcases
