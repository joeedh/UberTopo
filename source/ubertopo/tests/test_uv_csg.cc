/* CSG keeps UV layouts (plan 2026-12-03-uv-phase3 W17b, OI-UV-9): Booleans of
 * unwrapped boxes, every corner and edge of the result checked against the
 * operands by position.
 *
 * What a corner of a result face should hold, from its source face f (the
 * propagation rules of uv/layout.h, as CSG applies them, csg/attributes.h):
 *  - at a corner of f: f's corner, bit for bit (coord and pin);
 *  - on an edge of f, between two of its corners: coord interpolated by
 *    length (unset if either end is), pin cleared;
 *  - anywhere else (inside f): unset, not pinned.
 * An edge on operand edges is a seam if any of them is (Split copies, Merge is
 * an OR); an edge of the cut alone is not.
 *
 * CSG runs on Lattice complexes only, so this test has no double or float
 * variant. */

#include <bit>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "litestl/util/alloc.h"
#include "ut_test.h"

#include "support/csg_world.h"
#include "ubertopo/uv/layout.h"

using namespace ubertopo;
using namespace ubertopo::test;
using litestl::attr::get_bool;
using litestl::attr::set_bool;
using litestl::math::float2;

namespace {

constexpr std::string_view kLayout = "UVMap";
using IntCol = litestl::attr::Column<int32_t>;
using P = std::array<int64_t, 3>;
/* seams: by the positions of an edge's ends */
using SeamFn = std::function<bool(const P &, const P &)>;

constexpr uint32_t kFaultBits = 0x7FC00001u;

P pos(const LComplex &k, topo::VertRef v)
{
  const auto &p = k.pos(v);
  return {p[0].raw, p[1].raw, p[2].raw};
}

uint64_t bits(const float2 &v)
{
  return (uint64_t(std::bit_cast<uint32_t>(v[0])) << 32) | std::bit_cast<uint32_t>(v[1]);
}

/* A box unwrapped one chart per face: a corner's UV is its vertex projected
 * on the face's plane, shifted by the face. Every other corner is pinned; the
 * seams are what @p seam says. With @p holes, the corner at hi of the face
 * whose normal is x is unset, and the corner at lo of the face whose normal
 * is -x holds a fault (a NaN of another payload). The face column test.face
 * says which operand and face a result face comes from. */
LComplex unwrapped_box(const I3 &lo, const I3 &hi, std::string_view layout, int operand, bool holes,
                       const SeamFn &seam)
{
  LComplex k = box_complex(lo, hi);
  UT_CHECK(uv::create_layout(k, layout));
  auto *coord = uv::find<"coord">(k, layout);
  auto *pin = uv::find<"pin">(k, layout);
  auto *seams = uv::find<"seam">(k, layout);
  auto *mark = k.faces.group().ensure<IntCol>("test.face", -1);
  k.faces.for_each_live([&](uint32_t f) {
    mark->set(f, operand * 1000 + int32_t(f));
    std::vector<topo::CoedgeRef> cs;
    k.for_each_loop(topo::FaceRef(f),
                    [&](topo::LoopRef l) { k.for_each_coedge(l, [&](topo::CoedgeRef c) { cs.push_back(c); }); });
    int axis = 0;
    for (int a = 0; a < 3; a++) {
      bool flat = true;
      for (const topo::CoedgeRef c : cs) {
        flat = flat && pos(k, k.start_vert(c))[a] == pos(k, k.start_vert(cs[0]))[a];
      }
      axis = flat ? a : axis;
    }
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    const bool at_hi = pos(k, k.start_vert(cs[0]))[axis] == hi[axis];
    for (const topo::CoedgeRef c : cs) {
      const P p = pos(k, k.start_vert(c));
      coord->set(c.i, float2(float(p[u]) * 0.03f + float(f), float(p[v]) * 0.05f - 0.25f * float(f)));
      set_bool(*pin, c.i, c.i % 2 == 0);
      if (holes && axis == 0 && at_hi && p == P{hi[0], hi[1], hi[2]}) {
        coord->set(c.i, uv::unset_uv());
      }
      if (holes && axis == 0 && !at_hi && p == P{lo[0], lo[1], lo[2]}) {
        const float x = std::bit_cast<float>(kFaultBits);
        coord->set(c.i, float2(x, x));
      }
    }
  });
  k.edges.for_each_live([&](uint32_t e) {
    const auto vs = k.edge_verts(topo::EdgeRef(e));
    set_bool(*seams, e, seam(pos(k, vs[0]), pos(k, vs[1])));
  });
  return k;
}

SeamFn every_third()
{
  return [](const P &a, const P &b) { return (a[0] + a[1] + a[2] + b[0] + b[1] + b[2]) % 3 == 0; };
}

/* p on the segment from a to b: 0 not on it, 1 an end, 2 strictly between */
int on_segment(const P &a, const P &b, const P &p)
{
  if (p == a || p == b) {
    return 1;
  }
  const double d[3] = {double(b[0] - a[0]), double(b[1] - a[1]), double(b[2] - a[2])};
  const double e[3] = {double(p[0] - a[0]), double(p[1] - a[1]), double(p[2] - a[2])};
  for (int i = 0; i < 3; i++) {
    if (d[(i + 1) % 3] * e[(i + 2) % 3] - d[(i + 2) % 3] * e[(i + 1) % 3] != 0) {
      return 0;
    }
  }
  const double dot = d[0] * e[0] + d[1] * e[1] + d[2] * e[2], len2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
  return dot > 0 && dot < len2 ? 2 : 0;
}

double dist(const P &a, const P &b)
{
  double s = 0;
  for (int i = 0; i < 3; i++) {
    s += double(b[i] - a[i]) * double(b[i] - a[i]);
  }
  return std::sqrt(s);
}

struct Counts {
  uint32_t copied = 0, kept_faces = 0, faces = 0;
  uint32_t interp = 0, interp_unset = 0, inside = 0;
  uint32_t no_layout = 0; /* corners of faces whose operand has no layout */
  uint32_t pins_copied = 0, pins_cleared = 0;
  uint32_t faults = 0;
  uint32_t seam_pieces = 0, seam_cut = 0, merged = 0, merged_or = 0;
};

/* Checks every corner and edge of @p out against the operands (by test.face's
 * operand number), placed at the origin. An interpolated UV may be off by what
 * @p slack quanta along its edge make: the cut was where the point was before
 * it was rounded. */
Counts check(const Out &out, const std::vector<const LComplex *> &operands, std::string_view layout = kLayout,
             double slack = 0)
{
  Counts n;
  const LComplex &k = out.k;
  const int64_t scale = int64_t(1) << out.rep.quantum_shift;
  auto placed = [&](const LComplex &op, topo::VertRef v) {
    P p = pos(op, v);
    for (int64_t &x : p) {
      x *= scale;
    }
    return p;
  };
  const auto *coord = uv::find<"coord">(k, layout);
  const auto *pin = uv::find<"pin">(k, layout);
  const auto *seam = uv::find<"seam">(k, layout);
  UT_CHECK(coord && pin && seam);
  const auto *mark = static_cast<const IntCol *>(k.faces.group().find_any("test.face"));
  UT_CHECK(mark != nullptr);
  k.faces.for_each_live([&](uint32_t f) {
    const int32_t m = (*mark)[f];
    UT_CHECK(m >= 0);
    const LComplex &op = *operands[size_t(m / 1000)];
    const topo::FaceRef sf(uint32_t(m % 1000));
    const auto *scoord = uv::find<"coord">(op, layout);
    const auto *spin = uv::find<"pin">(op, layout);
    std::vector<topo::CoedgeRef> src;
    op.for_each_loop(sf, [&](topo::LoopRef l) { op.for_each_coedge(l, [&](topo::CoedgeRef c) { src.push_back(c); }); });
    n.faces++;
    bool all_copied = true;
    k.for_each_loop(topo::FaceRef(f), [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        const P p = pos(k, k.start_vert(c));
        const float2 got = (*coord)[c.i];
        const bool pinned = get_bool(*pin, c.i);
        if (!scoord) {
          n.no_layout++;
          all_copied = false;
          UT_CHECK(uv::is_unset_uv(got) && !pinned);
          return;
        }
        for (const topo::CoedgeRef s : src) {
          if (placed(op, op.start_vert(s)) == p) {
            UT_CHECK(bits(got) == bits((*scoord)[s.i]));
            UT_CHECK(pinned == get_bool(*spin, s.i));
            n.copied++;
            n.pins_copied += pinned;
            n.faults += uv::uv_state(got) == uv::UvState::Fault;
            return;
          }
        }
        all_copied = false;
        UT_CHECK(!pinned);
        for (const topo::CoedgeRef s : src) {
          const topo::CoedgeRef t = op.next(s);
          const P a = placed(op, op.start_vert(s)), b = placed(op, op.start_vert(t));
          if (on_segment(a, b, p) == 2) {
            const float2 x = (*scoord)[s.i], y = (*scoord)[t.i];
            n.interp++;
            n.pins_cleared += get_bool(*spin, s.i) || get_bool(*spin, t.i);
            if (!uv::finite_uv(x) || !uv::finite_uv(y)) {
              n.interp_unset++;
              UT_CHECK(uv::is_unset_uv(got));
              return;
            }
            const double w = dist(a, p) / dist(a, b), off = slack * scale / dist(a, b);
            for (int i = 0; i < 2; i++) {
              const double want = (1 - w) * double(x[i]) + w * double(y[i]);
              const double tol = 1e-5 * (1 + std::abs(want)) + off * std::abs(double(y[i] - x[i]));
              UT_CHECK(std::abs(double(got[i]) - want) <= tol);
            }
            return;
          }
        }
        n.inside++;
        UT_CHECK(uv::is_unset_uv(got));
      });
    });
    n.kept_faces += all_copied;
  });
  /* seams: an OR of the operand edges an edge is on */
  k.edges.for_each_live([&](uint32_t e) {
    const auto vs = k.edge_verts(topo::EdgeRef(e));
    const P a = pos(k, vs[0]), b = pos(k, vs[1]);
    uint32_t on = 0;
    bool any = false;
    for (const LComplex *op : operands) {
      const auto *s = uv::find<"seam">(*op, layout);
      op->edges.for_each_live([&](uint32_t x) {
        const auto ws = op->edge_verts(topo::EdgeRef(x));
        const P c = placed(*op, ws[0]), d = placed(*op, ws[1]);
        if (on_segment(c, d, a) > 0 && on_segment(c, d, b) > 0) {
          on++;
          any = any || (s && get_bool(*s, x));
        }
      });
    }
    const bool got = get_bool(*seam, e);
    UT_CHECK(got == any);
    n.seam_pieces += on > 0 && got;
    n.seam_cut += on == 0;
    n.merged += on > 1;
    n.merged_or += on > 1 && got;
  });
  return n;
}

void print(const char *what, const Counts &n)
{
  printf("%s: %u faces (%u kept whole), corners %u copied, %u interpolated (%u unset), %u inside, %u without a "
         "layout; pins %u copied, %u cleared; %u faults; seams: %u on pieces, %u cut edges, %u merged (%u seams)\n",
         what, n.faces, n.kept_faces, n.copied, n.interp, n.interp_unset, n.inside, n.no_layout, n.pins_copied,
         n.pins_cleared, n.faults, n.seam_pieces, n.seam_cut, n.merged, n.merged_or);
}

/* a + b and a - b, with a cut through faces and edges of both; every
 * category of corner shows up */
void test_general()
{
  for (const Op op : {Op::Union, Op::Difference}) {
    World w;
    const PersistentId a = w.store.add(unwrapped_box({0, 0, 0}, {10, 10, 10}, kLayout, 0, true, every_third()));
    const PersistentId b = w.store.add(unwrapped_box({5, 3, 4}, {15, 13, 14}, kLayout, 1, false, every_third()));
    w.op(1, 0, op);
    w.put(2, 1, w.leaf(a));
    w.put(3, 1, w.leaf(b));
    const topo::PropagationRules rules = uv::propagation_rules(kLayout);
    BoolOptions opt;
    opt.rules = &rules;
    const Out o = test::run(w.t, w.store, opt);
    const Counts n = check(o, {w.store.find(a), w.store.find(b)});
    print(op == Op::Union ? "union" : "difference", n);
    /* the faces of a (and in a union, of b) that the other one doesn't reach */
    UT_CHECK(n.kept_faces == (op == Op::Union ? 6u : 3u) && n.faults == 1);
    UT_CHECK(n.interp >= 4 && n.interp_unset >= 1 && n.inside >= 2 && n.pins_copied > 10 && n.pins_cleared > 0);
    UT_CHECK(n.seam_pieces > 3 && n.seam_cut >= 6 && n.merged == 0);
  }
}

/* a tunnel through a box: the walls are new faces on the cut. Their corners
 * are on the cutter's edges, so they are the cutter's, interpolated; with no
 * layout on the cutter (or another one) they are unset. The hole's corners
 * are inside the box's faces: unset. */
void test_tunnel()
{
  for (int cutter = 0; cutter < 3; cutter++) {
    World w;
    LComplex c = unwrapped_box({3, 3, -1}, {7, 7, 11}, cutter == 2 ? "Other" : kLayout, 1, false, every_third());
    if (cutter == 1) {
      UT_CHECK(uv::remove_layout(c, kLayout) == 3);
    }
    const PersistentId a = w.store.add(unwrapped_box({0, 0, 0}, {10, 10, 10}, kLayout, 0, true, every_third()));
    const PersistentId h = w.store.add(std::move(c));
    w.op(1, 0, Op::Difference);
    w.put(2, 1, w.leaf(a));
    w.put(3, 1, w.leaf(h));
    topo::PropagationRules rules = uv::propagation_rules(kLayout);
    uv::add_propagation_rules(rules, "Other");
    BoolOptions opt;
    opt.rules = &rules;
    const Out o = test::run(w.t, w.store, opt);
    const std::vector<const LComplex *> ops = {w.store.find(a), w.store.find(h)};
    const Counts n = check(o, ops);
    print(cutter == 0 ? "tunnel" : cutter == 1 ? "tunnel, cutter without a layout" : "tunnel, cutter with another", n);
    /* 4 faces of a whole; 2 with a hole of 4 corners; 4 walls of 4 corners */
    UT_CHECK(n.faces == 10 && n.kept_faces == 4 && n.inside == 8);
    UT_CHECK(cutter == 0 ? n.interp == 16 && n.no_layout == 0 : n.interp == 0 && n.no_layout == 16);
    UT_CHECK(uv::has_layout(o.k, "Other") == (cutter == 2));
    if (cutter == 2) {
      const Counts m = check(o, ops, "Other");
      UT_CHECK(m.interp == 16 && m.no_layout == 6 * 4 + 8);
    }
  }
}

/* two boxes side by side: the edges around the face they share are on an edge
 * of each, so they merge; one side's seams there make them seams (an OR, not
 * the first operand's value). Without the layout's rules the first wins. */
void test_merge()
{
  World w;
  auto none = [](const P &, const P &) { return false; };
  auto shared = [](const P &a, const P &b) { return a[0] == 10 && b[0] == 10; };
  const PersistentId a = w.store.add(unwrapped_box({0, 0, 0}, {10, 10, 10}, kLayout, 0, false, none));
  const PersistentId b = w.store.add(unwrapped_box({10, 0, 0}, {20, 10, 10}, kLayout, 1, false, shared));
  w.op(1, 0, Op::Union);
  w.put(2, 1, w.leaf(a));
  w.put(3, 1, w.leaf(b));
  const topo::PropagationRules rules = uv::propagation_rules(kLayout);
  BoolOptions opt;
  opt.rules = &rules;
  const Out o = test::run(w.t, w.store, opt);
  const Counts n = check(o, {w.store.find(a), w.store.find(b)});
  print("merge", n);
  /* (the face between them stays: it parts two labels) */
  UT_CHECK(n.faces == 11 && n.kept_faces == 11 && n.merged == 4 && n.merged_or == 4 && n.seam_cut == 0);
  const Out plain = test::run(w.t, w.store);
  const auto *seam = uv::find<"seam">(plain.k, kLayout);
  uint32_t seams = 0;
  plain.k.edges.for_each_live([&](uint32_t e) { seams += get_bool(*seam, e); });
  UT_CHECK(seams == 0);
}

/* a result that rounding repairs (test_csg_repair's test_options): the
 * corners still follow their sources, to a quantum of where they were cut */
void test_repaired()
{
  World w;
  GridBuilder<L> g;
  I3 p[3] = {{-1, 10, -1}, {-1, 9, -1}, {-1, 10, 29}}, q[3];
  for (int i = 0; i < 3; i++) {
    q[i] = p[i];
    q[i][0] = 21;
  }
  g.face({{p[2], p[1], p[0]}});
  g.face({{q[0], q[1], q[2]}});
  for (int i = 0; i < 3; i++) {
    g.face({{p[i], p[(i + 1) % 3], q[(i + 1) % 3], q[i]}});
  }
  LComplex wedge = build(g);
  auto *wedge_mark = wedge.faces.group().ensure<IntCol>("test.face", -1);
  wedge.faces.for_each_live([&](uint32_t f) { wedge_mark->set(f, 1000 + int32_t(f)); });
  const PersistentId a = w.store.add(unwrapped_box({0, 0, 0}, {20, 20, 20}, kLayout, 0, true, every_third()));
  const PersistentId b = w.store.add(std::move(wedge));
  w.op(1, 0, Op::Difference);
  w.put(2, 1, w.leaf(a));
  w.put(3, 1, w.leaf(b));
  const topo::PropagationRules rules = uv::propagation_rules(kLayout);
  BoolOptions opt;
  opt.rules = &rules;
  const Out o = test::run(w.t, w.store, opt);
  UT_CHECK(o.rep.output.repair.rounds > 0);
  const Counts n = check(o, {w.store.find(a), w.store.find(b)}, kLayout, 1.0);
  print("repaired", n);
  UT_CHECK(n.kept_faces >= 2 && n.interp >= 4 && n.no_layout > 0 && n.faults == 1);
}

} // namespace

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  test_general();
  test_tunnel();
  test_merge();
  test_repaired();
  UT_CHECK(litestl::alloc::getMemorySize() == baseline);
  return ut_test_end();
}
