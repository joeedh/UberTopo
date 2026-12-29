/* Random edits of marked and unmarked sheets that cross (plan 2026-12-28-crossing-sheets, stage 2). After each edit the
 * mesh is valid by the rule; a refused one leaves everything as it was; and rebuild_regions is refused exactly if the
 * mesh isn't valid with regions built afresh, with the same pairs of faces. */

#include "ubertopo/ops/add_face.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/triangulate.h"
#include "ubertopo/topo/edit/report_element.h"
#include "ubertopo/topo/io.h"

#include "support/crossing_sheets.h"
#include "ut_test.h"

#include <set>
#include <string>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Before;
using test::CrossingSheets;
using test::I3;
using test::pid;
using test::pt;

namespace {

using K = Complex<double>;
using IdPairs = std::set<std::pair<ident::PersistentId, ident::PersistentId>>;

struct Random {
  uint64_t state;
  int operator()(int below)
  {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return int((state >> 33) % uint64_t(below));
  }
};

bool check(bool ok)
{
  UT_CHECK(ok);
  return ok;
}

IdPairs crossings(const K &k, const ValidationReport &rep)
{
  IdPairs out;
  for (const ValidationIssue &i : rep.issues) {
    if (i.code == ValidateCode::FaceIntersection) {
      const ident::PersistentId a = k.face_id(FaceRef(i.index)), b = k.face_id(FaceRef(i.other_face));
      out.insert(a < b ? std::pair(a, b) : std::pair(b, a));
    }
  }
  return out;
}

/** What rebuild_regions should do, found with a copy of the mesh and a build from nothing. */
struct Fresh {
  bool regions = false;
  IdPairs pairs;

  explicit Fresh(const K &k)
  {
    litestl::io::ByteWriter w;
    topo::write(k, w);
    litestl::io::ByteReader r(w.bytes.data(), size_t(w.bytes.size()));
    K copy;
    UT_CHECK(topo::read(copy, r));
    RegionReport rr;
    regions = build_regions(copy, rr);
    pairs = crossings(copy, validate(copy, ValidateLevel::Global));
  }
};

struct Counts {
  int edits = 0, refused = 0, rebuilt = 0, enclosing = 0, no_regions = 0, crossed = 0;
};

struct Run {
  CrossingSheets<double> s;
  Random &rnd;
  Counts &n;
  std::set<ident::PersistentId> not_marked; /* made by addFace */
  int step = 0;

  Run(Random &r, Counts &c) : s(int64_t(r(1000))), rnd(r), n(c) {}

  FaceRef any_face()
  {
    const std::vector<FaceRef> all = s.every_face();
    return all[size_t(rnd(int(all.size())))];
  }
  VertRef any_vertex()
  {
    std::vector<VertRef> all;
    s.k.verts.for_each_live([&](uint32_t v) { all.push_back(VertRef(v)); });
    return all[size_t(rnd(int(all.size())))];
  }
  /** Closed boxes, open ones and quads, in a space of 24 units; crossings only where the marks allow them. */
  bool make()
  {
    for (int part = 0; part < 4; part++) {
      const I3 lo = {rnd(12), rnd(12), rnd(12)};
      const I3 hi = {lo[0] + 4 + rnd(8), lo[1] + 4 + rnd(8), lo[2] + 4 + rnd(8)};
      s.box(part, lo, hi, true, rnd(6));
    }
    const int64_t x = 40;
    s.box(9, {x, 0, 0}, {x + 8, 8, 8}, rnd(2) == 0);
    return s.build() && validate(s.k, ValidateLevel::Global).ok();
  }

  EditCode edit(Editor<double> &ed)
  {
    const ident::PersistentId root = pid(uint64_t(++step), 31);
    switch (rnd(9)) {
      case 0:
      case 1: { /* one corner */
        const VertRef v[1] = {any_vertex()};
        const geom::Point<double> to[1] = {s.k.pos(v[0]) + pt<double>({rnd(7) - 3, rnd(7) - 3, rnd(7) - 3})};
        ops::TriangulateResult out;
        return ops::set_positions_split<double>(ed, v, to, out);
      }
      case 2: { /* a face's corners together */
        std::vector<VertRef> vs;
        std::vector<geom::Point<double>> to;
        const geom::Point<double> by = pt<double>({rnd(9) - 4, rnd(9) - 4, rnd(9) - 4});
        s.k.for_each_coedge(s.k.first_loop(any_face()), [&](CoedgeRef c) {
          vs.push_back(s.k.start_vert(c));
          to.push_back(s.k.pos(vs.back()) + by);
        });
        ops::TriangulateResult out;
        return ops::set_positions_split<double>(ed, vs, to, out);
      }
      case 3:
        return s.k.faces.live_count() > 12 ? ed.kill_face(any_face()) : EditCode::Ok;
      case 4: { /* close an open box, if there is one with a rim of straight open edges */
        std::vector<VertRef> rim = open_rim();
        if (rim.size() < 3) {
          return EditCode::Ok;
        }
        const uint32_t size[1] = {uint32_t(rim.size())};
        ops::AddFaceResult out;
        const EditCode c = ops::add_face<double>(ed, rim, size, "f" + std::to_string(step), out);
        if (c == EditCode::Ok && rnd(3) > 0) {
          FaceRef made[1];
          s.k.faces.for_each_live([&](uint32_t f) { made[0] = s.k.face_id(FaceRef(f)) == out.face ? FaceRef(f) : made[0]; });
          UT_CHECK(!s.marked(made[0]));
          return ed.set_may_cross(made, true);
        }
        return c;
      }
      case 5: {
        const FaceRef f[2] = {any_face(), any_face()};
        return ed.set_may_cross(f, rnd(3) > 0);
      }
      case 6: {
        const FaceRef f[1] = {any_face()};
        ops::ExtrudeResult out;
        const geom::Point<double> by = pt<double>({rnd(9) - 4, rnd(9) - 4, rnd(9) - 4});
        return ops::extrude<double>(ed, f, geom::to_double3<double>(by), root, out);
      }
      case 7: {
        const FaceRef f[1] = {any_face()};
        ops::TriangulateResult out;
        return ops::triangulate<double>(ed, f, out);
      }
      default:
        return s.j.undo_count() > 0 && rnd(2) ? ed.undo() : s.j.redo_count() > 0 ? ed.redo() : EditCode::Ok;
    }
  }
  int uses(EdgeRef e) const
  {
    int out = 0;
    s.k.for_each_radial(e, [&](CoedgeRef) { out++; });
    return out;
  }
  /** A closed walk along edges with one face, or nothing. */
  std::vector<VertRef> open_rim()
  {
    std::vector<std::array<VertRef, 2>> open;
    s.k.edges.for_each_live([&](uint32_t e) {
      if (uses(EdgeRef(e)) == 1) {
        open.push_back(s.k.edge_verts(EdgeRef(e)));
      }
    });
    std::vector<VertRef> rim;
    if (open.empty()) {
      return rim;
    }
    size_t e = size_t(rnd(int(open.size())));
    rim.push_back(open[e][0]);
    VertRef at = open[e][1];
    while (at != rim[0] && rim.size() < 12) {
      rim.push_back(at);
      size_t next = open.size();
      for (size_t i = 0; i < open.size(); i++) {
        if (i != e && (open[i][0] == at || open[i][1] == at)) {
          next = i;
        }
      }
      if (next == open.size()) {
        return {};
      }
      e = next;
      at = open[e][0] == at ? open[e][1] : open[e][0];
    }
    return at == rim[0] ? rim : std::vector<VertRef>();
  }

  bool rebuild(Editor<double> &ed)
  {
    const Fresh want(s.k);
    const Before<double> before(s.k, s.j);
    const EditCode c = ed.rebuild_regions();
    if (!want.regions) {
      n.no_regions++;
      return check(c == EditCode::RegionsFailed && Before<double>(s.k, s.j) == before);
    }
    if (want.pairs.empty()) {
      n.rebuilt++;
      return check(c == EditCode::Ok);
    }
    n.enclosing++;
    const EditReport &rep = ed.report();
    const CrossedFaces named = crossed_faces(s.k, rep);
    bool ok = c == EditCode::Invalid && crossings(s.k, rep.validation) == want.pairs && Before<double>(s.k, s.j) == before;
    ok = ok && named.note.now_solid && named.id != ident::kNoId && named.other != ident::kNoId;
    return check(ok);
  }

  void go(ValidateMode mode)
  {
    Editor<double> ed(s.k, &s.j);
    ed.options().validate = mode;
    for (int i = 0; i < 60; i++) {
      const Before<double> before(s.k, s.j);
      const EditCode c = edit(ed);
      n.edits++;
      if (c != EditCode::Ok) {
        n.refused++;
        if (!check(content_hash(s.k) == before.content && s.j.undo_count() == before.undo)) {
          return;
        }
      }
      const ValidationReport rep = validate(s.k, ValidateLevel::Global);
      if (!check(crossings(s.k, rep).empty())) {
        fprintf(stderr, "  edit %d\n", i);
        return;
      }
      n.crossed += validate(s.k, ValidateLevel::Global, CrossingRule::Never).total > rep.total;
      if (rnd(4) == 0 && !rebuild(ed)) {
        return;
      }
    }
  }
};

} // namespace

int main()
{
  topo::register_column_types();
  Random rnd{20261228};
  Counts n;
  int made = 0;
  for (int i = 0; i < 400 && made < 20; i++) {
    Run r(rnd, n);
    if (r.make()) {
      made++;
      r.go(i % 3 == 0 ? ValidateMode::Full : i % 3 == 1 ? ValidateMode::Local : ValidateMode::OnCommit);
    }
  }
  printf("%d meshes, %d edits, %d refused, %d left a crossing; rebuilds: %d good, %d enclose a solid, %d without regions\n",
         made, n.edits, n.refused, n.crossed, n.rebuilt, n.enclosing, n.no_regions);
  UT_CHECK(made == 20 && n.crossed > 100 && n.rebuilt > 100 && n.enclosing > 5);
  return ut_test_end();
}
