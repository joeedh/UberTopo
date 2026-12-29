/* build_regions() with sheets on, in and through fins (plan 2026-12-28-crossing-sheets, stage 1).
 *
 * A fin is a face of an outer shell with that shell on both sides. nest() leaves fins out of the winding that places a
 * shell, so a sheet that touches one gets its region like any other. The spaces that the sheets lie in are known from
 * how the rooms are made (support/fin_rooms.h). */

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/regions.h"

#include "litestl/util/alloc.h"
#include "support/edit_fixture.h"
#include "support/fin_rooms.h"
#include "support/topo_fixtures.h"
#include "ut_test.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using test::FinKind;
using test::FinPlace;
using test::FinRooms;
using test::I3;
using test::SplitMix64;

namespace {

/* How many sheet shells have their test point, their first vertex that the outer shell of their region doesn't have, on
 * a face of that shell. With the fins in the winding each of them was a TouchingShell. */
template <geom::CoordType C> uint32_t on_outer_shell(const Complex<C> &k)
{
  std::vector<std::vector<uint32_t>> sides(k.shells.capacity()), verts(k.shells.capacity());
  std::vector<uint8_t> sheet(k.shells.capacity(), 1);
  k.faces.for_each_live([&](uint32_t f) {
    for (uint32_t s = 0; s < 2; s++) {
      const uint32_t sh = k.shell(FaceRef(f), s).i;
      sides[sh].push_back(2 * f + s);
      sheet[sh] = sheet[sh] && k.shell(FaceRef(f), 1 - s).i == sh;
      k.for_each_loop(FaceRef(f), [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef c) { verts[sh].push_back(k.start_vert(c).i); });
      });
    }
  });
  /* the outer shell of a region has its first corner in x, y, z */
  std::vector<uint32_t> outer(k.regions.capacity(), NONE), first(k.regions.capacity(), NONE);
  for (uint32_t sh = 0; sh < sides.size(); sh++) {
    std::sort(verts[sh].begin(), verts[sh].end());
    if (sides[sh].empty() || sheet[sh]) {
      continue;
    }
    const uint32_t r = k.region(FaceRef(sides[sh][0] / 2), sides[sh][0] & 1).i;
    for (uint32_t v : verts[sh]) {
      if (first[r] == NONE || geom::lex_compare<C>(k.pos(VertRef(v)), k.pos(VertRef(first[r]))) < 0) {
        first[r] = v;
        outer[r] = sh;
      }
    }
  }
  uint32_t n = 0;
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  std::map<uint32_t, SideWinding<C>> all;
  for (uint32_t sh = 0; sh < sides.size(); sh++) {
    if (sides[sh].empty() || !sheet[sh]) {
      continue;
    }
    const uint32_t r = k.region(FaceRef(sides[sh][0] / 2), 0).i;
    if (r == 0) {
      continue;
    }
    const uint32_t b = outer[r];
    const auto [w, fresh] = all.try_emplace(b);
    if (fresh) {
      for (uint32_t s : sides[b]) {
        w->second.add(k, s, sk, tess);
      }
      w->second.finish();
    }
    for (uint32_t v : verts[sh]) {
      if (!std::binary_search(verts[b].begin(), verts[b].end(), v)) {
        n += w->second.winding(k.pos(VertRef(v))).status == WindingStatus::Boundary;
        break;
      }
    }
  }
  return n;
}

/* The regions of one set of rooms in several orders of its vertices and faces. */
template <geom::CoordType C> void check_rooms(const FinRooms &rooms, const FinPlace &place, uint64_t seed, uint32_t &touching)
{
  for (uint64_t order = 0; order < 3; order++) {
    Complex<C> k;
    RegionReport rr;
    const uint64_t s = 16 * seed + order;
    UT_CHECK(rooms.build(k, s, place));
    const bool ok = build_regions(k, rr) && rooms.regions_right(k, rooms.rows(k, s));
    UT_CHECK(ok);
    if (!ok) {
      fprintf(stderr, "  seed %llu, order %llu: %u errors, the first is %s\n", (unsigned long long)seed,
              (unsigned long long)order, rr.errors, rr.errors ? region_code_name(rr.issues[0].code) : "none");
      return;
    }
    touching += on_outer_shell(k);
  }
}

template <geom::CoordType C> void test_random(bool turned)
{
  uint32_t touching = 0;
  for (uint64_t seed = 0; seed < 24; seed++) {
    SplitMix64 r(1000 + seed);
    const bool solids = seed % 3 == 2;
    FinRooms rooms(seed & 1, solids);
    rooms.random_sheets(r, 12);
    if (solids) {
      rooms.random_solids(r, 5);
    }
    rooms.random_fronts(r);
    check_rooms<C>(rooms, turned ? FinPlace::turn(r) : FinPlace{}, seed, touching);
  }
  /* turned, a corner is hardly ever exactly on a fin */
  UT_CHECK(turned || touching > 100);
}

/* Faces come and go in an editor. The regions that the complex had before must make no difference: after every barrier
 * they are the ones of a new complex with the same faces, and undo and redo bring them back. */
template <geom::CoordType C> void test_edits()
{
  for (uint64_t seed = 0; seed < 6; seed++) {
    SplitMix64 r(2000 + seed);
    FinRooms rooms(true, seed & 1);
    rooms.random_sheets(r, 12);
    Complex<C> k;
    Journal<C> j;
    RegionReport rr;
    UT_CHECK(rooms.build(k, seed, FinPlace{}) && build_regions(k, rr));
    /* the sheets cross fins, which a validation would refuse */
    Editor<C> ed(k, &j, nullptr, {.validate = ValidateMode::None});
    std::vector<std::pair<PersistentId, std::vector<uint8_t>>> states = {{content_hash(k), rooms.live}};
    const auto right = [&] {
      Complex<C> fresh;
      RegionReport fr;
      if (!rooms.regions_right(k, rooms.rows(k, seed)) || !rooms.build(fresh, seed, FinPlace{}) || !build_regions(fresh, fr)) {
        return false;
      }
      const auto a = rooms.rows(k, seed), b = rooms.rows(fresh, seed);
      bool same = k.regions.live_count() == fresh.regions.live_count();
      for (size_t f = 0; f < a.size(); f++) {
        for (uint32_t s = 0; rooms.live[f] && s < 2; s++) {
          const uint32_t x = k.region(FaceRef(a[f]), s).i, y = fresh.region(FaceRef(b[f]), s).i;
          same = same && k.regions.template get<".id">()[x] == fresh.regions.template get<".id">()[y];
        }
      }
      return same;
    };
    /* the window's pane and the hut's partition go first: then the partitions are fins */
    std::vector<size_t> order;
    for (size_t f = 0; f < rooms.faces.size(); f++) {
      if (rooms.faces[f].kind == FinKind::Pane || rooms.faces[f].kind == FinKind::HutPartition) {
        order.push_back(f);
      }
    }
    for (int i = 0; i < 6; i++) {
      const size_t f = size_t(r.below(rooms.faces.size()));
      if (rooms.faces[f].kind != FinKind::Wall && std::find(order.begin(), order.end(), f) == order.end()) {
        order.push_back(f);
      }
    }
    for (size_t f : order) {
      EXPECT_EDIT(ed, ed.kill_face(FaceRef(rooms.rows(k, seed)[f])), EditCode::Ok);
      rooms.live[f] = 0;
      EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
      UT_CHECK(right());
      states.push_back({content_hash(k), rooms.live});
    }
    for (size_t i = states.size() - 1; i-- > 0;) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
      rooms.live = states[i].second;
      UT_CHECK(content_hash(k) == states[i].first && right());
    }
    for (size_t i = 1; i < states.size(); i++) {
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
      rooms.live = states[i].second;
      UT_CHECK(content_hash(k) == states[i].first && right());
    }
    /* a barrier straight after the undo of two edits, with regions that are out of date in another way */
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    rooms.live = states[states.size() - 2].second;
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    UT_CHECK(right());
  }
}

/* A room [0, 40]^3 whose wall x = 0 is cut at z = 20, and a fin in that plane that hangs on the cut. */
template <geom::CoordType C> void belted_room(test::GridBuilder<C> &g)
{
  g.face({{{0, 0, 0}, {0, 40, 0}, {40, 40, 0}, {40, 0, 0}}});
  g.face({{{0, 0, 40}, {40, 0, 40}, {40, 40, 40}, {0, 40, 40}}});
  g.face({{{0, 0, 0}, {40, 0, 0}, {40, 0, 40}, {0, 0, 40}, {0, 0, 20}}});
  g.face({{{0, 40, 0}, {0, 40, 20}, {0, 40, 40}, {40, 40, 40}, {40, 40, 0}}});
  g.face({{{0, 0, 0}, {0, 0, 20}, {0, 20, 20}, {0, 40, 20}, {0, 40, 0}}});
  g.face({{{0, 0, 20}, {0, 0, 40}, {0, 40, 40}, {0, 40, 20}, {0, 20, 20}}});
  g.face({{{40, 0, 0}, {40, 40, 0}, {40, 40, 40}, {40, 0, 40}}});
  g.face({{{0, 0, 20}, {30, 10, 20}, {30, 20, 20}, {30, 30, 20}, {0, 40, 20}, {0, 20, 20}}});
}

/* Regions of @p g, or the code of the only error. */
template <geom::CoordType C> RegionReport regions_of(const test::GridBuilder<C> &g)
{
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br));
  const bool built = build_regions(k, rr); /* on its own: it writes rr */
  UT_CHECK(built == rr.ok());
  if (rr.ok()) { /* here every sheet is in the innermost space: nothing else has a side in region 0 twice */
    k.faces.for_each_live([&](uint32_t f) {
      UT_CHECK(rr.outer_shells == 0 || k.region(FaceRef(f), 0) != k.region(FaceRef(f), 1) || k.region(FaceRef(f), 0).i == 1);
    });
  }
  return rr;
}

/* One sheet at a time, all of whose corners lie on the same thing, so the order of its corners doesn't matter. */
template <geom::CoordType C> void test_places()
{
  struct Case {
    std::vector<I3> sheet;
    bool touches;
  };
  const Case cases[] = {
      {{{5, 15, 20}, {20, 15, 20}, {10, 25, 20}}, false}, /* flat on the fin */
      {{{0, 0, 20}, {30, 20, 20}, {0, 40, 20}}, false},   /* only corners of the shell: the point inside it is on the fin */
      {{{0, 10, 20}, {0, 30, 20}, {20, 0, 10}}, true},    /* on the walls, twice where the fin hangs */
      {{{40, 10, 10}, {10, 40, 10}, {10, 10, 40}}, true}, /* on three walls */
  };
  for (const Case &c : cases) {
    test::GridBuilder<C> g;
    belted_room(g);
    g.face({c.sheet});
    const RegionReport rr = regions_of(g);
    UT_CHECK(rr.ok() ? !c.touches && rr.regions == 2 && rr.sheet_shells == 1
                     : c.touches && rr.errors == 1 && rr.count(RegionCode::TouchingShell) == 1);
  }
  /* a wall between two rooms has another shell on its other side: no fin */
  test::GridBuilder<C> two;
  two.box({0, 0, 0}, {40, 40, 40});
  two.box({40, 0, 0}, {80, 40, 40});
  two.face({{{40, 10, 10}, {40, 20, 10}, {40, 10, 20}}});
  const RegionReport rr = regions_of(two);
  UT_CHECK(rr.errors == 2 || rr.errors == 1);
  UT_CHECK(rr.count(RegionCode::TouchingShell) == rr.errors);
  /* without a solid there is no outer shell, whatever touches */
  test::GridBuilder<C> open;
  open.face({{{0, 0, 0}, {40, 0, 0}, {40, 40, 0}, {0, 40, 0}}});
  open.face({{{0, 0, 0}, {40, 0, 0}, {40, 0, 40}, {0, 0, 40}}});
  open.face({{{10, 10, 0}, {20, 10, 0}, {10, 20, 0}}});
  const RegionReport none = regions_of(open);
  UT_CHECK(none.ok() && none.regions == 1 && none.outer_shells == 0 && none.sheet_shells == 2);
}

/* A mesh that wasn't checked when it was made, with a sheet on a fin: edits elsewhere go through. */
template <geom::CoordType C> void test_edit_elsewhere()
{
  test::GridBuilder<C> g;
  belted_room(g);
  g.face({{{5, 15, 20}, {20, 15, 20}, {10, 25, 20}}});
  test::Fixture<C> x;
  BuildReport br;
  UT_CHECK(g.b.build(x.k, br));
  Editor<C> ed(x.k, &x.j, nullptr, {.validate = ValidateMode::Local});
  EXPECT_EDIT(ed, ed.split_edge(x.edge_between({40, 0, 0}, {40, 40, 0}), test::pt<C>({40, 20, 0})), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(!x.k.regions_dirty && x.k.regions.live_count() == 2);
}

} // namespace

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  test_places<geom::Lattice>();
  test_places<double>();
  test_places<float>();
  test_random<geom::Lattice>(false);
  test_random<double>(false);
  test_random<float>(false);
  test_random<double>(true);
  test_random<float>(true);
  test_edits<geom::Lattice>();
  test_edits<double>();
  test_edit_elsewhere<geom::Lattice>();
  test_edit_elsewhere<double>();
  UT_CHECK(litestl::alloc::getMemorySize() == baseline);
  return ut_test_end();
}
