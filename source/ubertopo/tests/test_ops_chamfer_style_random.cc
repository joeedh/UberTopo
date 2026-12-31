/* The corner styles flat and square of ops/chamfer at random corners, compared with a second version of the rules and
 * checked in exact fractions. Known results are in test_ops_chamfer_style.cc. */

#include <cstring>

#include "support/chamfer_style_check.h"

using namespace chamfer_check;

namespace {

/* The long form has this many times as many corners as the short one. */
constexpr int kLong = 40;

/* What to look for, and the smallest share of these corners at which each style has to fit. The shares are those of the
 * long form, less some margin. The short form may miss them by two corners, except where every corner has to fit. */
struct Group {
  const char *what;
  char kind;
  int faces;
  bool all;   /* all edges selected, or some */
  bool mixed; /* only corners whose selected edges are both convex and concave */
  int count;  /* in the short form */
  double flat, square;
};

std::optional<ex::Corner> make(std::mt19937 &rng, const Group &g)
{
  Wanted want;
  want.faces = g.faces;
  want.most_planes = 12;
  std::optional<ex::Corner> c;
  switch (g.kind) {
  case 'm':
    return mixed_corner(rng, g.faces);
  case 'h':
    want.hidden = true;
    return random_corner(rng, want);
  case 's':
    want.splits = true;
    return random_corner(rng, want);
  case 'n':
    c = plain_corner(rng, g.faces);
    break;
  case 'b':
    c = bent_corner(rng, g.faces);
    break;
  case 'c':
  case 'f': /* with the edges between faces in one plane */
    c = cube_corner(rng() % 256);
    if (c && (g.kind == 'c' || without_flat_edges(*c).size() < 3)) {
      c = without_flat_edges(*c);
    }
    if (c && c->size() < 3) {
      return {};
    }
    break;
  default:
    return random_corner(rng, want);
  }
  return c && rng() % 2 ? turned(rng, *c) : c;
}

void run(const Group &g, bool whole, uint32_t seed)
{
  std::mt19937 rng(seed);
  StyleTally flat, square;
  const int count = whole ? kLong * g.count : g.count;
  for (int i = 0; i < count;) {
    std::optional<ex::Corner> c = make(rng, g);
    if (!c) {
      continue;
    }
    select_edges(rng, *c, g.all, i % 3);
    if (g.mixed && !is_mixed(*c)) {
      continue;
    }
    i++;
    const uint32_t ids = rng();
    same_style(*c, ids, Style::Flat, g.what, &flat);
    same_style(*c, ids, Style::Square, g.what, &square);
  }
  printf("  %s, %s:", g.what, g.all ? "all" : "some");
  for (const auto &[name, t] : {std::pair("flat", &flat), std::pair("square", &square)}) {
    printf(" %s %d of %d fit, %d without a patch, %d with one face, %d with ends that aren't exact", name, t->fits, t->corners,
           t->no_patch, t->flat, t->free_ends);
    for (const auto &[why, times] : t->why) {
      if (why != ops::CornerMisfit::None) {
        printf(", %s %d", ops::corner_misfit_name(why), times);
      }
    }
    printf(";");
  }
  printf("\n");
  const auto enough = [&](const StyleTally &t, double share) {
    return t.fits + (whole || share == 1 ? 0 : 2) >= share * t.corners;
  };
  UT_CHECK(enough(flat, g.flat) && enough(square, g.square));
}

} // namespace

int main(int argc, char **argv)
{
  const bool whole = argc > 1 && !strcmp(argv[1], "--long");
  const int only = argc > 2 ? atoi(argv[2]) : -1;
  const uint32_t seed = argc > 3 ? uint32_t(atoi(argv[3])) : 51;
  const Group groups[] = {
      {"3 edges, mixed", 'm', 3, true, true, 40, 1, 1},
      {"3 edges, mixed", 'm', 3, false, true, 40, 1, 1},
      {"3 edges", 'r', 3, false, false, 40, 1, 1},
      {"4 edges, mixed", 'm', 4, true, true, 40, 0.99, 0.99},
      {"4 edges, mixed", 'm', 4, false, true, 40, 0.96, 0.98},
      {"4 edges, seen from one side, mixed", 'r', 4, false, true, 20, 0.92, 0.98},
      {"4 edges, seen from one side", 'r', 4, false, false, 20, 0.95, 0.985},
      {"5 edges, mixed", 'm', 5, true, true, 20, 0.985, 0.97},
      {"5 edges, mixed", 'm', 5, false, true, 20, 0.87, 0.91},
      {"5 edges, not seen from one side", 'h', 5, false, false, 20, 0.57, 0.73},
      {"6 edges, mixed", 'm', 6, true, true, 10, 0.98, 0.94},
      {"6 edges, mixed", 'm', 6, false, true, 10, 0.83, 0.86},
      {"cubes", 'c', 0, true, false, 20, 1, 1},
      {"cubes", 'c', 0, false, false, 20, 1, 1},
      {"4 edges in 26 directions", 'n', 4, true, false, 20, 0.99, 0.99},
      {"4 edges in 26 directions", 'n', 4, false, false, 20, 0.93, 0.955},
      {"4 edges, one nearly straight", 'b', 4, true, false, 30, 0.98, 0.99},
      {"4 edges, one nearly straight", 'b', 4, false, false, 30, 0.945, 0.965},
      {"cubes, faces in one plane", 'f', 0, true, false, 20, 1, 1},
      {"cubes, faces in one plane", 'f', 0, false, false, 20, 1, 1},
      {"3 edges, faces in one plane", 's', 3, true, false, 20, 1, 1},
      {"4 edges, faces in one plane", 's', 4, false, false, 20, 0.93, 0.975},
  };
  int number = 0;
  for (const Group &g : groups) {
    if (only < 0 || only == number) {
      run(g, whole, seed + uint32_t(number));
    }
    number++;
  }
  return ut_test_end();
}
