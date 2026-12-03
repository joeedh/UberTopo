/* Heightfield faces (plan P4c W2e, §5.2, §5.3, §5.6, §5.7): the terrain
 * sheet (support/terrain_sheet.h) is valid, then one corruption per code,
 * each restored before the next:
 *  - PcurveKind: a stored pcurve on an implicit kind;
 *  - HeightfieldFace: a surface whose grid misses a vertex;
 *  - SurfaceOrientation: Reversed on a face whose normal points up;
 *  - SurfaceGap and CurveEndpoint: a vertex moved off the surface;
 *  - SurfaceGap on a straight edge (the chord leaves the surface), cleared
 *    by an .e.tol that covers the gap: the certified pass on an implicit
 *    chord;
 *  - a drape3 on a raised copy of the field: CurveEndpoint and SurfaceGap,
 *    both cleared by an .e.tol of twice the offset: the certified pass on an
 *    implicit curved pcurve;
 * then the editor: set_face_surface's implicit-pcurve rule, a vertex move
 * refused by Local validation with SurfaceGap and CurveEndpoint (E3), and
 * split_face refused (E4). */

#include <cmath>
#include <cstdio>
#include <vector>

#include "support/terrain_sheet.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/topo/face_tess.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using litestl::attr::PoolRef;
using test::TerrainSheet;

namespace {

/* exactly the codes in @p want are reported (each at least once) */
bool exactly(const Complex<double> &k, std::initializer_list<ValidateCode> want)
{
  const ValidationReport r = validate(k, ValidateLevel::Global);
  bool ok = r.issues.size() > 0;
  for (const ValidationIssue &i : r.issues) {
    bool listed = false;
    for (ValidateCode w : want) {
      listed = listed || i.code == w;
    }
    ok = ok && listed;
  }
  for (ValidateCode w : want) {
    ok = ok && r.count(w) > 0;
  }
  if (!ok) {
    fprintf(stderr, "wanted exactly:");
    for (ValidateCode w : want) {
      fprintf(stderr, " %s", validate_code_name(w));
    }
    fprintf(stderr, "; got:\n");
    r.print(stderr);
  }
  return ok;
}

void test_codes()
{
  TerrainSheet ts;
  UT_CHECK(build_terrain(ts));
  Complex<double> &k = ts.k();
  UT_CHECK(ts.fx.valid());
  auto &surf = k.faces.template get<".f.surface">();
  auto &pc = k.coedges.template get<".c.pcurve">();
  auto &flags = k.faces.template get<".f.flags">();
  auto &curve = k.edges.template get<".e.curve">();
  auto &range = k.edges.template get<".e.range">();
  auto &etol = k.edges.template get<".e.tol">();
  const FaceRef f = ts.f[1][2];
  const VertRef a = ts.v[2][2], b = ts.v[2][3]; /* an interior vertex and its neighbour north */
  const EdgeRef e = ts.edge(a, b);
  UT_CHECK(bool(e));

  /* PcurveKind: a stored pcurve on a heightfield face */
  {
    curves::Segment2 sg;
    UT_CHECK(curves::Segment2::make(0, 0, 1, 1, sg) == nullptr);
    const PoolRef r = k.geom.intern<curves::Segment2Pool>(curves::pool_id(curves::segment2_kind()), std::move(sg));
    CoedgeRef c;
    k.for_each_radial(e, [&](CoedgeRef x) { c = x; });
    pc.set(c.i, r);
    UT_CHECK(exactly(k, {ValidateCode::PcurveKind}));
    pc.set(c.i, PoolRef{});
    UT_CHECK(ts.fx.valid());
  }

  /* HeightfieldFace: a field of 3 x 3 blocks' worth of samples misses the
   * face's far corner */
  {
    const PoolRef small = ts.intern_field(0, 3 * TerrainSheet::kCells + 1);
    const FaceRef far = ts.f[3][3];
    surf.set(far.i, small);
    UT_CHECK(exactly(k, {ValidateCode::HeightfieldFace}));
    surf.set(far.i, ts.field);
    UT_CHECK(ts.fx.valid());
  }

  /* SurfaceOrientation: the normal points up, so Reversed is wrong */
  {
    const uint8_t fl = flags[f.i];
    flags.set(f.i, uint8_t(fl | face_flags::Reversed));
    UT_CHECK(exactly(k, {ValidateCode::SurfaceOrientation}));
    flags.set(f.i, fl);
    UT_CHECK(ts.fx.valid());
  }

  /* SurfaceGap at a vertex, with CurveEndpoint on its drapes */
  {
    const geom::Point<double> p = k.pos(a);
    k.verts.template get<"pos">().set(a.i, geom::Point<double>(p[0], p[1], p[2] + 1));
    UT_CHECK(exactly(k, {ValidateCode::SurfaceGap, ValidateCode::CurveEndpoint}));
    const ValidationReport r = validate(k, ValidateLevel::Global);
    bool on_vertex = false;
    for (const ValidationIssue &i : r.issues) {
      on_vertex = on_vertex || (i.code == ValidateCode::SurfaceGap && i.kind == ident::ElemKind::Vertex && i.index == a.i);
    }
    UT_CHECK(on_vertex);
    k.verts.template get<"pos">().set(a.i, p);
    UT_CHECK(ts.fx.valid());
  }

  /* SurfaceGap on a straight edge: the chord between two points of a curved
   * surface leaves it. An .e.tol over the gap clears it. */
  const PoolRef drape = curve[e.i];
  const auto rg = range[e.i];
  {
    curve.set(e.i, PoolRef{});
    range.set(e.i, litestl::math::double2(0, 0));
    UT_CHECK(exactly(k, {ValidateCode::SurfaceGap}));
    k.global.template get<".g.max_edge_tol">().set(0, 4.0);
    etol.set(e.i, 2.0);
    UT_CHECK(ts.fx.valid());
    etol.set(e.i, 0.0);
    k.global.template get<".g.max_edge_tol">().set(0, 0x1p-4);
    curve.set(e.i, drape);
    range.set(e.i, rg);
    UT_CHECK(ts.fx.valid());
  }

  /* a drape on a copy of the field raised by 1/4: not structural, and off
   * by 1/4 at its ends and along its length */
  {
    const PoolRef raised = ts.intern_field(0.25);
    curve.set(e.i, ts.drape(e, raised));
    UT_CHECK(exactly(k, {ValidateCode::SurfaceGap, ValidateCode::CurveEndpoint}));
    k.global.template get<".g.max_edge_tol">().set(0, 1.0);
    etol.set(e.i, 0.5);
    UT_CHECK(ts.fx.valid()); /* the certified pass, on the carrier's xy */
    etol.set(e.i, 0.125);
    UT_CHECK(exactly(k, {ValidateCode::SurfaceGap, ValidateCode::CurveEndpoint}));
    etol.set(e.i, 0.0);
    k.global.template get<".g.max_edge_tol">().set(0, 0x1p-4);
    curve.set(e.i, drape);
    UT_CHECK(ts.fx.valid());
  }
}

void test_editor()
{
  TerrainSheet ts;
  UT_CHECK(build_terrain(ts));
  Complex<double> &k = ts.k();
  EditorOptions opt;
  opt.validate = ValidateMode::Local;
  Editor<double> ed(k, &ts.fx.j, nullptr, opt);
  const FaceRef f = ts.f[1][1];
  const PersistentId h0 = content_hash(k);

  /* implicit pcurves: listing any is refused */
  {
    curves::Segment2 sg;
    UT_CHECK(curves::Segment2::make(0, 0, 1, 1, sg) == nullptr);
    const PoolRef r = k.geom.intern<curves::Segment2Pool>(curves::pool_id(curves::segment2_kind()), std::move(sg));
    CoedgeRef c;
    k.for_each_loop(f, [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef x) { c = x; }); });
    const std::pair<CoedgeRef, PoolRef> one[1] = {{c, r}};
    EXPECT_EDIT(ed, ed.set_face_surface(f, ts.field, false, one), EditCode::BadArgument);
  }
  /* clearing and restoring the surface */
  EXPECT_EDIT(ed, ed.set_face_surface(f, PoolRef{}, false), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_face_surface(f, ts.field, false), EditCode::Ok);
  UT_CHECK(ts.fx.valid());

  /* E3: a terrain vertex raised by 1 m: Local validation refuses it */
  {
    const VertRef a = ts.v[2][2];
    const geom::Point<double> p = k.pos(a);
    EXPECT_EDIT(ed, ed.set_position(a, geom::Point<double>(p[0], p[1], p[2] + 1)), EditCode::Invalid);
    const ValidationReport &r = ed.report().validation;
    UT_CHECK(r.count(ValidateCode::SurfaceGap) > 0 && r.count(ValidateCode::CurveEndpoint) > 0);
    UT_CHECK(k.pos(a) == p);
  }
  /* E4: split_face on a terrain face */
  EXPECT_EDIT(ed, ed.split_face(f, ts.v[1][1], ts.v[2][2]), EditCode::SurfacedFace);
  /* everything above was undone or refused, except the surface round trip */
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(k) == h0);
}

/* T(f) of a terrain block (plan P4c §5.4): its loops, then 4 x 4 interior
 * samples (the grid points at least a half cell from the block's edges),
 * all used as corners; front winding, and the triangles' projected area is
 * the block's */
void test_tess()
{
  TerrainSheet ts;
  UT_CHECK(build_terrain(ts));
  Complex<double> &k = ts.k();
  Skeleton<double> sk(k);
  FaceTess<double> tess;
  for (int i = 0; i < TerrainSheet::kBlocks; i++) {
    for (int j = 0; j < TerrainSheet::kBlocks; j++) {
      const FaceRef f = ts.f[i][j];
      UT_CHECK(k.face_proj_axis(f) == 2);
      UT_CHECK(tess.build(k, f, sk) == topo::TessStatus::Ok);
      const FacePoints<double> &fp = tess.points();
      const uint32_t le = fp.loop_end();
      UT_CHECK(fp.pts.size() - le == 16);
      std::vector<uint8_t> used(fp.pts.size(), 0);
      double area = 0;
      for (const geom::Triangle &t : tess.triangles()) {
        const auto &a = tess.corner(t, 0), &b = tess.corner(t, 1), &c = tess.corner(t, 2);
        UT_CHECK(geom::orient2d_proj<double>(a, b, c, 2) > 0);
        area += 0.5 * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
        for (int q = 0; q < 3; q++) {
          used[t[q]] = 1;
        }
      }
      for (uint32_t q = le; q < fp.pts.size(); q++) {
        UT_CHECK(used[q] && fp.owner[q] == NONE && sk.is_face_point(fp.ids[q]) && sk.face_of_point(fp.ids[q]) == f);
        /* a grid point with its sample's height */
        const auto &p = fp.pts[q];
        UT_CHECK(std::fmod(p[0], TerrainSheet::kH) == 0 && std::fmod(p[1], TerrainSheet::kH) == 0);
        UT_CHECK(p[2] == TerrainSheet::sample(int(p[0] / TerrainSheet::kH), int(p[1] / TerrainSheet::kH)));
      }
      const double side = TerrainSheet::kCells * TerrainSheet::kH;
      UT_CHECK(std::fabs(area - side * side) <= 1e-9 * side * side);
    }
  }
}

} // namespace

int main()
{
  register_column_types();
  test_codes();
  test_tess();
  test_editor();
  return ut_test_end();
}
