/* Packing against the expectation table (plan 2026-12-03-uv-phase3 W16;
 * docs/plans/2026-12-08-uv-w16-packing.md): the kPack entries (K1-K7, P8,
 * T5, N4) and the floor, in double, float and Lattice.
 *
 * Each point is unwrapped with uv::unwrap_seams (defaults), or for K7 and
 * N4, whose input UVs are the point, read as an Islands chart set with the
 * layout's UVs; then packed with the case's settings (kSettings below) and
 * evaluated on the packed UVs, with measure_pack's numbers as the
 * PackMeasure and every ZeroArea chart as a ZeroAreaChart refusal.
 * A failing entry is an error unless it is a known failure below, with its
 * cause. It prints, per run, the numbers the built log records.
 *
 * K1 p1 (10^4 charts, unwrapped in three types) runs under the long label
 * (test_uv_expect_pack_long, --all); the short test runs every other point.
 *
 * Usage: test_uv_expect_pack [--all] [-v] [--case ID] */

#include <chrono>
#include <cstdio>
#include <string_view>

#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "support/uv_pack_input.h"
#include "support/uv_seam_report.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/pack/pack.h"
#include "ubertopo/uv/seam_pipeline.h"

using namespace ubertopo;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

using Q = expect::Quantity;
using K = expect::Kind;
/* Known failures (recorded in the built log's W16 section). */
const ue::KnownFailure kKnown[] = {
    {"K3", -1, uvcases::kAllCoords, K::Bounded, Q::Waste,
     "the 10^4:1 strip (625 m x 0.0625 m) sets the density on a square page, so the five strips cover about "
     "1e-4 of it; geometrically impossible with square pages (plan, expected outcomes)"},
    {"K5", 1, uvcases::kAllCoords, K::Bounded, Q::Waste,
     "64^2 with 4 texels of padding: the 11 charts are 2-20 texels across, so the half-texel inset, the "
     "conservative coverage and 4 texels of padding a chart take most of the page (0.704 against 0.6; the "
     "review estimated 0.60-0.64 for a shelf layout)"},
};

/* the cases with kPack entries */
const char *const kCases[] = {"K1", "K2", "K3", "K4", "K5", "K6", "K7", "P8", "T5", "N4"};

bool pack_case(std::string_view id)
{
  for (const char *c : kCases) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

/* the case's packing settings (plan, Tests) */
void settings(const uvcases::CaseRun &run, uv::PackOptions &o, bool &islands)
{
  const std::string_view id = run.def->id;
  const uvcases::Point &pt = run.def->sweep[run.point];
  o = uv::PackOptions();
  islands = id == "K7" || id == "N4";
  if (id == "K4") {
    o.density_mode = uv::DensityMode::Fixed;
    o.density = pt.v[1];
    o.resolution = uint32_t(pt.v[2]);
  }
  else if (id == "K5") {
    o.mode = uv::PackMode::Lightmap;
    o.resolution = uint32_t(pt.v[0]);
    o.padding = pt.v[1];
  }
  else if (id == "N4") {
    o.resolution = uint32_t(pt.v[1]);
    o.first_page = uint32_t(pt.v[0]);
  }
}

struct Run {
  uv::PackResult pr;
  uv::PackCheck pc;
  uint32_t charts = 0;
  double unwrap_secs = 0.0;
};

template <geom::CoordType C>
bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, Run &out)
{
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return false;
  }
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(o.mesh, k, br, o.frame(coord))) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  uv::PackOptions po;
  bool islands = false;
  settings(run, po, islands);
  ue::RunReport rep;
  uv::ChartSet cs;
  util::Vector<float2> uv_in;
  const auto t0 = std::chrono::steady_clock::now();
  if (islands) {
    uv::ChartOptions co;
    co.mode = uv::ChartMode::Islands;
    if (uv::build_chart_set(k, layout, co, cs, {}, &tc) != uv::ChartBuildCode::Ok) {
      return false;
    }
    test::layout_uvs(k, layout, cs, uv_in);
  }
  else {
    uv::SeamResult sr;
    if (uv::unwrap_seams(k, layout, tc, uv::SeamOptions(), sr) != uv::ChartBuildCode::Ok) {
      return false;
    }
    ue::seam_run_report(sr, rep);
    cs = std::move(sr.charts);
    uv_in = std::move(sr.uv);
  }
  out.unwrap_secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  util::Vector<uint32_t> groups;
  test::front_groups(k, groups);
  po.face_group = std::span<const uint32_t>(groups.data(), groups.size());
  const std::span<const float2> in_uv(uv_in.data(), uv_in.size());
  uv::pack(cs, in_uv, po, out.pr);
  uv::measure_pack(cs, in_uv, po, out.pr, out.pc);
  out.charts = cs.chart_count();
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    if (out.pr.report.chart[int(c)].status == uv::PackStatus::ZeroArea) {
      ue::Refusal f;
      f.code = expect::Code::ZeroAreaChart;
      f.chart = c;
      rep.refusals.append(f);
    }
  }
  ue::PackMeasure pm;
  pm.pages = int32_t(out.pc.pages);
  pm.padding_violations = int32_t(out.pc.padding_violations);
  pm.mixed_pages = int32_t(out.pc.mixed_pages);
  pm.pinned_rescaled = int32_t(out.pc.pinned_rescaled);
  pm.waste = out.pc.waste;
  pm.texel_quant = out.pr.report.texel_quant;
  util::Vector<const expect::Expect *> entries;
  ue::entries_for(run, expect::kPack, entries, uvcases::coord_bit(coord));
  ue::EvalInput in;
  in.k = &k;
  in.cs = &cs;
  in.uv = std::span<const float2>(out.pr.uv.data(), out.pr.uv.size());
  in.report = &rep;
  in.case_out = &o;
  in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
  in.pack = &pm;
  ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), er);
  return true;
}

bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, Run &out)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_point<double>(run, coord, er, out);
    case uvcases::Coord::Float: return run_point<float>(run, coord, er, out);
    case uvcases::Coord::Lattice: return run_point<geom::Lattice>(run, coord, er, out);
  }
  return false;
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool all = false;
  for (int i = 1; i < argc; i++) {
    all |= std::string_view(argv[i]) == "--all";
  }
  uint32_t runs = 0, pass = 0, fail = 0, known = 0, not_measured = 0, floor_fail = 0, known_passed = 0;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  const auto t_all = std::chrono::steady_clock::now();
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    const std::string_view id = run.def->id;
    if (args.only ? std::string_view(args.only) != id : !pack_case(id)) {
      continue;
    }
    if (!all && id == "K1" && run.point == 1) {
      continue; /* 10^4 charts: long */
    }
    for (const uvcases::Coord coord : coords) {
      ue::EvalResult r;
      Run x;
      if (!run_point(run, coord, r, x)) {
        continue;
      }
      runs++;
      const util::string lab = uvcases::label(run);
      const uv::PackReport &pr = x.pr.report;
      printf("%s [%s]: %u charts, %u pages, density %.6g, waste %.4f (check %.4f), texel cv %.3g, quant %.3g, "
             "violations %u, min gap %d, zero %u, shrunk %u, overflow %u, %u trials, pack %.3f s, unwrap %.3f s\n",
             lab.c_str(), uvcases::coord_name(coord), x.charts, x.pc.pages, pr.density, pr.waste, x.pc.waste,
             pr.texel_cv, pr.texel_quant, x.pc.padding_violations, x.pc.min_gap, pr.zero_area, pr.shrunk,
             pr.overflow, pr.trials, pr.secs, x.unwrap_secs);
      if (!r.survive) {
        floor_fail++;
        printf("FLOOR %s [%s]: %s\n", lab.c_str(), uvcases::coord_name(coord), r.survive_msg.c_str());
        UT_CHECK(r.survive);
      }
      for (const ue::EntryResult &er : r.entries) {
        const ue::KnownFailure *kf = nullptr;
        for (const ue::KnownFailure &k : kKnown) {
          if (ue::known_matches(k, run, coord, *er.e)) {
            kf = &k;
          }
        }
        switch (er.verdict) {
          case ue::Verdict::Pass:
            pass++;
            if (kf) {
              known_passed++;
              printf("KNOWN FAILURE PASSES %s [%s] %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::claim_text(er.e->claim).c_str());
            }
            break;
          case ue::Verdict::NotMeasured:
            not_measured++;
            printf("NOT MEASURED %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord),
                   expect::claim_text(er.e->claim).c_str(), er.msg.c_str());
            break;
          case ue::Verdict::Fail:
            if (kf) {
              known++;
              printf("known %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::claim_text(er.e->claim).c_str(), er.msg.c_str());
            }
            else {
              fail++;
              printf("FAIL %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord), expect::describe(*er.e).c_str(),
                     er.msg.c_str());
              UT_CHECK(er.verdict != ue::Verdict::Fail);
            }
            break;
        }
      }
      if (args.verbose) {
        util::string s;
        uv::format_pack_report(pr, s);
        printf("%s%s", s.c_str(), r.text().c_str());
      }
    }
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_all).count();
  printf("pack: %u runs in %.1f s; entries %u pass, %u fail, %u known failures, %u not measured; floor failures %u\n",
         runs, secs, pass, fail, known, not_measured, floor_fail);
  UT_CHECK(known_passed == 0);
  return ut_test_end();
}
