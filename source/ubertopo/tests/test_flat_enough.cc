/* Faces that are flat except for rounding (topo/flat_enough.h; plan 2026-12-27-bent-faces, stage 1): the tolerance itself;
 * turned plates made, and plates turned by their corners; a wall bent round an axis; a real twist, refused; thin faces and
 * places far from the origin; the tolerance's upper limit; corners added on the edges of a face, which change nothing; and
 * float and quantized meshes, which have no tolerance. */

#include "ubertopo/topo/face_tess.h"

#include "support/topo_fixtures.h"
#include "support/turned.h"

#include <cstdio>

using namespace ubertopo;
using ident::PersistentId;
using ops_test::Lists;
using ops_test::Made;
using ops_test::Shuffled;
using ops_test::Turn;
using ops_test::V3;
using ops_test::between;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

namespace {

Lists box(const V3 &size)
{
  Lists l;
  l.box({0, 0, 0}, size);
  return l;
}

/* whether a mesh made of @p l is accepted, without an option */
bool builds(const Lists &l)
{
  ops::MeshArrays a;
  for (const V3 &p : l.points) {
    for (const double x : p) {
      a.positions.append(x);
    }
  }
  for (const ops_test::Face &f : l.faces) {
    a.loop_sizes.append(uint32_t(f.size()));
    for (const uint32_t v : f) {
      a.loops.append(v);
    }
  }
  return Made(a, "plate").ok;
}

/* ---- the tolerance ---- */
void test_tolerance()
{
  using topo::flat_tolerance;
  const auto near = [](double a, double b) { return std::fabs(a - b) <= 1e-12 * b; };
  UT_CHECK(near(flat_tolerance(4, 4), 4e-6) && near(flat_tolerance(1e-3, 1), 1e-9) && near(flat_tolerance(24, 100), 24e-6));
  UT_CHECK(flat_tolerance(26, 100) == topo::kFlatMost && flat_tolerance(1e9, 1e6) == topo::kFlatMost);
  /* rounding is always allowed, whatever the size */
  UT_CHECK(flat_tolerance(0, 1) == 16 * std::ldexp(1.0, -52));
  UT_CHECK(flat_tolerance(1e-9, 100000) == 16 * std::ldexp(1.0, -36));

  /* one corner of a square off by h is h / 4 from the best plane, for the face and for its loose points */
  const double h = 1e-3;
  const geom::Point<double> q[4] = {{0, 0, 0}, {4, 0, 0}, {4, 4, h}, {0, 4, 0}};
  const uint32_t off[2] = {0, 4};
  const topo::FaceFlatness f = topo::face_flatness<double>(geom::PolyView<double>{{q, 4}, {off, 2}});
  UT_CHECK(f.known && std::fabs(f.off() - h / 4) < 1e-9 && !f.flat());
  UT_CHECK(std::fabs(f.tolerance - 16 / std::sqrt(32.0) * 1e-6) < 1e-12);
  UT_CHECK(!topo::points_flatness({q, 4}).flat() && topo::points_flatness({q, 3}).flat());
  /* a line and a point have no plane */
  const geom::Point<double> line[3] = {{0, 0, 0}, {1, 1, 1}, {2, 2, 2}};
  UT_CHECK(!topo::points_flatness({line, 3}).known && !topo::points_flatness({line, 1}).known);
}

/* ---- turned plates: made, and turned by their corners; undo and redo are exact ---- */
void test_plates(double far, double thin)
{
  std::mt19937 rng(41);
  uint32_t marks = 0;
  for (int i = 0; i < 200; i++) {
    const Lists plate = box({between(rng, 0.2, 20), between(rng, 0.2, 20), thin > 0 ? thin : between(rng, 0.01, 5)});
    const Turn t = ops_test::random_turn(rng, far);
    {
      Shuffled m(t(plate), uint32_t(i));
      UT_CHECK(m.valid(m.ed));
      marks += ops_test::marked(m.k);
    }
    Shuffled m(plate, uint32_t(i));
    UT_CHECK(ops_test::marked(m.k) == 0);
    const PersistentId h0 = content_hash(m.k);
    UT_CHECK(ops_test::move_all(m, m.ed, t) == EditCode::Ok);
    UT_CHECK(m.valid(m.ed));
    const PersistentId h1 = content_hash(m.k);
    const uint32_t steps = m.j.undo_count();
    for (uint32_t s = 0; s < steps; s++) {
      UT_CHECK(m.ed.undo() == EditCode::Ok);
    }
    UT_CHECK(content_hash(m.k) == h0);
    for (uint32_t s = 0; s < steps; s++) {
      UT_CHECK(m.ed.redo() == EditCode::Ok);
    }
    UT_CHECK(content_hash(m.k) == h1);
  }
  printf("  plates, up to %g away, thickness %g: %u of 1200 faces aren't exactly planar\n", far, thin, marks);
  UT_CHECK(marks > 300);
}

/* a turn done 100 times over: the errors don't add up to a bend */
void test_many_turns()
{
  Shuffled m(box({3, 2, 0.1}), 0);
  std::mt19937 rng(5);
  for (int i = 0; i < 100; i++) {
    UT_CHECK(ops_test::move_all(m, m.ed, ops_test::random_turn(rng)) == EditCode::Ok);
  }
  UT_CHECK(m.valid(m.ed));
}

/* ---- a real bend stays refused, and the report says by how much ---- */
void test_twist()
{
  std::mt19937 rng(42);
  uint32_t made = 0, moved = 0;
  for (int i = 0; i < 200; i++) {
    const V3 size{between(rng, 0.2, 20), between(rng, 0.2, 20), between(rng, 0.2, 20)};
    const Lists plate = box(size);
    const Turn t = i % 2 ? ops_test::random_turn(rng, 1000) : Turn();
    const Turn one({0, 0, 1}, 1);
    const auto twist = [&](const V3 &p) { return t(p[2] > 0 ? one(p) : p); };
    Lists bent = plate;
    for (V3 &p : bent.points) {
      p = twist(p);
    }
    made += builds(bent);
    Shuffled m(plate, 0);
    const PersistentId h0 = content_hash(m.k);
    const EditCode c = ops_test::move_all(m, m.ed, twist);
    moved += c == EditCode::Ok;
    UT_CHECK(c == EditCode::NonPlanarFace && m.ed.report().off > 1e-4 && m.ed.report().off < 1);
    UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == 0);
  }
  UT_CHECK(made == 0 && moved == 0);
}

/* ---- a wall with @p n pieces bent round an axis: every face stays flat except for rounding ---- */
void test_bent_wall()
{
  std::mt19937 rng(43);
  for (int i = 0; i < 100; i++) {
    const int n = 4 + int(rng() % 12);
    const double length = between(rng, 2, 20), thick = between(rng, 0.05, 0.5), high = between(rng, 0.5, 4);
    Lists wall;
    const auto p = [&](int s, int y, int z) { return V3{s * length / n, y * thick, z * high}; };
    wall.quad(p(0, 0, 0), p(0, 0, 1), p(0, 1, 1), p(0, 1, 0));
    wall.quad(p(n, 0, 0), p(n, 1, 0), p(n, 1, 1), p(n, 0, 1));
    for (int s = 0; s < n; s++) {
      wall.quad(p(s, 0, 0), p(s + 1, 0, 0), p(s + 1, 0, 1), p(s, 0, 1));
      wall.quad(p(s, 1, 0), p(s, 1, 1), p(s + 1, 1, 1), p(s + 1, 1, 0));
      wall.quad(p(s, 0, 0), p(s, 1, 0), p(s + 1, 1, 0), p(s + 1, 0, 0));
      wall.quad(p(s, 0, 1), p(s + 1, 0, 1), p(s + 1, 1, 1), p(s, 1, 1));
    }
    const double radius = length / between(rng, 0.2, 3);
    const Turn t = ops_test::random_turn(rng, i % 2 ? 100 : 0);
    Shuffled m(wall, uint32_t(i));
    UT_CHECK(ops_test::move_all(m, m.ed, [&](const V3 &q) {
               const double a = q[0] / radius, r = radius + q[1];
               return t({r * std::sin(a), r * std::cos(a), q[2]});
             }) == EditCode::Ok);
    UT_CHECK(m.valid(m.ed));
  }
}

/* ---- the upper limit: a corner of a wide roof can be off by a tenth of a millimeter, whatever its size ---- */
void test_upper_limit()
{
  for (const double side : {50.0, 100.0, 1000.0, 10000.0}) {
    for (const double off : {0.9e-4, 1.1e-4}) {
      const bool takes = off < 1e-4;
      Lists l = box({side, side, 10});
      Shuffled m(l, 0);
      const VertRef corner = m.vert(uint32_t(std::find(l.points.begin(), l.points.end(), V3{side, side, 10}) - l.points.begin()));
      const VertRef one[1] = {corner};
      const topo::Editor<double>::Point to[1] = {{side, side, 10 + off}};
      UT_CHECK(m.ed.set_positions(one, to) == (takes ? EditCode::Ok : EditCode::NonPlanarFace));
      UT_CHECK(takes || std::fabs(m.ed.report().off - off / 4) < 1e-7);
      UT_CHECK(m.valid(m.ed));
      if (takes) {
        /* the same, a corner at a time */
        UT_CHECK(m.ed.undo() == EditCode::Ok && m.ed.set_position(corner, to[0]) == EditCode::Ok && m.valid(m.ed));
      }
      l.points[l.add({side, side, 10})][2] += off;
      UT_CHECK(builds(l) == takes);
    }
  }
  /* a smaller face has a smaller limit */
  Lists l = box({1, 1, 1});
  l.points[l.add({1, 1, 1})][2] += 1e-5;
  UT_CHECK(!builds(l));
}

/* ---- corners added on the edges change nothing: not the plane, the distance from it, or the narrow side ---- */
struct Outline {
  std::vector<geom::Point<double>> pts;
  std::vector<uint32_t> off{0};

  void loop(const std::vector<V3> &corners)
  {
    for (const V3 &p : corners) {
      pts.push_back(ops_test::point(p));
    }
    off.push_back(uint32_t(pts.size()));
  }
  topo::FaceFlatness flatness() const
  {
    return topo::face_flatness<double>(geom::PolyView<double>{{pts.data(), pts.size()}, {off.data(), off.size()}});
  }
  topo::FaceFlatness of_points() const
  {
    return topo::points_flatness({pts.data(), pts.size()});
  }
  /* every edge of the loops in @p pieces pieces, most of them near one end, and every loop from another corner */
  Outline split(std::mt19937 &rng, int pieces) const
  {
    Outline out;
    for (size_t l = 0; l + 1 < off.size(); l++) {
      std::vector<V3> corners;
      for (uint32_t i = off[l]; i < off[l + 1]; i++) {
        const auto &a = pts[i], &b = pts[i + 1 < off[l + 1] ? i + 1 : off[l]];
        for (int s = 0; s < pieces; s++) {
          const double t = std::pow(double(s) / pieces, 3);
          corners.push_back({a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])});
        }
      }
      std::rotate(corners.begin(), corners.begin() + long(rng() % corners.size()), corners.end());
      out.loop(corners);
    }
    return out;
  }
};

/* the same answer and nearly the same numbers: an added corner is off its edge by rounding */
void same_flatness(const topo::FaceFlatness &a, const topo::FaceFlatness &b)
{
  const bool same = a.flat() == b.flat() && std::fabs(a.off() - b.off()) < 2e-12 && std::fabs(a.tolerance - b.tolerance) < 1e-9 * a.tolerance;
  UT_CHECK(same);
  if (!same) {
    fprintf(stderr, "  -> off %.17g and %.17g, tolerance %.17g and %.17g\n", a.off(), b.off(), a.tolerance, b.tolerance);
  }
}

void test_added_corners()
{
  std::mt19937 rng(44);
  for (int i = 0; i < 100; i++) {
    const double w = between(rng, 1, 60), d = between(rng, 1, 60);
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    const std::vector<V3> square = {{0, 0, 0}, {w, 0, 0}, {w, d, 0}, {0, d, 0}};
    const std::vector<V3> bent_l = {{0, 0, 0}, {w, 0, 0}, {w, d / 3, 0}, {w / 4, d / 3, 0}, {w / 4, d, 0}, {0, d, 0}};
    const std::vector<V3> hole = {{w / 8, d / 8, 0}, {w / 8, d / 4, 0}, {w / 5, d / 4, 0}, {w / 5, d / 8, 0}};
    for (int shape = 0; shape < 3; shape++) {
      /* one corner up, to 0.97 and 1.03 times where the answer changes */
      const auto raised = [&](double up) {
        std::vector<V3> outer = shape == 1 ? bent_l : square;
        outer[2][2] = up;
        Outline o;
        o.loop(outer);
        if (shape == 2) {
          o.loop(hole);
        }
        for (auto &p : o.pts) {
          p = ops_test::point(t({p[0], p[1], p[2]}));
        }
        return o;
      };
      for (const bool points : {false, true}) {
        const auto ask = [&](const Outline &o) { return points ? o.of_points() : o.flatness(); };
        const topo::FaceFlatness one = ask(raised(1e-3));
        const double limit = 1e-3 * one.tolerance / one.off();
        for (const double part : {0.97, 1.03}) {
          const Outline o = raised(part * limit);
          UT_CHECK(ask(o).flat() == (part < 1));
          same_flatness(ask(o), ask(o.split(rng, 1))); /* another first corner only */
          same_flatness(ask(o), ask(o.split(rng, 65)));
        }
      }
    }
  }

  /* corners rounded to 32-bit numbers: some squares are flat enough and some aren't, and splitting edges changes neither */
  uint32_t flat = 0;
  for (int i = 0; i < 200; i++) {
    const double side = between(rng, 0.5, 6);
    const Turn t = ops_test::random_turn(rng, 200);
    Outline o;
    o.loop({t({0, 0, 0}), t({side, 0, 0}), t({side, side, 0}), t({0, side, 0})});
    for (auto &p : o.pts) {
      p = {double(float(p[0])), double(float(p[1])), double(float(p[2]))};
    }
    const Outline more = o.split(rng, 65);
    flat += o.flatness().flat();
    same_flatness(o.flatness(), more.flatness());
    same_flatness(o.of_points(), more.of_points());
    /* and as a mesh of one face */
    const Outline *const both[2] = {&o, &more};
    for (const Outline *x : both) {
      Lists l;
      ops_test::Face f;
      for (const auto &p : x->pts) {
        f.push_back(l.add({p[0], p[1], p[2]}));
      }
      l.faces.push_back(f);
      UT_CHECK(builds(l) == o.flatness().flat());
    }
  }
  printf("  %u of 200 squares with 32-bit corners are flat enough\n", flat);
  UT_CHECK(flat > 20 && flat < 180);
}

/* ---- only double has a tolerance: a corner one small step up ---- */
template <geom::CoordType C> void test_type(bool takes)
{
  using ubertopo::test::I3;
  /* a square with a side of 2^20 steps; as double and float, a step is 2^-20 */
  const int scale = std::is_same_v<C, geom::Lattice> ? 0 : 8 - 20;
  const int64_t n = int64_t(1) << 20;
  const auto at = [&](const I3 &p) { return ubertopo::test::pt<C>(p, scale); };
  for (const int64_t up : {0, 1}) {
    topo::Builder<C> b;
    const uint32_t v[4] = {b.vertex(ubertopo::test::pid(1), at({0, 0, 0})), b.vertex(ubertopo::test::pid(2), at({n, 0, 0})),
                           b.vertex(ubertopo::test::pid(3), at({n, n, up})), b.vertex(ubertopo::test::pid(4), at({0, n, 0}))};
    b.face(ubertopo::test::pid(9), {{v[0], v[1], v[2], v[3]}});
    topo::Complex<C> k;
    topo::BuildReport rep;
    UT_CHECK(b.build(k, rep) == (up == 0 || takes));
    UT_CHECK(rep.count(topo::BuildCode::NonPlanarFace) == (up && !takes ? 1u : 0u));
    if (up) {
      UT_CHECK(!takes || (rep.projected_faces == 1 && !k.allows_projectable() && validate(k, topo::ValidateLevel::Global).ok()));
      continue;
    }
    topo::Journal<C> j;
    topo::Editor<C> ed(k, &j);
    VertRef corner[1];
    k.verts.for_each_live([&](uint32_t i) { corner[0] = k.vert_id(VertRef(i)) == ubertopo::test::pid(3) ? VertRef(i) : corner[0]; });
    const geom::Point<C> to[1] = {at({n, n, 1})};
    const EditCode want = takes ? EditCode::Ok : EditCode::NonPlanarFace;
    UT_CHECK(ed.set_positions(corner, to) == want);
    UT_CHECK(!takes || ed.undo() == EditCode::Ok);
    UT_CHECK(ed.set_position(corner[0], to[0]) == want);
    UT_CHECK(validate(k, topo::ValidateLevel::Global).ok());
  }
}

} // namespace

int main()
{
  test_tolerance();
  test_plates(0, 0);
  test_plates(100000, 0);
  test_plates(0, 1e-4);
  test_many_turns();
  test_twist();
  test_bent_wall();
  test_upper_limit();
  test_added_corners();
  test_type<double>(true);
  test_type<float>(false);
  test_type<geom::Lattice>(false);
  return ut_test_end();
}
