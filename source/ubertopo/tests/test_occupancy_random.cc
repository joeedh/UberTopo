/* Occupancy through random edits, against a model (plan
 * 2026-12-19-region-occupancy): a grid of cells whose walls are killed, joined,
 * split, flipped and made again, with undo, redo, rollback, compact, values
 * stated and columns added at any time.
 *
 * The model knows which cells each region is made of and what each cell was
 * worth at the last rebuild. A region's value must be the one all its cells
 * had, and Unknown otherwise, but for the two limits the plan states: a part
 * that has no side left (or only new ones) can't vote, so its value may be
 * missed, and a region whose sides are all new is Unknown. */

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

#include "support/occupancy_fixture.h"
#include "support/splitmix64.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using geom::Lattice;
using test::O;

namespace {

struct Counts {
  uint64_t edits = 0, mixed_sides = 0, columns_while_dirty = 0, rebuilds = 0, regions = 0, known = 0;
  uint64_t missed = 0;  /* known, though a part that had no vote was otherwise */
  uint64_t no_vote = 0; /* Unknown for want of votes */
} counts;

using Key = std::pair<uint64_t, uint64_t>;

/* One side of a face: a cell that is there, and the cells whose value at the
 * last rebuild its vote stands for (none: a new face). Joined faces have more
 * than one. */
struct Side {
  int cell;
  std::set<int> votes;
};
using Sides = std::array<Side, 2>;

struct Model {
  std::map<Key, Sides> face;
  std::vector<std::pair<int, int>> open; /* cells with a wall killed between them */
  std::vector<int> value;                /* by cell, at the last rebuild */
  std::vector<int> part;                 /* by cell: the first cell of its region then */
};

template <geom::CoordType C> struct Run {
  test::Fixture<C> f;
  Complex<C> &k = f.k;
  Editor<C> ed{k, &f.j, nullptr, test::occupancy_options()};
  litestl::test::SplitMix64 r;
  Model m;
  std::vector<Model> history; /* by undo count */
  int cells = 0;              /* the outside is one more */

  explicit Run(uint64_t seed) : r(seed) {}

  Key key(FaceRef q) const
  {
    const auto i = k.face_id(q);
    return {i.lo, i.hi};
  }
  /* by cell: the first cell of the region it is in now */
  std::vector<int> parts() const
  {
    std::vector<int> p;
    for (int i = 0; i <= cells; i++) {
      p.push_back(i);
    }
    auto find = [&](int x) {
      while (p[size_t(x)] != x) {
        x = p[size_t(x)];
      }
      return x;
    };
    for (const auto &o : m.open) {
      const int a = find(o.first), b = find(o.second);
      p[size_t(std::max(a, b))] = std::min(a, b);
    }
    for (int i = 0; i <= cells; i++) {
      p[size_t(i)] = find(i);
    }
    return p;
  }
  /* after each undo step */
  void done()
  {
    history.resize(std::min<size_t>(history.size(), f.j.undo_count()));
    history.push_back(m);
    UT_CHECK(history.size() == f.j.undo_count() + 1);
    counts.edits++;
  }
  FaceRef pick_face()
  {
    std::vector<uint32_t> l;
    k.faces.for_each_live([&](uint32_t q) { l.push_back(q); });
    return FaceRef(l[r.below(l.size())]);
  }
  EdgeRef pick_edge()
  {
    std::vector<uint32_t> l;
    k.edges.for_each_live([&](uint32_t e) { l.push_back(e); });
    return EdgeRef(l[r.below(l.size())]);
  }

  void start(int nx, int ny)
  {
    test::GridBuilder<C> g;
    for (int64_t x = 0; x < nx; x++) {
      for (int64_t y = 0; y < ny; y++) {
        for (int64_t z = 0; z < ny; z++) {
          g.box({4 * x, 4 * y, 4 * z}, {4 * x + 4, 4 * y + 4, 4 * z + 4});
        }
      }
    }
    test::build_grid(f, g);
    /* a cell is what region it was at first, less one */
    cells = int(k.regions.live_count()) - 1;
    UT_CHECK(cells == nx * ny * ny);
    auto cell = [&](RegionRef q) { return q.i == 0 ? cells : int(q.i) - 1; };
    m.value.assign(size_t(cells) + 1, 0);
    for (int i = 0; i <= cells; i++) {
      m.part.push_back(i);
    }
    k.faces.for_each_live([&](uint32_t q) {
      const int a = cell(k.region(FaceRef(q), 0)), b = cell(k.region(FaceRef(q), 1));
      m.face[key(FaceRef(q))] = Sides{Side{a, {a}}, Side{b, {b}}};
    });
    history.push_back(m);
  }

  void add_column()
  {
    const uint32_t before = f.j.undo_count();
    const bool dirty = k.regions_dirty;
    EDIT_OK(ed, ed.template ensure_column<RegionOccupancy::column_type>(Grp::Regions, RegionOccupancy::name));
    if (f.j.undo_count() != before) {
      counts.columns_while_dirty += dirty;
      done();
    }
  }

  void state()
  {
    if (k.regions_dirty) {
      return;
    }
    add_column();
    const auto now = parts();
    std::map<uint32_t, int> region_part;
    k.faces.for_each_live([&](uint32_t q) {
      for (uint32_t s = 0; s < 2; s++) {
        region_part[k.region(FaceRef(q), s).i] = now[size_t(m.face[key(FaceRef(q))][s].cell)];
      }
    });
    std::vector<uint32_t> rows;
    std::vector<uint8_t> values;
    const uint64_t mostly = r.below(3); /* Solid, Empty, or anything */
    for (const auto &[region, part] : region_part) {
      if (region == 0) {
        continue;
      }
      const uint8_t v = uint8_t(mostly == 2 || r.below(10) == 0 ? r.below(3) : 1 + mostly);
      rows.push_back(region);
      values.push_back(v);
      for (int c = 0; c <= cells; c++) {
        if (now[size_t(c)] == part) {
          m.value[size_t(c)] = v;
        }
      }
    }
    if (!rows.empty()) {
      const int column = k.regions.group().index_of(RegionOccupancy::name);
      EDIT_OK(ed, ed.set_attr_bulk(Grp::Regions, uint32_t(column), rows, values));
      done();
    }
  }

  void rebuild()
  {
    EDIT_OK(ed, ed.rebuild_regions());
    counts.rebuilds++;
    const auto now = parts();
    std::map<int, uint32_t> region; /* by part */
    std::map<int, std::set<int>> voted; /* by part: the old parts that a side votes for */
    k.faces.for_each_live([&](uint32_t q) {
      const Sides &sides = m.face[key(FaceRef(q))];
      for (uint32_t s = 0; s < 2; s++) {
        const int p = now[size_t(sides[s].cell)];
        const uint32_t g = k.region(FaceRef(q), s).i;
        UT_CHECK(region.emplace(p, g).first->second == g); /* the model has the regions right */
        for (int c : sides[s].votes) {
          voted[p].insert(m.part[size_t(c)]);
        }
      }
    });
    Model n = m;
    for (int p = 0; p <= cells; p++) {
      if (now[size_t(p)] != p) {
        continue;
      }
      std::set<int> values;
      for (int c = 0; c <= cells; c++) {
        if (now[size_t(c)] == p) {
          values.insert(m.value[size_t(c)]);
        }
      }
      const int want = values.size() == 1 ? *values.begin() : 0;
      const bool outside = now[size_t(cells)] == p;
      int got = want;
      if (const auto it = region.find(p); it != region.end()) {
        UT_CHECK(outside == (it->second == 0));
        got = outside ? 0 : int(occupancy(k, RegionRef(it->second)));
        if (outside) {
          UT_CHECK(!occupancy_column(k) || (*occupancy_column(k))[0] == 0);
        }
        else if (occupancy_column(k)) {
          counts.regions++;
          counts.known += got != 0;
          if (got != want && got == 0) {
            UT_CHECK(voted[p].empty());
            counts.no_vote++;
          }
          else if (got != want) {
            for (int c = 0; c <= cells; c++) {
              UT_CHECK(now[size_t(c)] != p || m.value[size_t(c)] == got || !voted[p].count(m.part[size_t(c)]));
            }
            counts.missed++;
          }
        }
      }
      for (int c = 0; c <= cells; c++) {
        if (now[size_t(c)] == p) {
          n.value[size_t(c)] = got;
          n.part[size_t(c)] = p;
        }
      }
    }
    m = n;
    for (auto &[id, sides] : m.face) {
      for (Side &s : sides) {
        s.votes = {s.cell};
      }
    }
    done();
  }

  void kill()
  {
    FaceRef q = pick_face();
    for (int i = 0; i < 40; i++) { /* mostly inner walls */
      const Sides &s = m.face[key(q)];
      if ((s[0].cell != cells && s[1].cell != cells) || r.below(30) == 0) {
        break;
      }
      q = pick_face();
    }
    const Key id = key(q);
    if (ed.kill_face(q) == EditCode::Ok) {
      m.open.push_back({m.face[id][0].cell, m.face[id][1].cell});
      m.face.erase(id);
      done();
    }
  }
  void join()
  {
    const EdgeRef e = pick_edge();
    std::vector<FaceRef> fs;
    k.for_each_radial(e, [&](CoedgeRef c) { fs.push_back(k.face_of(c)); });
    if (fs.size() != 2 || fs[0] == fs[1]) {
      return;
    }
    const Key a = key(fs[0]), b = key(fs[1]);
    Sides s = m.face[a];
    const Sides other = m.face[b];
    FaceRef survivor;
    if ((r.below(3) ? ed.join_faces(e, &survivor) : ed.unimprint(e, &survivor)) != EditCode::Ok) {
      return;
    }
    m.face.erase(a);
    m.face.erase(b);
    for (size_t i = 0; i < 2; i++) {
      s[i].votes.insert(other[i].votes.begin(), other[i].votes.end());
      std::set<int> values;
      for (int c : s[i].votes) {
        values.insert(m.value[size_t(c)]);
      }
      counts.mixed_sides += values.size() > 1;
    }
    m.face[key(survivor)] = s;
    done();
  }
  void split()
  {
    const FaceRef q = pick_face();
    const auto vs = test::face_verts(k, q);
    const Key id = key(q);
    const Sides s = m.face[id];
    FaceRef other;
    /* two statements: arguments are evaluated in an order the compiler picks */
    const VertRef a = vs[r.below(vs.size())];
    const VertRef b = vs[r.below(vs.size())];
    EDIT_OK(ed, ed.begin("split"));
    if (ed.split_face(q, a, b, &other) != EditCode::Ok || !split_valid(q, other)) {
      EDIT_OK(ed, ed.rollback());
      return;
    }
    EDIT_OK(ed, ed.commit());
    m.face.erase(id);
    m.face[key(q)] = m.face[key(other)] = s;
    done();
  }
  /* The editor doesn't validate here, and split_face leaves a chord that
   * touches the face's loop or leaves the face to validation (plan P3 §3.4),
   * so the children of a random split are checked. */
  bool split_valid(FaceRef a, FaceRef b) const
  {
    ValidateFilter flt;
    for (const FaceRef q : {a, b}) {
      flt.faces.append(q.i);
      k.for_each_loop(q, [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef c) {
          flt.edges.append(k.edge_of(c).i);
          flt.verts.append(k.start_vert(c).i);
        });
      });
    }
    for (auto *v : {&flt.faces, &flt.edges, &flt.verts}) {
      std::sort(v->begin(), v->end());
      v->resize(int64_t(std::unique(v->begin(), v->end()) - v->begin()));
    }
    return validate_local(k, flt).ok();
  }
  void flip()
  {
    const FaceRef q = pick_face();
    if (ed.flip_face(q) == EditCode::Ok) {
      Sides &s = m.face[key(q)];
      std::swap(s[0], s[1]);
      done();
    }
  }
  void remake()
  {
    const FaceRef q = pick_face();
    if (k.next_loop(k.first_loop(q))) {
      return;
    }
    const auto vs = test::face_verts(k, q);
    const Key id = key(q);
    Sides s = m.face[id];
    if (ed.kill_face(q) != EditCode::Ok) {
      return;
    }
    m.face.erase(id);
    m.open.push_back({s[0].cell, s[1].cell});
    done();
    FaceRef made;
    if (test::make_quad(ed, vs, &made) == EditCode::Ok) {
      m.open.pop_back();
      s[0].votes.clear();
      s[1].votes.clear();
      m.face[key(made)] = s;
      done();
    }
  }
  void compact()
  {
    const uint32_t before = f.j.undo_count();
    EDIT_OK(ed, ed.compact());
    if (f.j.undo_count() != before) {
      done();
    }
  }
  void undo_some()
  {
    const uint64_t n = r.below(6);
    uint64_t undone = 0;
    while (undone < n && ed.undo() == EditCode::Ok) {
      undone++;
    }
    if (r.below(2)) {
      while (undone > 0 && ed.redo() == EditCode::Ok) {
        undone--;
      }
    }
    m = history[f.j.undo_count()];
  }
  void roll_back()
  {
    const auto h = content_hash(k);
    EDIT_OK(ed, ed.begin("rolled back"));
    (void)ed.kill_face(pick_face());
    (void)ed.flip_face(pick_face());
    for (int i = 0; i < 6; i++) {
      (void)ed.join_faces(pick_edge());
    }
    EDIT_OK(ed, ed.rollback());
    UT_CHECK(content_hash(k) == h);
  }

  void step(uint64_t w)
  {
    if (w < 14) {
      kill();
    }
    else if (w < 50) {
      join();
    }
    else if (w < 62) {
      split();
    }
    else if (w < 72) {
      flip();
    }
    else if (w < 76) {
      remake();
    }
    else if (w < 80) {
      compact();
    }
    else if (w < 88) {
      undo_some();
    }
    else if (w < 90) {
      roll_back();
    }
    else if (w < 92) {
      add_column();
    }
    else if (w < 96) {
      rebuild();
    }
    else {
      state();
    }
  }
  /* @p joins: mostly joins, so that a cell loses all its sides */
  void run(int nx, int ny, int steps, bool stated_first, bool joins)
  {
    start(nx, ny);
    const auto h0 = content_hash(k);
    if (stated_first) {
      state();
    }
    for (int t = 0; t < steps && k.faces.live_count() > 8; t++) {
      uint64_t w = r.below(100);
      if (joins) {
        w = w < 3 ? 0 : w < 10 ? 65 : w < 12 ? 84 : w < 14 ? 78 : 20;
      }
      step(w);
    }
    rebuild();
    UT_CHECK(f.valid());
    test::undo_redo_all(f, ed, h0);
  }
};

} // namespace

/* test_occupancy_random [runs]: of the runs with one edit between checks, 400 or as many as given (1500 take a minute) */
int main(int argc, char **argv)
{
  const uint64_t many = argc > 1 ? uint64_t(atoi(argv[1])) : 400;
  for (uint64_t s = 1; s <= 30; s++) {
    Run<double>(s).run(3, 3, 250, s % 2 == 0, false);
  }
  for (uint64_t s = 1; s <= 10; s++) {
    Run<Lattice>(1000 + s).run(3, 3, 250, s % 2 == 0, false);
    Run<float>(2000 + s).run(3, 3, 250, s % 2 == 0, false);
  }
  for (uint64_t s = 1; s <= many; s++) {
    const bool joins = s % 2 != 0;
    Run<double>(5000 + s).run(4, 1, joins ? 200 : 80, s % 4 != 0, joins);
  }
  const auto u = [](uint64_t x) { return (unsigned long long)x; };
  printf("%llu edits, %llu rebuilds, %llu sides with two values, %llu columns added while dirty\n", u(counts.edits),
         u(counts.rebuilds), u(counts.mixed_sides), u(counts.columns_while_dirty));
  printf("%llu bounded regions, %llu known; %llu missed a part without a vote, %llu had no vote\n", u(counts.regions),
         u(counts.known), u(counts.missed), u(counts.no_vote));
  /* the runs reach what they are for */
  UT_CHECK(counts.mixed_sides > 100 && counts.columns_while_dirty > 10);
  UT_CHECK(counts.regions > 1000 && counts.known > 300 && counts.known < counts.regions);
  return ut_test_end();
}
