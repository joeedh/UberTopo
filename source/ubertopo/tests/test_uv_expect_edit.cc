/* C6, the second unwrap after an edit (plan 2026-12-03-uv-phase3 W17;
 * docs/plans/2026-12-08-uv-w17-api.md; the owner's decision, plan
 * 2026-12-02-uv-generation §15 item 16: "an unwrap given only the edited
 * faces leaves every chart it doesn't touch bit for bit; a full re-unwrap is
 * deterministic but may differ"). In double, float and Lattice:
 *  1. C6's grid through an editor with the layout's propagation rules; a
 *     full unwrap, pack None;
 *  2. the edits: split_edge on the interior edge (1, 1)-(1, 2) of the left
 *     chart, split_face of cell (0, 0) along its diagonal;
 *  3. the edited faces: ed.tess().changed_since(g), g read after the first
 *     unwrap (the bulk write marks nothing, so these are exactly the faces
 *     the edits changed or made: 4);
 *  4. an unwrap given only those faces. UntouchedChanged: against a
 *     snapshot taken after the edits, the coord of each corner, the chart
 *     and page of each face outside the scope, and the seam of each edge
 *     with no coedge in it, compared bit for bit. The chart set rebuilt
 *     from the layout over every face holds the scope's charts as they are.
 *     The scope's chart ids start one past the largest id outside it
 *     (UnwrapReport::chart_offset), so none collides (W19, mutant M21);
 *  5. a full re-unwrap through the editor (its kept cache) and one through
 *     the bulk path on a copy taken before it (a fresh cache). RerunDiff:
 *     rows whose coord, chart, page or seam differ, bit for bit;
 *  6. the table's kUnwrap entries for C6 on each unwrap's written layout,
 *     with both measures. */

#include <cstdio>
#include <cstring>
#include <vector>

#include "support/edit_fixture.h"
#include "support/uv_family_test.h"
#include "support/uv_layout_check.h"
#include "support/uv_mesh.h"
#include "support/uv_seam_report.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/api.h"
#include "ubertopo/uv/layout.h"

using namespace ubertopo;
using topo::EditCode;
using litestl::math::double3;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

bool same_bits(const float2 &a, const float2 &b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

/** A layout's columns, copied. */
struct Snap {
  std::vector<float2> coord;
  std::vector<uint32_t> chart, page;
  std::vector<uint8_t> seam;
};

Snap snap(const topo::ComplexBase &k, std::string_view layout)
{
  Snap s;
  const auto *c = uv::find<"coord">(k, layout);
  for (uint32_t i = 0; c && i < k.coedges.capacity(); i++) {
    s.coord.push_back((*c)[i]);
  }
  const auto *h = uv::find<"chart">(k, layout);
  const auto *p = uv::find<"page">(k, layout);
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    s.chart.push_back(h ? (*h)[f] : topo::NONE);
    s.page.push_back(p ? (*p)[f] : 0u);
  }
  const auto *e = uv::find<"seam">(k, layout);
  for (uint32_t i = 0; i < k.edges.capacity(); i++) {
    s.seam.push_back(e ? (*e)[i] : 0);
  }
  return s;
}

/** Rows that differ between two snapshots of one complex (same capacities). */
int64_t diff(const Snap &a, const Snap &b)
{
  int64_t n = 0;
  for (size_t i = 0; i < a.coord.size() && i < b.coord.size(); i++) {
    n += !same_bits(a.coord[i], b.coord[i]);
  }
  for (size_t i = 0; i < a.chart.size() && i < b.chart.size(); i++) {
    n += a.chart[i] != b.chart[i] || a.page[i] != b.page[i];
  }
  for (size_t i = 0; i < a.seam.size() && i < b.seam.size(); i++) {
    n += a.seam[i] != b.seam[i];
  }
  n += int64_t(a.coord.size() != b.coord.size()) + int64_t(a.chart.size() != b.chart.size()) +
       int64_t(a.seam.size() != b.seam.size());
  return n;
}

template <geom::CoordType C> topo::VertRef vert_at(const uvcases::CaseOut &o, const test::UvBuildReport &br, double x,
                                                   double y)
{
  for (int i = 0; i < o.mesh.positions.size(); i++) {
    const double3 &p = o.mesh.positions[i];
    if (p[0] == x && p[1] == y && p[2] == 0.0) {
      return topo::VertRef(br.vert_of[i]);
    }
  }
  return topo::VertRef();
}

/** The live face whose corners include both @p a and @p b. */
template <geom::CoordType C> topo::FaceRef face_with(const topo::Complex<C> &k, topo::VertRef a, topo::VertRef b)
{
  std::vector<uint8_t> has(k.faces.capacity(), 0);
  k.coedges.for_each_live([&](uint32_t c) {
    const topo::VertRef v = k.start_vert(topo::CoedgeRef(c));
    const uint32_t f = k.face_of(topo::CoedgeRef(c)).i;
    has[f] |= uint8_t(v == a ? 1 : v == b ? 2 : 0);
  });
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (has[f] == 3 && k.faces.live(f)) {
      return topo::FaceRef(f);
    }
  }
  return topo::FaceRef();
}

struct Tally {
  uint32_t runs = 0, pass = 0, fail = 0, not_measured = 0;
};

template <geom::CoordType C>
void evaluate(const char *what, const uvcases::CaseRun &run, uvcases::Coord coord, const uvcases::CaseOut &o,
              const test::UvBuildReport &br, const topo::Complex<C> &k, const uv::UnwrapResult &res,
              const ue::EditMeasure &em, Tally &t)
{
  const uv::ChartSet &cs = res.seam.charts;
  const auto *col = uv::find<"coord">(k, "main");
  util::Vector<float2> back;
  back.resize(int(cs.uv_count()));
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    back[int(u)] = (*col)[cs.coedges_of_uv(u)[0]];
    for (const uint32_t c : cs.coedges_of_uv(u)) {
      UT_CHECK(uv::finite_uv((*col)[c]) && same_bits((*col)[c], back[int(u)]));
    }
  }
  util::Vector<const expect::Expect *> entries;
  ue::entries_for(run, expect::kUnwrap, entries, uvcases::coord_bit(coord));
  ue::RunReport rep;
  ue::seam_run_report(res.seam, rep);
  ue::EvalInput in;
  in.k = &k;
  in.cs = &cs;
  in.uv = std::span<const float2>(back.data(), back.size());
  in.report = &rep;
  in.case_out = &o;
  in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
  in.edit = &em;
  ue::EvalResult er;
  ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), er);
  UT_CHECK(er.survive);
  for (const ue::EntryResult &x : er.entries) {
    switch (x.verdict) {
      case ue::Verdict::Pass: t.pass++; break;
      case ue::Verdict::NotMeasured: t.not_measured++; break;
      case ue::Verdict::Fail:
        t.fail++;
        printf("FAIL C6 [%s] %s: %s: %s\n", uvcases::coord_name(coord), what, expect::describe(*x.e).c_str(),
               x.msg.c_str());
        UT_CHECK(false);
        break;
    }
  }
}

template <geom::CoordType C> void run_c6(const uvcases::CaseRun &run, uvcases::Coord coord, Tally &t, bool verbose)
{
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return;
  }
  topo::Complex<C> k;
  test::UvBuildReport br;
  UT_CHECK(test::build_complex(o.mesh, k, br, o.frame(coord)));
  const char *cn = uvcases::coord_name(coord);
  t.runs++;
  const topo::PropagationRules rules = uv::propagation_rules("main");
  topo::Journal<C> j;
  topo::Editor<C> ed(k, &j, &rules);
  uv::UnwrapOptions opt;
  opt.layout = "main";
  opt.pack.mode = uv::PackMode::None;

  /* 1. the first unwrap */
  uv::UnwrapReport r0;
  uv::UnwrapResult res0;
  UT_CHECK(uv::unwrap(ed, opt, r0, {}, &res0) == uv::UnwrapCode::Ok);
  const uint64_t g = ed.tess().generation();
  const topo::Complex<C> k0(k); /* the layout each unwrap wrote, for step 6 */

  /* 2. the edits */
  const topo::VertRef v11 = vert_at<C>(o, br, 1, 1), v12 = vert_at<C>(o, br, 1, 2), v00 = vert_at<C>(o, br, 0, 0);
  UT_CHECK(bool(v11) && bool(v12) && bool(v00));
  geom::Point<C> mid;
  UT_CHECK(test::uv_mesh_detail::to_point<C>(double3(1.0, 1.5, 0.0), o.frame(coord), mid));
  topo::VertRef vm;
  EXPECT_EDIT(ed, ed.split_edge(test::uvt::edge_between(k, v11, v12), mid, &vm), topo::EditCode::Ok);
  const topo::FaceRef f00 = face_with(k, v00, v11);
  UT_CHECK(bool(f00));
  EXPECT_EDIT(ed, ed.split_face(f00, v00, v11), topo::EditCode::Ok);

  /* 3. the edited faces */
  const topo::TessChanges ch = ed.tess().changed_since(g);
  UT_CHECK(!ch.all);
  util::Vector<uint32_t> scope;
  for (const uint32_t f : ch.changed) {
    scope.append(f);
  }
  for (const uint32_t f : ch.added) {
    scope.append(f);
  }
  scope.sort();
  if (scope.size() != 4) {
    printf("C6 [%s]: %d edited faces, expected 4\n", cn, int(scope.size()));
  }
  UT_CHECK(scope.size() == 4);
  std::vector<uint8_t> in_scope(k.faces.capacity(), 0);
  for (const uint32_t f : scope) {
    in_scope[f] = 1;
  }

  /* 4. the partial unwrap */
  const Snap before = snap(k, "main");
  uv::UnwrapReport r1;
  uv::UnwrapResult res1;
  UT_CHECK(uv::unwrap(ed, opt, r1, std::span<const uint32_t>(scope.data(), scope.size()), &res1) ==
           uv::UnwrapCode::Ok);
  const Snap after = snap(k, "main");
  const topo::Complex<C> k1(k);
  ue::EditMeasure em;
  em.untouched_changed = 0;
  k.coedges.for_each_live([&](uint32_t c) {
    const uint32_t f = k.face_of(topo::CoedgeRef(c)).i;
    em.untouched_changed += !in_scope[f] && !same_bits(before.coord[c], after.coord[c]);
  });
  k.faces.for_each_live([&](uint32_t f) {
    em.untouched_changed += !in_scope[f] && (before.chart[f] != after.chart[f] || before.page[f] != after.page[f]);
  });
  k.edges.for_each_live([&](uint32_t e) {
    bool touches = false;
    k.for_each_radial(topo::EdgeRef(e), [&](topo::CoedgeRef c) { touches = touches || in_scope[k.face_of(c).i]; });
    em.untouched_changed += !touches && before.seam[e] != after.seam[e];
  });
  /* the scope's chart ids start past every id outside it */
  {
    uint32_t mx = 0, clash = 0;
    bool any = false;
    k.faces.for_each_live([&](uint32_t f) {
      if (!in_scope[f] && after.chart[f] != topo::NONE && (!any || after.chart[f] > mx)) {
        mx = after.chart[f];
        any = true;
      }
    });
    k.faces.for_each_live([&](uint32_t f) {
      clash += in_scope[f] && after.chart[f] != topo::NONE && any && after.chart[f] <= mx;
    });
    if (!any || r1.chart_offset != mx + 1 || clash) {
      printf("FAIL C6 [%s]: chart offset %u, largest id outside the scope %u, %u scope faces at or below it\n", cn,
             r1.chart_offset, mx, clash);
    }
    UT_CHECK(any && r1.chart_offset == mx + 1 && clash == 0);
  }
  /* the rebuilt chart set holds the scope's charts as they are */
  {
    uv::ChartOptions co;
    co.exclude_near_degenerate = true;
    uv::ChartSet rb;
    UT_CHECK(uv::build_chart_set(k, "main", co, rb, {}, &ed.tess()) == uv::ChartBuildCode::Ok);
    const uv::ChartSet &fs = res1.seam.charts;
    bool ok = true;
    for (uint32_t c = 0; c < fs.chart_count(); c++) {
      const auto faces = fs.chart_faces(c);
      const uint32_t rc = rb.chart_of_face[int(faces[0])];
      ok = ok && rc != topo::NONE && rb.chart_faces(rc).size() == faces.size();
      for (const uint32_t f : faces) {
        ok = ok && rb.chart_of_face[int(f)] == rc;
      }
    }
    if (!ok) {
      printf("FAIL C6 [%s]: the layout rebuilt over every face doesn't hold the partial unwrap's charts\n", cn);
    }
    UT_CHECK(ok);
  }

  /* 5. the full re-unwraps */
  topo::Complex<C> copy(k);
  uv::UnwrapReport r2, r3;
  uv::UnwrapResult res2, res3;
  UT_CHECK(uv::unwrap(ed, opt, r2, {}, &res2) == uv::UnwrapCode::Ok);
  UT_CHECK(uv::unwrap(copy, opt, r3, {}, nullptr, &res3) == uv::UnwrapCode::Ok && r3.private_cache);
  em.rerun_diff = diff(snap(k, "main"), snap(copy, "main"));
  const int64_t moved = diff(after, snap(k, "main"));
  if (verbose || em.untouched_changed || em.rerun_diff) {
    printf("C6 [%s]: first unwrap %u charts; %d edited faces, partial unwrap %u charts (offset %u, seams +%u); "
           "untouched changed %lld; re-unwrap %u charts, %lld rows differ from the partial result, %lld between "
           "editor and bulk\n",
           cn, r0.charts, int(scope.size()), r1.charts, r1.chart_offset, r1.seams_set, (long long)em.untouched_changed,
           r2.charts, (long long)moved, (long long)em.rerun_diff);
  }

  /* 6. the table */
  evaluate<C>("first unwrap", run, coord, o, br, k0, res0, em, t);
  evaluate<C>("partial unwrap", run, coord, o, br, k1, res1, em, t);
  evaluate<C>("re-unwrap", run, coord, o, br, k, res2, em, t);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  Tally t;
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (std::string_view(run.def->id) != "C6") {
      continue;
    }
    run_c6<double>(run, uvcases::Coord::Double, t, args.verbose);
    run_c6<float>(run, uvcases::Coord::Float, t, args.verbose);
    run_c6<geom::Lattice>(run, uvcases::Coord::Lattice, t, args.verbose);
  }
  printf("C6: %u runs; entries %u pass, %u fail, %u not measured\n", t.runs, t.pass, t.fail, t.not_measured);
  UT_CHECK(t.runs == 3 && t.fail == 0 && t.not_measured == 0);
  return ut_test_end();
}
