/* ops/extrude (forgedcc's script geometry plan, stage 6): one face and two
 * adjacent faces moved and joined by side quads; every face of a box along its
 * own axis, all exactly planar; a sloped face that rounding bends, refused
 * unless projectable; an offset along a wall's own edges, refused before any
 * change; ids from the inputs, and one seed on two touching faces colliding.
 * Each result valid at the Global level; undo gives the hash back. No coredcc. */

#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/primitives.h"

#include "support/ops_fixture.h"

#include "litestl/attr/column.h"

#include <cmath>
#include <vector>

using namespace ubertopo;
using ident::PersistentId;
using ops_test::Made;
using topo::EditCode;
using topo::FaceRef;
using d3 = litestl::math::double3;

namespace {

ops::ExtrudeResult run(Made &m, topo::Editor<double> &ed, std::vector<FaceRef> faces, d3 offset, std::string_view seed = {},
                       EditCode want = EditCode::Ok)
{
  std::vector<PersistentId> ids;
  for (const FaceRef f : faces) {
    const bool live = f.i < m.k.faces.capacity() && m.k.faces.live(f.i); /* a dead face is one of the refusals */
    ids.push_back(live ? m.k.face_id(f) : ident::kNoId);
  }
  ops::ExtrudeResult r;
  const EditCode c = ops::extrude<double>(ed, {faces.data(), faces.size()}, offset,
                                          ops::extrude_root(seed, {ids.data(), ids.size()}), r);
  if (c != want) {
    fprintf(stderr, "  -> extrude gave %s (%s), not %s\n", topo::edit_code_name(c),
            r.issue.detail ? r.issue.detail : (ed.report().detail ? ed.report().detail : ""), topo::edit_code_name(want));
  }
  UT_CHECK(c == want);
  return r;
}

bool all_planar(const topo::Complex<double> &k)
{
  bool ok = true;
  k.faces.for_each_live([&](uint32_t f) { ok = ok && k.face_proj_axis(FaceRef(f)) < 0; });
  return ok;
}

/* every corner of face @p f has coordinate @p axis equal to @p at */
bool on(const topo::Complex<double> &k, FaceRef f, int axis, double at)
{
  bool all = bool(f);
  k.for_each_loop(f, [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](topo::CoedgeRef c) { all = all && k.pos(k.start_vert(c))[axis] == at; });
  });
  return all;
}

/* ---- the top of a box, up: 4 copies, 4 sides; its id and weight kept; undo and redo ---- */
void test_one_face()
{
  Made m(ops::box_arrays(2, 2, 2), "box");
  auto *weight = m.k.faces.group().template ensure<litestl::attr::Column<float>>("weight", 0.0f);
  const FaceRef top = m.face_on(2, 2);
  const PersistentId top_id = m.k.face_id(top);
  weight->set(top.i, 0.75f);
  topo::Editor<double> ed(m.k, &m.j);
  const PersistentId h0 = content_hash(m.k);
  const ops::ExtrudeResult r = run(m, ed, {top}, {0, 0, 1});
  UT_CHECK(r.vert_ids.size() == 4 && r.vert_sources.size() == 4 && r.side_ids.size() == 4 && r.side_edges.size() == 4);
  UT_CHECK(m.valid(ed) && all_planar(m.k));
  UT_CHECK(m.live(topo::Grp::Verts) == 12 && m.live(topo::Grp::Edges) == 20 && m.live(topo::Grp::Faces) == 10);
  const FaceRef moved = m.face(top_id);
  UT_CHECK(on(m.k, moved, 2, 3));
  const auto *w = m.k.faces.group().template find<litestl::attr::Column<float>>("weight");
  UT_CHECK(w && w->get(moved.i) == 0.75f);
  for (size_t i = 0; i < r.vert_ids.size(); i++) {
    UT_CHECK(ed.find_id(topo::Grp::Verts, r.vert_ids[i]).count == 1);
    UT_CHECK(ed.find_id(topo::Grp::Verts, r.vert_sources[i]).count == 1); /* the old corners stay with the sides */
  }
  for (const PersistentId s : r.side_ids) {
    UT_CHECK(ed.find_id(topo::Grp::Faces, s).count == 1);
  }
  const PersistentId h1 = content_hash(m.k);
  UT_CHECK(h1 != h0);
  /* the extrude, then the regions' rebuild, each a transaction */
  const uint32_t steps = m.j.undo_count();
  UT_CHECK(steps >= 1);
  for (uint32_t i = 0; i < steps; i++) {
    UT_CHECK(ed.undo() == EditCode::Ok);
  }
  UT_CHECK(content_hash(m.k) == h0);
  for (uint32_t i = 0; i < steps; i++) {
    UT_CHECK(ed.redo() == EditCode::Ok);
  }
  UT_CHECK(content_hash(m.k) == h1);
}

/* ---- the top and the +x side together, by (1, 0, 1): one region, 6 copies, 6 sides ---- */
void test_two_faces()
{
  Made m(ops::box_arrays(2, 2, 2), "box");
  const FaceRef top = m.face_on(2, 2), side = m.face_on(0, 2);
  topo::Editor<double> ed(m.k, &m.j);
  const ops::ExtrudeResult r = run(m, ed, {top, side}, {1, 0, 1});
  UT_CHECK(r.vert_ids.size() == 6 && r.side_ids.size() == 6);
  UT_CHECK(m.valid(ed) && all_planar(m.k));
  UT_CHECK(m.live(topo::Grp::Verts) == 14 && m.live(topo::Grp::Faces) == 12);
}

/* ---- each face of a box along its own axis: every face exactly planar ---- */
void test_each_axis()
{
  for (int axis = 0; axis < 3; axis++) {
    for (const double at : {0.0, 2.0}) {
      Made m(ops::box_arrays(2, 2, 2), "box");
      topo::Editor<double> ed(m.k, &m.j);
      d3 offset = {0, 0, 0};
      offset[axis] = at == 0 ? -1.5 : 1.5;
      const FaceRef f = m.face_on(axis, at);
      const PersistentId id = m.k.face_id(f);
      run(m, ed, {f}, offset);
      UT_CHECK(m.valid(ed) && all_planar(m.k));
      UT_CHECK(on(m.k, m.face(id), axis, at == 0 ? -1.5 : 3.5));
    }
  }
}

/* A unit box whose top is exactly planar, with z = 1, 1 + 3u, 1 + 10u, 1 + 7u at
 * its corners (u = 2^-52); plus one, each rounds half to even, and the top
 * bends: 4u + 8u isn't 10u. */
ops::MeshArrays sloped()
{
  ops::MeshArrays a = ops::box_arrays(1, 1, 1);
  const double u = std::ldexp(1.0, -52);
  const double top[4] = {1, 1 + 3 * u, 1 + 7 * u, 1 + 10 * u}; /* corners 4, 5, 6, 7 */
  for (int i = 0; i < 4; i++) {
    a.positions[3 * (4 + i) + 2] = top[i];
  }
  return a;
}

/* the face whose corners are all at z >= 1 */
FaceRef sloped_top(Made &m)
{
  FaceRef t;
  m.k.faces.for_each_live([&](uint32_t f) {
    bool high = true;
    m.k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      m.k.for_each_coedge(l, [&](topo::CoedgeRef c) { high = high && m.k.pos(m.k.start_vert(c))[2] >= 1; });
    });
    if (high) {
      t = FaceRef(f);
    }
  });
  return t;
}

/* ---- a sloped top up by (0, 0, 1): refused, naming it, unless projectable ---- */
void test_sloped()
{
  {
    Made m(sloped(), "sloped");
    UT_CHECK(m.ok);
    const FaceRef t = sloped_top(m);
    UT_CHECK(bool(t));
    topo::Editor<double> ed(m.k, &m.j);
    const PersistentId h0 = content_hash(m.k);
    const ops::ExtrudeResult r = run(m, ed, {t}, {0, 0, 1}, {}, EditCode::NonPlanarFace);
    UT_CHECK(r.issue.kind == ident::ElemKind::Face && r.issue.id == m.k.face_id(t));
    UT_CHECK(content_hash(m.k) == h0 && ed.top_id() == 0);
  }
  {
    Made m(sloped(), "sloped", true);
    UT_CHECK(m.ok && m.k.allows_projectable() && all_planar(m.k));
    const FaceRef t = sloped_top(m);
    const PersistentId id = m.k.face_id(t);
    topo::Editor<double> ed(m.k, &m.j);
    run(m, ed, {t}, {0, 0, 1});
    UT_CHECK(m.valid(ed));
    UT_CHECK(m.k.face_proj_axis(m.face(id)) >= 0); /* the moved top is a projected face now */
  }
}

/* ---- refused before any change ---- */
void test_refusals()
{
  Made m(ops::box_arrays(2, 2, 2), "box");
  topo::Editor<double> ed(m.k, &m.j);
  const PersistentId h0 = content_hash(m.k);
  const FaceRef side = m.face_on(0, 2), top = m.face_on(2, 2);
  /* a wall along its own height: its vertical edges would make sides of no area */
  ops::ExtrudeResult r = run(m, ed, {side}, {0, 0, 1}, {}, EditCode::BadArgument);
  UT_CHECK(r.issue.kind == ident::ElemKind::Edge && ed.find_id(topo::Grp::Edges, r.issue.id).count == 1);
  UT_CHECK(std::string(r.issue.detail).find("parallel") != std::string::npos);
  r = run(m, ed, {}, {0, 0, 1}, {}, EditCode::BadArgument);
  r = run(m, ed, {top}, {0, 0, 0}, {}, EditCode::BadArgument);
  r = run(m, ed, {top}, {0, 0, std::nan("")}, {}, EditCode::BadArgument);
  /* a finite offset that takes a corner past what the predicates take */
  r = run(m, ed, {top}, {0, 0, 1e61}, {}, EditCode::BadCoordinate);
  UT_CHECK(r.issue.kind == ident::ElemKind::Vertex && ed.find_id(topo::Grp::Verts, r.issue.id).count == 1);
  r = run(m, ed, {top, top}, {0, 0, 1}, {}, EditCode::BadArgument);
  UT_CHECK(std::string(r.issue.detail) == "a face is given twice");
  r = run(m, ed, {FaceRef(999)}, {0, 0, 1}, {}, EditCode::DeadElement);
  UT_CHECK(content_hash(m.k) == h0 && ed.top_id() == 0);
}

/* ---- ids: the same face twice, fine; one seed on two touching faces, DuplicateId ---- */
void test_ids()
{
  {
    Made m(ops::box_arrays(2, 2, 2), "box");
    topo::Editor<double> ed(m.k, &m.j);
    const PersistentId top = m.k.face_id(m.face_on(2, 2));
    const ops::ExtrudeResult a = run(m, ed, {m.face(top)}, {0, 0, 1});
    const ops::ExtrudeResult b = run(m, ed, {m.face(top)}, {0, 0, 1});
    UT_CHECK(a.vert_ids[0] != b.vert_ids[0]);
    UT_CHECK(m.valid(ed));
  }
  {
    Made m(ops::box_arrays(2, 2, 2), "box");
    topo::Editor<double> ed(m.k, &m.j);
    const PersistentId top = m.k.face_id(m.face_on(2, 2)), side = m.k.face_id(m.face_on(0, 2));
    run(m, ed, {m.face(top)}, {0, 0, 1}, "s");
    const PersistentId h = content_hash(m.k);
    const ops::ExtrudeResult r = run(m, ed, {m.face(side)}, {1, 0, 0}, "s", EditCode::DuplicateId);
    UT_CHECK(r.issue.kind == ident::ElemKind::Face && r.issue.id == side);
    UT_CHECK(content_hash(m.k) == h);
    /* with the default seed the inputs' ids keep them apart */
    run(m, ed, {m.face(side)}, {1, 0, 0});
  }
}

} // namespace

int main()
{
  test_one_face();
  test_two_faces();
  test_each_axis();
  test_sloped();
  test_refusals();
  test_ids();
  return ut_test_end();
}
