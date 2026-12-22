/* geom/tri_meet.h (plan 2026-12-22-clearance-overlap-thickness, stage 0).
 *
 * Oracle: separating axes in exact integers (support/tri_oracle.h) on
 * triangles with small integer corners, where touches and degeneracies are
 * common: corners on a 5x5x5 grid, also squashed to a plane or a line. The
 * same configurations are checked in double far from the origin (an exact
 * power-of-two scale and offset) and in Lattice. Hand cases name the kinds of
 * touch: a corner on a face, an edge across an edge, coplanar overlap and
 * containment, a piercing edge, collinear and point triangles.
 *
 * Usage: test_tri_meet [--long] */

#include <array>
#include <cstdio>
#include <string_view>

#include "support/splitmix64.h"
#include "support/tri_oracle.h"
#include "ubertopo/geom/tri_meet.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::test::SplitMix64;
using I3 = std::array<int64_t, 3>;

namespace {

template <geom::CoordType C> geom::Point<C> pt(const I3 &v, double scale, double off)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return geom::Point<C>(geom::Lattice(v[0]), geom::Lattice(v[1]), geom::Lattice(v[2]));
  }
  else {
    return geom::Point<C>(C(double(v[0]) * scale + off), C(double(v[1]) * scale + off),
                          C(double(v[2]) * scale + off));
  }
}

template <geom::CoordType C> bool meet(const I3 a[3], const I3 b[3], double scale = 1, double off = 0)
{
  const geom::Point<C> pa[3] = {pt<C>(a[0], scale, off), pt<C>(a[1], scale, off), pt<C>(a[2], scale, off)};
  const geom::Point<C> pb[3] = {pt<C>(b[0], scale, off), pt<C>(b[1], scale, off), pt<C>(b[2], scale, off)};
  return geom::triangles_meet<C>(pa, pb);
}

int mismatches = 0;

void check_all(const I3 a[3], const I3 b[3], const char *what)
{
  const bool want = test::int_tris_meet(a, b);
  const bool got[4] = {meet<double>(a, b), meet<double>(a, b, 0x1p-10, 0x1p20), meet<geom::Lattice>(a, b),
                       meet<double>(b, a)};
  for (int i = 0; i < 4; i++) {
    if (got[i] != want) {
      mismatches++;
      if (mismatches < 10) {
        fprintf(stderr, "  %s (variant %d): want %d\n", what, i, int(want));
      }
    }
  }
}

void hand_cases()
{
  const I3 t[3] = {{0, 0, 0}, {4, 0, 0}, {0, 4, 0}};
  struct Case {
    I3 b[3];
    bool meets;
    const char *what;
  };
  const Case cs[] = {
      {{{1, 1, 0}, {1, 1, 3}, {2, 1, 3}}, true, "corner on the face"},
      {{{1, 1, 1}, {1, 1, 3}, {2, 1, 3}}, false, "above the face"},
      {{{2, 2, -1}, {2, 2, 1}, {3, 3, 1}}, true, "edge pierces the face edge"},
      {{{1, 1, -1}, {1, 1, 1}, {9, 9, 1}}, true, "edge pierces the face"},
      {{{4, 0, 0}, {6, 0, 0}, {5, 0, 2}}, true, "corner on corner"},
      {{{5, 0, 0}, {6, 0, 0}, {5, 0, 2}}, false, "beside the corner"},
      {{{2, -1, 0}, {2, 1, 0}, {2, -1, 2}}, true, "edge across an edge"},
      {{{1, 1, 0}, {2, 1, 0}, {1, 2, 0}}, true, "coplanar, inside"},
      {{{-1, -1, 0}, {9, -1, 0}, {-1, 9, 0}}, true, "coplanar, around"},
      {{{3, 3, 0}, {5, 3, 0}, {3, 5, 0}}, false, "coplanar, apart"},
      {{{2, 2, 0}, {5, 3, 0}, {3, 5, 0}}, true, "coplanar, touching at a corner"},
      {{{1, 1, 0}, {2, 2, 0}, {3, 3, 0}}, true, "collinear, inside"},
      {{{1, 1, 1}, {2, 2, 1}, {3, 3, 1}}, false, "collinear, above"},
      {{{1, 1, 0}, {1, 1, 0}, {1, 1, 0}}, true, "a point inside"},
      {{{3, 3, 0}, {3, 3, 0}, {3, 3, 0}}, false, "a point beside"},
      {{{2, 2, 0}, {2, 2, 0}, {2, 2, 0}}, true, "a point on the edge"},
      {{{0, 4, 0}, {0, 8, 0}, {0, 6, 0}}, true, "collinear, touching a corner"},
  };
  for (const Case &c : cs) {
    const bool got = meet<double>(t, c.b);
    UT_CHECK(got == c.meets);
    if (got != c.meets) {
      fprintf(stderr, "  %s\n", c.what);
    }
    UT_CHECK(test::int_tris_meet(t, c.b) == c.meets); /* the oracle agrees */
    check_all(t, c.b, c.what);
  }
}

/* random corners on a small grid, flattened at times to a plane or line */
void random_cases(int n)
{
  SplitMix64 r(0x3ee7);
  for (int i = 0; i < n; i++) {
    I3 a[3], b[3];
    const int flat = int(r.below(4)); /* 0: none, 1: z = 0, 2: a line, 3: a shared z plane */
    for (int j = 0; j < 3; j++) {
      for (int c = 0; c < 3; c++) {
        a[j][c] = r.range(-2, 2);
        b[j][c] = r.range(-2, 2);
      }
      if (flat == 1 || flat == 3) {
        a[j][2] = 0;
        if (flat == 3) {
          b[j][2] = 0;
        }
      }
      if (flat == 2) {
        const int64_t t = r.range(-2, 2);
        a[j] = {t, t, -t};
      }
    }
    check_all(a, b, "random");
  }
}

} // namespace

int main(int argc, char **argv)
{
  bool heavy = false;
  for (int i = 1; i < argc; i++) {
    heavy |= std::string_view(argv[i]) == "--long";
  }
  hand_cases();
  random_cases(heavy ? 200000 : 4000);
  UT_CHECK(mismatches == 0);
  return ut_test_end();
}
