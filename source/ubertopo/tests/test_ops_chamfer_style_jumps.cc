/* How often the surface at a corner jumps when a chamfer's distance grows evenly, with the style that ops::chamfer will use
 * without a choice: flat where convex and concave edges are selected and it fits, otherwise a way without a patch. */

#include <cstring>

#include "support/chamfer_check.h"
#include "support/chamfer_surface.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_check;
using chamfer_surface::Surface;
using chamfer_surface::surface_of;

namespace {

/* What the surface is at one point of a sweep. */
struct Step {
  std::optional<Surface> surface; /* none if the corner is refused */
  bool flat = false;
};

Step solve(const ops::ChamferCorner &in, ops::CornerPatchStyle style)
{
  const ops::CornerStyleSolution s = ops::solve_corner_style(in, style);
  if (s.fits()) {
    return {surface_of(in, &s.way), true};
  }
  const ops::CornerSolution p = ops::solve_corner(in);
  return {p.ok() ? std::optional(surface_of(in, &p.ways[0])) : std::nullopt, false};
}

struct Jumps {
  int sweeps = 0, jumps = 0, style = 0;
  std::vector<double> sizes;
};

/* One distance grows from a third to three times its value. */
void sweep(const ex::Corner &c, int edge, int side, ops::CornerPatchStyle style, Jumps &out)
{
  constexpr int kSteps = 100;
  constexpr double kJump = 0.01; /* a change that stays larger than this however small the step is */
  const ops::ChamferCorner start = input_of(c, 1);
  double unit = 1;
  const auto at = [&](double times) {
    ops::ChamferCorner in = start;
    unit = 0;
    for (int s = 0; s < 2; s++) {
      in.edges[edge].distance[s] *= side == 2 || side == s ? times : 1;
    }
    for (const ops::ChamferCorner::Edge &e : in.edges) {
      unit = e.selected ? std::max({unit, e.distance[0], e.distance[1]}) : unit;
    }
    return solve(in, style);
  };
  out.sweeps++;
  Step last;
  double last_at = 0;
  for (int i = 0; i <= kSteps; i++) {
    const double now_at = std::exp((2.0 * i / kSteps - 1) * std::log(3.0) + 1e-4);
    Step now = at(now_at);
    if (last.surface && now.surface) {
      double size = apart(*last.surface, *now.surface) / unit;
      if (size > 3 * kJump) {
        /* always the half with the larger change */
        double a = last_at, b = now_at;
        Step from = last, to = now;
        for (int j = 0; j < 22 && size > kJump; j++) {
          const double middle = 0.5 * (a + b);
          Step half = at(middle);
          if (!half.surface) {
            break;
          }
          const double before = apart(*from.surface, *half.surface) / unit;
          const double after = apart(*half.surface, *to.surface) / unit;
          size = std::max(before, after);
          (before > after ? b : a) = middle;
          (before > after ? to : from) = half;
        }
        if (size > kJump) {
          out.jumps++;
          out.style += from.flat != to.flat;
          out.sizes.push_back(size);
        }
      }
    }
    last = std::move(now);
    last_at = now_at;
  }
}

/* The most jumps in a sweep, on average, in the long form and in the short one. The corners don't depend on the compiler,
 * so the numbers hardly change. */
struct Group {
  const char *what;
  char kind;
  int faces;
  bool all;
  int count; /* in the short form; ten times as many in the long one */
  double most, most_short;
};

void run(const Group &g, bool whole, uint32_t seed, ops::CornerPatchStyle style)
{
  std::mt19937 rng(seed);
  Jumps jumps;
  while (jumps.sweeps < (whole ? 10 * g.count : g.count)) {
    std::optional<ex::Corner> c;
    if (g.kind == 'm') {
      c = mixed_corner(rng, g.faces);
    }
    else if (g.kind == 'b') {
      c = bent_corner(rng, g.faces);
    }
    else {
      c = cube_corner(rng() % 256);
      c = c ? std::optional(without_flat_edges(*c)) : c;
    }
    if (!c || c->size() < 3) {
      continue;
    }
    select_edges(rng, *c, g.all, jumps.sweeps % 3);
    if (!is_mixed(*c)) {
      continue;
    }
    std::vector<int> selected;
    for (size_t i = 0; i < c->size(); i++) {
      if (c->selected[i]) {
        selected.push_back(int(i));
      }
    }
    const int edge = selected[rng() % selected.size()], one = int(rng() % 2);
    sweep(*c, edge, jumps.sweeps % 2 ? 2 : one, style, jumps);
  }
  std::sort(jumps.sizes.begin(), jumps.sizes.end());
  const double mean = double(jumps.jumps) / jumps.sweeps;
  printf("  %s, %s: %d sweeps, %.3f jumps in each, %d of %d between styles", g.what, g.all ? "all" : "some", jumps.sweeps,
         mean, jumps.style, jumps.jumps);
  if (!jumps.sizes.empty()) {
    printf("; median %.2f, largest %.2f", jumps.sizes[jumps.sizes.size() / 2], jumps.sizes.back());
  }
  printf("\n");
  UT_CHECK(mean <= (whole ? g.most : g.most_short));
}

} // namespace

int main(int argc, char **argv)
{
  ops::set_corner_log([](std::string_view) {});
  const bool whole = argc > 1 && !strcmp(argv[1], "--long");
  /* to measure by hand: one group, another seed, the style square */
  const int only = argc > 2 ? atoi(argv[2]) : -1;
  const uint32_t seed = argc > 3 ? uint32_t(atoi(argv[3])) : 61;
  const auto style = argc > 4 ? ops::CornerPatchStyle::Square : ops::CornerPatchStyle::Flat;
  const Group groups[] = {
      {"3 edges", 'm', 3, true, 12, 0, 0},
      {"3 edges", 'm', 3, false, 12, 0, 0},
      {"cubes", 'c', 0, false, 12, 0.15, 0.25},
      {"4 edges", 'm', 4, true, 24, 0.12, 0.17},
      {"4 edges", 'm', 4, false, 24, 0.12, 0.13},
      {"5 edges", 'm', 5, true, 12, 0.3, 0.42},
      {"5 edges", 'm', 5, false, 12, 0.3, 0.59},
      {"4 edges, one nearly straight", 'b', 4, true, 24, 0.55, 0.5},
      {"4 edges, one nearly straight", 'b', 4, false, 24, 0.32, 0.38},
  };
  int number = 0;
  for (const Group &g : groups) {
    if (only < 0 || only == number) {
      run(g, whole, seed + uint32_t(number), style);
    }
    number++;
  }
  return ut_test_end();
}
