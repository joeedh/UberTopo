/* Editor::set_positions (forgedcc's script geometry plan §3.5): many vertices
 * moved as one primitive, each face at them classified again. Without coredcc. */

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/alloc.h"
#include "support/edit_fixture.h"
#include "support/topo_fixtures.h"
#include "ut_test.h"

#include <cmath>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using test::I3;
using test::pt;

namespace {

using test::Fixture;
using test::h;

template <geom::CoordType C> using Pt = geom::Point<C>;

template <geom::CoordType C>
EditCode move(Editor<C> &ed, const std::vector<VertRef> &vs, const std::vector<Pt<C>> &ps)
{
  return ed.set_positions(std::span<const VertRef>(vs.data(), vs.size()), std::span<const Pt<C>>(ps.data(), ps.size()));
}

template <geom::CoordType C> std::vector<VertRef> live_verts(const Complex<C> &k)
{
  std::vector<VertRef> out;
  k.verts.for_each_live([&](uint32_t v) { out.push_back(VertRef(v)); });
  return out;
}

template <geom::CoordType C> int projected_faces(const Complex<C> &k)
{
  int n = 0;
  k.faces.for_each_live([&](uint32_t f) { n += k.face_proj_axis(FaceRef(f)) >= 0; });
  return n;
}

template <geom::CoordType C> std::vector<uint8_t> face_flags(const Complex<C> &k)
{
  std::vector<uint8_t> out;
  k.faces.for_each_live([&](uint32_t f) { out.push_back(k.face_flags(FaceRef(f))); });
  return out;
}

/* ---- the top face up, as one primitive; one corner at a time is refused ---- */
template <geom::CoordType C> void test_top_up()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const PersistentId h0 = h(fx.k);
  const std::vector<VertRef> top = {fx.vert_at({0, 0, 4}), fx.vert_at({4, 0, 4}), fx.vert_at({4, 4, 4}),
                                    fx.vert_at({0, 4, 4})};
  const std::vector<Pt<C>> up = {pt<C>({0, 0, 5}), pt<C>({4, 0, 5}), pt<C>({4, 4, 5}), pt<C>({0, 4, 5})};

  /* the finding of §3.5: one corner alone bends the top face and two sides */
  EXPECT_EDIT(ed, ed.set_position(top[0], up[0]), EditCode::NonPlanarFace);
  UT_CHECK(h(fx.k) == h0);

  const uint32_t undo0 = fx.j.undo_count();
  EXPECT_EDIT(ed, move(ed, top, up), EditCode::Ok);
  UT_CHECK(fx.j.undo_count() == undo0 + 1); /* one journal op, one undo step */
  for (size_t i = 0; i < top.size(); i++) {
    UT_CHECK(geom::lex_compare<C>(fx.k.pos(top[i]), up[i]) == 0);
  }
  UT_CHECK(projected_faces(fx.k) == 0 && fx.k.regions_dirty);
  UT_CHECK(fx.valid());
  const PersistentId h1 = h(fx.k);

  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(h(fx.k) == h0);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(h(fx.k) == h1 && fx.valid());
}

/* ---- refusals: nothing moves ---- */
template <geom::CoordType C> void test_refusals()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const PersistentId h0 = h(fx.k);
  const uint32_t undo0 = fx.j.undo_count();
  const VertRef a = fx.vert_at({0, 0, 4}), b = fx.vert_at({4, 0, 4});

  /* one corner off its faces' planes, with another that stays */
  EXPECT_EDIT(ed, move(ed, {a, b}, {pt<C>({0, 0, 5}), pt<C>({4, 0, 4})}), EditCode::NonPlanarFace);
  UT_CHECK(ed.report().kind == ident::ElemKind::Face && fx.k.faces.live(ed.report().index));
  UT_CHECK(h(fx.k) == h0);

  /* a corner moved onto its neighbour: a zero-length edge */
  EXPECT_EDIT(ed, move(ed, {a}, {pt<C>({4, 0, 4})}), EditCode::DegenerateLoop);
  UT_CHECK(ed.report().kind == ident::ElemKind::Face);
  UT_CHECK(h(fx.k) == h0);

  /* arguments */
  EXPECT_EDIT(ed, move(ed, {a, a}, {pt<C>({0, 0, 4}), pt<C>({0, 0, 4})}), EditCode::BadArgument);
  UT_CHECK(ed.report().index == a.i);
  EXPECT_EDIT(ed, move(ed, {a, b}, {pt<C>({0, 0, 4})}), EditCode::BadArgument);
  EXPECT_EDIT(ed, move(ed, {}, {}), EditCode::BadArgument);
  EXPECT_EDIT(ed, move(ed, {a, VertRef(fx.k.verts.capacity() + 3)}, {pt<C>({0, 0, 4}), pt<C>({1, 1, 1})}),
              EditCode::DeadElement);

  /* a dead row: a vertex made and killed again */
  VertRef dead;
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({9, 9, 9}), ident::derive(ident::tag::TestOnly, std::string_view("dead")), &dead),
              EditCode::Ok);
  EXPECT_EDIT(ed, ed.kill_vertex(dead), EditCode::Ok);
  const PersistentId h_dead = h(fx.k);
  EXPECT_EDIT(ed, move(ed, {dead}, {pt<C>({1, 1, 1})}), EditCode::DeadElement);
  UT_CHECK(ed.report().index == dead.i && h(fx.k) == h_dead);
  UT_CHECK(fx.j.undo_count() == undo0 + 2); /* only the make and the kill */
  UT_CHECK(fx.valid());
}

/* A rotation by @p deg about the unit axis @p n (Rodrigues), about @p c. */
std::vector<Pt<double>> rotated(const Complex<double> &k, const std::vector<VertRef> &vs, double deg)
{
  const double t = deg * 3.14159265358979323846 / 180.0, cs = std::cos(t), sn = std::sin(t);
  const double l = std::sqrt(14.0), n[3] = {1 / l, 2 / l, 3 / l}, c[3] = {0.05, 0.07, 0.11};
  std::vector<Pt<double>> out;
  for (const VertRef v : vs) {
    const Pt<double> p = k.pos(v);
    const double d[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    const double dot = n[0] * d[0] + n[1] * d[1] + n[2] * d[2];
    const double x[3] = {n[1] * d[2] - n[2] * d[1], n[2] * d[0] - n[0] * d[2], n[0] * d[1] - n[1] * d[0]};
    Pt<double> q;
    for (int i = 0; i < 3; i++) {
      q[i] = c[i] + d[i] * cs + x[i] * sn + n[i] * dot * (1 - cs);
    }
    out.push_back(q);
  }
  return out;
}

bool box_built(Complex<double> &k, bool projectable)
{
  test::GridBuilder<double> g;
  g.box({1, 2, 3}, {5, 7, 11});
  BuildPolicy policy;
  policy.allow_projectable_faces = projectable;
  BuildReport br;
  RegionReport rr;
  return g.b.build(k, br, policy) && build_regions(k, rr);
}

/* ---- a rotation by positions: projected faces only where the complex allows them ---- */
void test_rotation()
{
  /* without projectable: refused, as rounding bends faces */
  {
    Complex<double> k;
    Journal<double> j;
    UT_CHECK(box_built(k, false));
    Editor<double> ed(k, &j);
    const PersistentId h0 = content_hash(k);
    const std::vector<VertRef> vs = live_verts(k);
    EXPECT_EDIT(ed, move(ed, vs, rotated(k, vs, 15)), EditCode::NonPlanarFace);
    UT_CHECK(content_hash(k) == h0);
  }
  Complex<double> k;
  Journal<double> j;
  UT_CHECK(box_built(k, true));
  Editor<double> ed(k, &j);
  const PersistentId h0 = content_hash(k);
  const std::vector<uint8_t> flags0 = face_flags(k);
  const std::vector<VertRef> vs = live_verts(k);
  std::vector<Pt<double>> home;
  for (const VertRef v : vs) {
    home.push_back(k.pos(v));
  }
  UT_CHECK(projected_faces(k) == 0);

  EXPECT_EDIT(ed, move(ed, vs, rotated(k, vs, 15)), EditCode::Ok);
  const int bent = projected_faces(k);
  UT_CHECK(bent > 0 && bent <= 6);
  UT_CHECK(validate(k, ValidateLevel::Global).ok());
  const PersistentId h1 = content_hash(k);
  const std::vector<uint8_t> flags1 = face_flags(k);

  /* back home: every projected face is planar again and drops its axis; then bent again */
  EXPECT_EDIT(ed, move(ed, vs, home), EditCode::Ok);
  UT_CHECK(projected_faces(k) == 0 && face_flags(k) == flags0);
  UT_CHECK(validate(k, ValidateLevel::Global).ok());
  EXPECT_EDIT(ed, move(ed, vs, rotated(k, vs, 15)), EditCode::Ok);
  UT_CHECK(projected_faces(k) == bent && face_flags(k) == flags1);
  UT_CHECK(validate(k, ValidateLevel::Global).ok());

  /* undo restores the hash and the flags, redo matches */
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(k) == h1 && face_flags(k) == flags1);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(k) == h0 && face_flags(k) == flags0);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(content_hash(k) == h1 && face_flags(k) == flags1);
  UT_CHECK(validate(k, ValidateLevel::Global).ok());
}

/* ---- inside a transaction: one op among others, all rolled back together ---- */
template <geom::CoordType C> void test_in_transaction()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const PersistentId h0 = h(fx.k);
  const std::vector<VertRef> top = {fx.vert_at({0, 0, 4}), fx.vert_at({4, 0, 4}), fx.vert_at({4, 4, 4}),
                                    fx.vert_at({0, 4, 4})};
  const std::vector<Pt<C>> up = {pt<C>({0, 0, 6}), pt<C>({4, 0, 6}), pt<C>({4, 4, 6}), pt<C>({0, 4, 6})};
  UT_CHECK(ed.begin("two moves") == EditCode::Ok);
  EXPECT_EDIT(ed, move(ed, top, up), EditCode::Ok);
  EXPECT_EDIT(ed, move(ed, {top[0]}, {pt<C>({0, 0, 7})}), EditCode::NonPlanarFace);
  UT_CHECK(geom::lex_compare<C>(fx.k.pos(top[0]), up[0]) == 0); /* the refusal took back only itself */
  UT_CHECK(ed.rollback() == EditCode::Ok);
  UT_CHECK(h(fx.k) == h0 && fx.valid());
}

} // namespace

int main()
{
  topo::register_column_types();
  const size_t baseline = litestl::alloc::getMemorySize();
  test_top_up<double>();
  test_top_up<geom::Lattice>();
  test_refusals<double>();
  test_refusals<geom::Lattice>();
  test_rotation();
  test_in_transaction<double>();
  test_in_transaction<geom::Lattice>();
  UT_CHECK(litestl::alloc::getMemorySize() == baseline);
  return ut_test_end();
}
